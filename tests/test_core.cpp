// Native test for the Wall Check core. Builds meshes in memory and checks the
// thickness numbers against the analytic answer.

#include <cstdio>
#include <cstring>
#include <vector>

extern "C" {
int wc_load(const unsigned char* data, int len);
void wc_reset();
int wc_measure(int maxSamples);
void wc_summary(float* out);
const float* wc_values();
}

static int failures = 0;

static void check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) failures++;
}

static void push(std::vector<unsigned char>& out, const void* p, size_t n) {
  const unsigned char* b = (const unsigned char*)p;
  out.insert(out.end(), b, b + n);
}

struct Vec { float x, y, z; };

static void face(std::vector<unsigned char>& out, Vec a, Vec b, Vec c) {
  float n[3] = {0, 0, 0};
  push(out, n, 12);
  for (Vec v : {a, b, c}) { float p[3] = {v.x, v.y, v.z}; push(out, p, 12); }
  unsigned short attr = 0;
  push(out, &attr, 2);
}

static const int FACES[12][3] = {
  {0,2,1},{0,3,2},{4,5,6},{4,6,7},{0,1,5},{0,5,4},
  {1,2,6},{1,6,5},{2,3,7},{2,7,6},{3,0,4},{3,4,7}
};

static std::vector<unsigned char> boxStl(float x, float y, float z, float s, bool inward) {
  Vec v[8] = {
    {x, y, z}, {x+s, y, z}, {x+s, y+s, z}, {x, y+s, z},
    {x, y, z+s}, {x+s, y, z+s}, {x+s, y+s, z+s}, {x, y+s, z+s}
  };
  std::vector<unsigned char> out(84, 0);
  unsigned count = 0;
  for (auto& f : FACES) {
    if (inward) face(out, v[f[0]], v[f[2]], v[f[1]]);
    else face(out, v[f[0]], v[f[1]], v[f[2]]);
    count++;
  }
  std::memcpy(out.data() + 80, &count, 4);
  return out;
}

static void append(std::vector<unsigned char>& a, const std::vector<unsigned char>& b) {
  if (a.empty() || a.size() < 84) { a = b; return; }
  unsigned count = 0;
  std::memcpy(&count, a.data() + 80, 4);
  std::vector<unsigned char> body(b.begin() + 84, b.end());
  a.insert(a.end(), body.begin(), body.end());
  count += (unsigned)(body.size() / 50);
  std::memcpy(a.data() + 80, &count, 4);
}

static bool run(const std::vector<unsigned char>& stl, float* s) {
  wc_reset();
  int tris = wc_load(stl.data(), (int)stl.size());
  if (tris <= 0) return false;
  if (wc_measure(20000) != 0) return false;
  wc_summary(s);
  return true;
}

int main() {
  float s[9];

  // Solid 20 mm block: every ray crosses the full block.
  check(run(boxStl(0, 0, 0, 20, false), s), "solid block loads and measures");
  check(s[3] > 19.9f && s[3] < 20.1f, "solid block thinnest is 20 mm");
  check(s[4] > 19.9f && s[4] < 20.1f, "solid block median is 20 mm");

  // Hollow box, 1 mm wall: the answer is the wall, from both sides.
  std::vector<unsigned char> hollow = boxStl(0, 0, 0, 20, false);
  append(hollow, boxStl(1, 1, 1, 18, true));
  check(run(hollow, s), "hollow 1 mm box loads and measures");
  check(s[4] > 0.98f && s[4] < 1.02f, "hollow 1 mm box median is 1 mm");
  check(s[3] > 0.98f && s[3] < 1.02f, "hollow 1 mm box thinnest is 1 mm");

  // Hollow box, 0.4 mm wall.
  std::vector<unsigned char> thin = boxStl(0, 0, 0, 20, false);
  append(thin, boxStl(0.4f, 0.4f, 0.4f, 19.2f, true));
  check(run(thin, s), "hollow 0.4 mm box loads and measures");
  check(s[4] > 0.38f && s[4] < 0.42f, "hollow 0.4 mm box median is 0.4 mm");

  // Open mesh: one whole side removed, some rays escape.
  std::vector<unsigned char> open = boxStl(0, 0, 0, 20, false);
  open.resize(open.size() - 100);
  unsigned count = 10;
  std::memcpy(open.data() + 80, &count, 4);
  check(run(open, s), "open box loads and measures");
  check(s[2] > 0, "open box reports faces without a hit");

  // A single flat triangle: nothing can be hit from either side.
  std::vector<unsigned char> plane(84, 0);
  face(plane, {0, 0, 0}, {10, 0, 0}, {0, 10, 0});
  unsigned one = 1;
  std::memcpy(plane.data() + 80, &one, 4);
  check(run(plane, s), "single triangle loads and measures");
  check(s[2] == s[1] && s[1] == 1, "single triangle has no hit");

  // A short buffer is rejected.
  wc_reset();
  unsigned char junk[8] = {0};
  check(wc_load(junk, 8) < 0, "short file is rejected");

  std::printf("%s\n", failures ? "FAILED" : "ALL PASS");
  return failures ? 1 : 0;
}
