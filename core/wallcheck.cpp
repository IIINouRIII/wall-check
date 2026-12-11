// Wall Check core - wall thickness measurement for STL meshes by ray casting.
//
// Freestanding C++: no libc, no STL, no exceptions. It builds for wasm32
// (the web page) and as a static library (the command line tool).
//
// Method: for a sampled triangle, shoot a ray from the centroid inwards along
// the inverted normal and keep the nearest hit on another surface. The distance
// is the wall thickness at that point. A uniform grid plus a 3D DDA walk keeps
// the search local.

typedef unsigned char u8;
typedef unsigned int u32;
typedef int i32;
typedef float f32;

// ---------------------------------------------------------------- memory ----

static const u32 kArenaBytes = 64u << 20;
__attribute__((aligned(16))) static u8 gArena[kArenaBytes];
static u32 gArenaTop = 0;

static void* alloc(u32 bytes) {
  u32 at = (gArenaTop + 15u) & ~15u;
  if (bytes > kArenaBytes || at + bytes > kArenaBytes) return 0;
  gArenaTop = at + bytes;
  void* p = gArena + at;
  u8* b = (u8*)p;
  for (u32 i = 0; i < bytes; i++) b[i] = 0;
  return p;
}

// ------------------------------------------------------------------ input ---

static const u8* gFile = 0;
static i32 gFileLen = 0;
static f32* gPos = 0;
static i32 gTris = 0;
static i32 gError = 0;

static u32 readU32(const u8* p) {
  return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static f32 readF32(const u8* p) {
  union { u32 u; f32 f; } v;
  v.u = readU32(p);
  return v.f;
}

static bool isSpace(u8 c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static const u8* parseNumber(const u8* p, const u8* end, f32* out) {
  i32 sign = 1;
  while (p < end && isSpace(*p)) p++;
  if (p < end && (*p == '-' || *p == '+')) {
    if (*p == '-') sign = -1;
    p++;
  }
  f32 v = 0;
  bool any = false;
  while (p < end && *p >= '0' && *p <= '9') { v = v * 10 + (f32)(*p - '0'); p++; any = true; }
  if (p < end && *p == '.') {
    p++;
    f32 f = 0.1f;
    while (p < end && *p >= '0' && *p <= '9') { v += (f32)(*p - '0') * f; f *= 0.1f; p++; any = true; }
  }
  if (any && p < end && (*p == 'e' || *p == 'E')) {
    p++;
    i32 es = 1;
    if (p < end && (*p == '-' || *p == '+')) { if (*p == '-') es = -1; p++; }
    i32 ev = 0;
    while (p < end && *p >= '0' && *p <= '9') { ev = ev * 10 + (*p - '0'); p++; }
    if (ev > 64) ev = 64;
    for (i32 i = 0; i < ev; i++) v = es > 0 ? v * 10 : v * 0.1f;
  }
  *out = sign * v;
  return p;
}

static bool wordAt(const u8* p, const u8* end, const char* w) {
  while (*w) {
    if (p >= end || *p != (u8)*w) return false;
    p++; w++;
  }
  return true;
}

static i32 parseAscii(const u8* d, i32 len) {
  const u8* end = d + len;
  i32 count = 0;
  for (const u8* q = d; q + 6 <= end; q++) {
    if (wordAt(q, end, "vertex") && (q == d || !(q[-1] >= 'a' && q[-1] <= 'z' || q[-1] >= 'A' && q[-1] <= 'Z'))) count++;
  }
  if (count == 0 || count % 3 != 0) return -10;
  if ((u32)count * 3u * 4u > kArenaBytes / 2) return -11;
  f32* pos = (f32*)alloc((u32)count * 3u * 4u);
  if (!pos) return -12;
  i32 at = 0;
  for (const u8* q = d; q + 6 <= end && at < count; q++) {
    if (wordAt(q, end, "vertex") && (q == d || !(q[-1] >= 'a' && q[-1] <= 'z' || q[-1] >= 'A' && q[-1] <= 'Z'))) {
      const u8* r = q + 6;
      f32 x = 0, y = 0, z = 0;
      r = parseNumber(r, end, &x);
      r = parseNumber(r, end, &y);
      r = parseNumber(r, end, &z);
      pos[at * 3] = x; pos[at * 3 + 1] = y; pos[at * 3 + 2] = z;
      at++;
      q = r - 1;
    }
  }
  if (at != count) return -13;
  gPos = pos;
  gTris = count / 3;
  return gTris;
}

static i32 parseBinary(const u8* d, i32 len) {
  if (len < 84) return -20;
  u32 count = readU32(d + 80);
  if (count == 0) return -21;
  if (84u + count * 50u > (u32)len + 1u) return -22;
  if ((u32)count * 9u * 4u > kArenaBytes / 2) return -23;
  f32* pos = (f32*)alloc((u32)count * 9u * 4u);
  if (!pos) return -24;
  const u8* p = d + 84;
  for (u32 t = 0; t < count; t++) {
    p += 12; // stored normal is ignored, the winding gives the normal
    for (i32 v = 0; v < 9; v++) { pos[t * 9 + v] = readF32(p); p += 4; }
    p += 2;
  }
  gPos = pos;
  gTris = (i32)count;
  return gTris;
}

// ------------------------------------------------------------- geometry -----

static f32 sqrtf32(f32 x) { return __builtin_sqrtf(x); }

static f32 gMin[3], gMax[3], gDims[3];
static f32 gCell;
static i32 gNx, gNy, gNz, gCells;
static u32* gStarts = 0;
static u32* gEntries = 0;
static u32 gEntriesMax = 0;
static i32 gBig[512];
static i32 gBigCount = 0;

static f32 triMin[3], triMax[3];

struct Tri { f32 ax, ay, az, bx, by, bz, cx, cy, cz, nx, ny, nz, area; };

static void readTri(i32 t, Tri* o) {
  const f32* p = gPos + t * 9;
  o->ax = p[0]; o->ay = p[1]; o->az = p[2];
  o->bx = p[3]; o->by = p[4]; o->bz = p[5];
  o->cx = p[6]; o->cy = p[7]; o->cz = p[8];
  f32 ux = o->bx - o->ax, uy = o->by - o->ay, uz = o->bz - o->az;
  f32 vx = o->cx - o->ax, vy = o->cy - o->ay, vz = o->cz - o->az;
  o->nx = uy * vz - uz * vy;
  o->ny = uz * vx - ux * vz;
  o->nz = ux * vy - uy * vx;
  f32 l = sqrtf32(o->nx * o->nx + o->ny * o->ny + o->nz * o->nz);
  o->area = l * 0.5f;
  if (l > 0) { o->nx /= l; o->ny /= l; o->nz /= l; }
}

// Moller-Trumbore. Returns t (distance along the unit ray) or -1.
static f32 hitTriangle(i32 t, f32 ox, f32 oy, f32 oz, f32 dx, f32 dy, f32 dz) {
  const f32* p = gPos + t * 9;
  f32 e1x = p[3] - p[0], e1y = p[4] - p[1], e1z = p[5] - p[2];
  f32 e2x = p[6] - p[0], e2y = p[7] - p[1], e2z = p[8] - p[2];
  f32 px = dy * e2z - dz * e2y, py = dz * e2x - dx * e2z, pz = dx * e2y - dy * e2x;
  f32 det = e1x * px + e1y * py + e1z * pz;
  if (det > -1e-14f && det < 1e-14f) return -1;
  f32 inv = 1.0f / det;
  f32 tx = ox - p[0], ty = oy - p[1], tz = oz - p[2];
  f32 u = (tx * px + ty * py + tz * pz) * inv;
  if (u < -1e-7f || u > 1.0000001f) return -1;
  f32 qx = ty * e1z - tz * e1y, qy = tz * e1x - tx * e1z, qz = tx * e1y - ty * e1x;
  f32 v = (dx * qx + dy * qy + dz * qz) * inv;
  if (v < -1e-7f || u + v > 1.0000001f) return -1;
  return (e2x * qx + e2y * qy + e2z * qz) * inv;
}

static i32 clampCell(i32 v, i32 n) { return v < 0 ? 0 : (v >= n ? n - 1 : v); }

static f32 castRay(f32 ox, f32 oy, f32 oz, f32 dx, f32 dy, f32 dz, i32 skip) {
  f32 best = 1e30f;
  f32 near = 1e-4f;

  for (i32 i = 0; i < gBigCount; i++) {
    f32 h = hitTriangle(gBig[i], ox, oy, oz, dx, dy, dz);
    if (h > near && h < best) best = h;
  }

  i32 ix = clampCell((i32)__builtin_floorf((ox - gMin[0]) / gCell), gNx);
  i32 iy = clampCell((i32)__builtin_floorf((oy - gMin[1]) / gCell), gNy);
  i32 iz = clampCell((i32)__builtin_floorf((oz - gMin[2]) / gCell), gNz);
  i32 sx = dx > 0 ? 1 : (dx < 0 ? -1 : 0);
  i32 sy = dy > 0 ? 1 : (dy < 0 ? -1 : 0);
  i32 sz = dz > 0 ? 1 : (dz < 0 ? -1 : 0);

  f32 tdx = dx != 0 ? gCell / (dx > 0 ? dx : -dx) : 1e30f;
  f32 tdy = dy != 0 ? gCell / (dy > 0 ? dy : -dy) : 1e30f;
  f32 tdz = dz != 0 ? gCell / (dz > 0 ? dz : -dz) : 1e30f;
  f32 tmx = dx != 0 ? ((gMin[0] + (f32)(ix + (dx > 0 ? 1 : 0)) * gCell) - ox) / dx : 1e30f;
  f32 tmy = dy != 0 ? ((gMin[1] + (f32)(iy + (dy > 0 ? 1 : 0)) * gCell) - oy) / dy : 1e30f;
  f32 tmz = dz != 0 ? ((gMin[2] + (f32)(iz + (dz > 0 ? 1 : 0)) * gCell) - oz) / dz : 1e30f;

  for (i32 guard = 0; guard < 1024; guard++) {
    u32 cell = (u32)(ix + gNx * (iy + gNy * iz));
    u32 s = gStarts[cell], e = gStarts[cell + 1];
    for (u32 k = s; k < e; k++) {
      i32 t = (i32)gEntries[k];
      if (t == skip) continue;
      f32 h = hitTriangle(t, ox, oy, oz, dx, dy, dz);
      if (h > near && h < best) best = h;
    }

    f32 next = tmx < tmy ? tmx : tmy;
    if (tmz < next) next = tmz;
    if (best <= next) break;

    if (tmx <= tmy && tmx <= tmz) {
      ix += sx;
      if (ix < 0 || ix >= gNx || sx == 0) break;
      tmx += tdx;
    } else if (tmy <= tmz) {
      iy += sy;
      if (iy < 0 || iy >= gNy || sy == 0) break;
      tmy += tdy;
    } else {
      iz += sz;
      if (iz < 0 || iz >= gNz || sz == 0) break;
      tmz += tdz;
    }
  }
  return best < 1e29f ? best : -1.0f;
}

static void siftDown(f32* a, i32 start, i32 end) {
  i32 root = start;
  while (root * 2 + 1 <= end) {
    i32 child = root * 2 + 1;
    if (child + 1 <= end && a[child] < a[child + 1]) child++;
    if (a[root] < a[child]) {
      f32 tmp = a[root]; a[root] = a[child]; a[child] = tmp;
      root = child;
    } else {
      return;
    }
  }
}

static void heapSort(f32* a, i32 n) {
  for (i32 start = (n - 2) / 2; start >= 0; start--) siftDown(a, start, n - 1);
  for (i32 end = n - 1; end > 0; end--) {
    f32 tmp = a[0]; a[0] = a[end]; a[end] = tmp;
    siftDown(a, 0, end - 1);
  }
}

// --------------------------------------------------------------- results ----

static f32* gValues = 0;
static f32* gAreas = 0;
static i32 gSampled = 0;
static i32 gNoHit = 0;
static f32 gStatMin = -1, gStatMedian = -1, gStatMean = -1;

extern "C" {

void wc_reset() {
  gArenaTop = 0;
  gPos = 0; gTris = 0; gFile = 0; gFileLen = 0; gError = 0;
  gStarts = 0; gEntries = 0; gEntriesMax = 0; gBigCount = 0;
  gValues = 0; gAreas = 0; gSampled = 0; gNoHit = 0;
  gStatMin = gStatMedian = gStatMean = -1;
}

void* wc_alloc(u32 bytes) { return alloc(bytes); }

u32 wc_arena_used() { return gArenaTop; }

// Returns the triangle count, or a negative error code.
i32 wc_load(const u8* data, i32 len) {
  gFile = data;
  gFileLen = len;
  if (!data || len < 15) { gError = -1; return -1; }

  if (len >= 84) {
    u32 count = readU32(data + 80);
    if (count > 0 && 84u + count * 50u == (u32)len) return parseBinary(data, len);
  }
  const u8* p = data;
  const u8* end = data + len;
  while (p < end && isSpace(*p)) p++;
  if (wordAt(p, end, "solid")) {
    i32 r = parseAscii(data, len);
    if (r >= 0) return r;
  }
  return parseBinary(data, len);
}

i32 wc_triangles() { return gTris; }
i32 wc_error() { return gError; }
const f32* wc_positions() { return gPos; }
const f32* wc_values() { return gValues; }
const f32* wc_areas() { return gAreas; }
i32 wc_sampled() { return gSampled; }
i32 wc_no_hit() { return gNoHit; }

// 9 floats: triangles, sampled, noHit, min, median, mean, dx, dy, dz.
void wc_summary(f32* out) {
  out[0] = (f32)gTris;
  out[1] = (f32)gSampled;
  out[2] = (f32)gNoHit;
  out[3] = gStatMin;
  out[4] = gStatMedian;
  out[5] = gStatMean;
  out[6] = gDims[0];
  out[7] = gDims[1];
  out[8] = gDims[2];
}

// Returns 0 on success, negative on failure.
i32 wc_measure(i32 maxSamples) {
  if (gTris <= 0 || !gPos) return -1;
  if (maxSamples <= 0) maxSamples = 20000;

  f32 mn[3] = {1e30f, 1e30f, 1e30f};
  f32 mx[3] = {-1e30f, -1e30f, -1e30f};
  const i32 n = gTris;
  for (i32 t = 0; t < n * 9; t += 3) {
    for (i32 a = 0; a < 3; a++) {
      f32 v = gPos[t + a];
      if (v < mn[a]) mn[a] = v;
      if (v > mx[a]) mx[a] = v;
    }
  }
  for (i32 a = 0; a < 3; a++) {
    gMin[a] = mn[a];
    gMax[a] = mx[a];
    gDims[a] = mx[a] - mn[a];
  }

  f32 ext = gDims[0];
  if (gDims[1] > ext) ext = gDims[1];
  if (gDims[2] > ext) ext = gDims[2];
  if (ext <= 0) return -2;

  i32 target = 6;
  while (target < 40 && (i32)target * target * target * 2 < n) target++;
  gCell = ext / (f32)target;
  if (gCell <= 0) gCell = 1.0f;
  gNx = (i32)__builtin_ceilf(gDims[0] / gCell); if (gNx < 1) gNx = 1;
  gNy = (i32)__builtin_ceilf(gDims[1] / gCell); if (gNy < 1) gNy = 1;
  gNz = (i32)__builtin_ceilf(gDims[2] / gCell); if (gNz < 1) gNz = 1;
  gCells = gNx * gNy * gNz;

  u32* counts = (u32*)alloc((u32)(gCells + 1) * 4u);
  if (!counts) return -3;

  gBigCount = 0;
  const i32 kSpanCap = 4096;
  // Pass 1: how many (triangle, cell) pairs, and which are too big for the grid.
  for (i32 t = 0; t < n; t++) {
    const f32* p = gPos + t * 9;
    f32 a0 = p[0], a1 = p[1], a2 = p[2];
    f32 b0 = p[3], b1 = p[4], b2 = p[5];
    f32 c0 = p[6], c1 = p[7], c2 = p[8];
    triMin[0] = a0 < b0 ? (a0 < c0 ? a0 : c0) : (b0 < c0 ? b0 : c0);
    triMax[0] = a0 > b0 ? (a0 > c0 ? a0 : c0) : (b0 > c0 ? b0 : c0);
    triMin[1] = a1 < b1 ? (a1 < c1 ? a1 : c1) : (b1 < c1 ? b1 : c1);
    triMax[1] = a1 > b1 ? (a1 > c1 ? a1 : c1) : (b1 > c1 ? b1 : c1);
    triMin[2] = a2 < b2 ? (a2 < c2 ? a2 : c2) : (b2 < c2 ? b2 : c2);
    triMax[2] = a2 > b2 ? (a2 > c2 ? a2 : c2) : (b2 > c2 ? b2 : c2);

    i32 x0 = clampCell((i32)__builtin_floorf((triMin[0] - gMin[0]) / gCell), gNx);
    i32 x1 = clampCell((i32)__builtin_floorf((triMax[0] - gMin[0]) / gCell), gNx);
    i32 y0 = clampCell((i32)__builtin_floorf((triMin[1] - gMin[1]) / gCell), gNy);
    i32 y1 = clampCell((i32)__builtin_floorf((triMax[1] - gMin[1]) / gCell), gNy);
    i32 z0 = clampCell((i32)__builtin_floorf((triMin[2] - gMin[2]) / gCell), gNz);
    i32 z1 = clampCell((i32)__builtin_floorf((triMax[2] - gMin[2]) / gCell), gNz);

    i32 span = (x1 - x0 + 1) * (y1 - y0 + 1) * (z1 - z0 + 1);
    if (span > kSpanCap) {
      if (gBigCount < 512) gBig[gBigCount++] = t;
      continue;
    }
    for (i32 z = z0; z <= z1; z++)
      for (i32 y = y0; y <= y1; y++)
        for (i32 x = x0; x <= x1; x++)
          counts[x + gNx * (y + gNy * z) + 1]++;
  }

  for (i32 i = 0; i < gCells; i++) counts[i + 1] += counts[i];
  gEntriesMax = counts[gCells];
  gStarts = counts;
  gEntries = (u32*)alloc(gEntriesMax * 4u + 4u);
  if (!gEntries) return -4;

  u32* cursor = (u32*)alloc((u32)gCells * 4u + 4u);
  if (!cursor) return -5;
  for (i32 i = 0; i < gCells; i++) cursor[i] = counts[i];

  // Pass 2: fill the cell lists.
  for (i32 t = 0; t < n; t++) {
    const f32* p = gPos + t * 9;
    f32 a0 = p[0], a1 = p[1], a2 = p[2];
    f32 b0 = p[3], b1 = p[4], b2 = p[5];
    f32 c0 = p[6], c1 = p[7], c2 = p[8];
    triMin[0] = a0 < b0 ? (a0 < c0 ? a0 : c0) : (b0 < c0 ? b0 : c0);
    triMax[0] = a0 > b0 ? (a0 > c0 ? a0 : c0) : (b0 > c0 ? b0 : c0);
    triMin[1] = a1 < b1 ? (a1 < c1 ? a1 : c1) : (b1 < c1 ? b1 : c1);
    triMax[1] = a1 > b1 ? (a1 > c1 ? a1 : c1) : (b1 > c1 ? b1 : c1);
    triMin[2] = a2 < b2 ? (a2 < c2 ? a2 : c2) : (b2 < c2 ? b2 : c2);
    triMax[2] = a2 > b2 ? (a2 > c2 ? a2 : c2) : (b2 > c2 ? b2 : c2);

    i32 x0 = clampCell((i32)__builtin_floorf((triMin[0] - gMin[0]) / gCell), gNx);
    i32 x1 = clampCell((i32)__builtin_floorf((triMax[0] - gMin[0]) / gCell), gNx);
    i32 y0 = clampCell((i32)__builtin_floorf((triMin[1] - gMin[1]) / gCell), gNy);
    i32 y1 = clampCell((i32)__builtin_floorf((triMax[1] - gMin[1]) / gCell), gNy);
    i32 z0 = clampCell((i32)__builtin_floorf((triMin[2] - gMin[2]) / gCell), gNz);
    i32 z1 = clampCell((i32)__builtin_floorf((triMax[2] - gMin[2]) / gCell), gNz);

    i32 span = (x1 - x0 + 1) * (y1 - y0 + 1) * (z1 - z0 + 1);
    if (span > kSpanCap) continue;
    for (i32 z = z0; z <= z1; z++)
      for (i32 y = y0; y <= y1; y++)
        for (i32 x = x0; x <= x1; x++)
          gEntries[cursor[x + gNx * (y + gNy * z)]++] = (u32)t;
  }

  gValues = (f32*)alloc((u32)n * 4u);
  gAreas = (f32*)alloc((u32)n * 4u);
  f32* finite = (f32*)alloc((u32)n * 4u);
  if (!gValues || !gAreas || !finite) return -6;
  for (i32 i = 0; i < n; i++) gValues[i] = -1.0f;

  i32 stride = n / maxSamples;
  if (stride < 1) stride = 1;

  gSampled = 0;
  gNoHit = 0;
  i32 hits = 0;
  f32 minV = 1e30f;
  double sum = 0;

  const f32 eps = ext * 1e-6f + 1e-5f;

  for (i32 t = 0; t < n; t += stride) {
    Tri tri;
    readTri(t, &tri);
    gAreas[t] = tri.area;
    if (tri.area < 1e-12f) continue;

    f32 cx = (tri.ax + tri.bx + tri.cx) / 3.0f;
    f32 cy = (tri.ay + tri.by + tri.cy) / 3.0f;
    f32 cz = (tri.az + tri.bz + tri.cz) / 3.0f;
    // Both directions: an inner surface of a cavity has its nearest wall
    // behind it, so the smaller of the two answers is the wall.
    f32 h1 = castRay(cx - tri.nx * eps, cy - tri.ny * eps, cz - tri.nz * eps,
                     -tri.nx, -tri.ny, -tri.nz, t);
    f32 h2 = castRay(cx + tri.nx * eps, cy + tri.ny * eps, cz + tri.nz * eps,
                     tri.nx, tri.ny, tri.nz, t);
    f32 h = -1;
    if (h1 > 0 && (h2 <= 0 || h1 <= h2)) h = h1;
    else if (h2 > 0) h = h2;

    gSampled++;
    if (h > 0) {
      gValues[t] = h;
      finite[hits++] = h;
      if (h < minV) minV = h;
      sum += (double)h;
    } else {
      gNoHit++;
    }
  }

  // Area for the faces that were not sampled, so the heat map still has colour.
  for (i32 t = 0; t < n; t++) {
    if (gAreas[t] > 0 || gValues[t] >= 0) continue;
    Tri tri;
    readTri(t, &tri);
    gAreas[t] = tri.area;
  }

  if (hits == 0) {
    gStatMin = gStatMedian = gStatMean = -1;
    return 0;
  }

  heapSort(finite, hits);
  gStatMin = finite[0];
  gStatMedian = finite[hits / 2];
  gStatMean = (f32)(sum / (double)hits);
  return 0;
}

} // extern "C"
