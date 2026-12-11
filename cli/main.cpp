// wallcheck - command line front end for the Wall Check core.
//
// Usage: wallcheck model.stl [--threshold 0.8] [--max-samples 20000] [--json]

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" {
int wc_load(const unsigned char* data, int len);
void wc_reset();
int wc_measure(int maxSamples);
void wc_summary(float* out);
const float* wc_values();
const float* wc_areas();
int wc_triangles();
}

static bool readFile(const char* path, std::vector<unsigned char>& out) {
  FILE* f = std::fopen(path, "rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  long size = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  if (size <= 0) { std::fclose(f); return false; }
  out.resize((size_t)size);
  size_t got = std::fread(out.data(), 1, out.size(), f);
  std::fclose(f);
  return got == out.size();
}

int main(int argc, char** argv) {
  const char* path = 0;
  float threshold = 0.8f;
  int maxSamples = 20000;
  bool json = false;

  for (int i = 1; i < argc; i++) {
    if (!std::strcmp(argv[i], "--json")) json = true;
    else if (!std::strcmp(argv[i], "--threshold") && i + 1 < argc) threshold = (float)std::atof(argv[++i]);
    else if (!std::strcmp(argv[i], "--max-samples") && i + 1 < argc) maxSamples = std::atoi(argv[++i]);
    else if (argv[i][0] != '-') path = argv[i];
  }

  if (!path) {
    std::fprintf(stderr, "usage: wallcheck model.stl [--threshold 0.8] [--max-samples 20000] [--json]\n");
    return 2;
  }

  std::vector<unsigned char> bytes;
  if (!readFile(path, bytes)) {
    std::fprintf(stderr, "wallcheck: cannot read %s\n", path);
    return 2;
  }

  wc_reset();
  int tris = wc_load(bytes.data(), (int)bytes.size());
  if (tris <= 0) {
    std::fprintf(stderr, "wallcheck: not a usable STL (error %d)\n", tris);
    return 1;
  }
  if (wc_measure(maxSamples) != 0) {
    std::fprintf(stderr, "wallcheck: measurement failed\n");
    return 1;
  }

  float s[9];
  wc_summary(s);
  const float* values = wc_values();
  const float* areas = wc_areas();

  double below = 0, total = 0;
  int belowFaces = 0, sampled = (int)s[1];
  for (int t = 0; t < tris; t++) {
    float v = values[t];
    if (v < 0) continue;
    total += areas[t];
    if (v < threshold) { below += areas[t]; belowFaces++; }
  }
  double share = total > 0 ? 100.0 * below / total : 0.0;

  if (json) {
    std::printf("{\n");
    std::printf("  \"file\": \"%s\",\n", path);
    std::printf("  \"triangles\": %d,\n", tris);
    std::printf("  \"sampled\": %d,\n", sampled);
    std::printf("  \"noHit\": %d,\n", (int)s[2]);
    std::printf("  \"sizeMm\": [%.4f, %.4f, %.4f],\n", s[6], s[7], s[8]);
    std::printf("  \"thinnestMm\": %.4f,\n", s[3]);
    std::printf("  \"medianMm\": %.4f,\n", s[4]);
    std::printf("  \"meanMm\": %.4f,\n", s[5]);
    std::printf("  \"thresholdMm\": %.2f,\n", threshold);
    std::printf("  \"belowThresholdFaces\": %d,\n", belowFaces);
    std::printf("  \"belowThresholdAreaPercent\": %.2f\n", share);
    std::printf("}\n");
    return 0;
  }

  std::printf("file        %s\n", path);
  std::printf("triangles   %d\n", tris);
  std::printf("sampled     %d\n", sampled);
  std::printf("size        %.3f x %.3f x %.3f mm\n", s[6], s[7], s[8]);
  std::printf("thinnest    %.3f mm\n", s[3]);
  std::printf("median      %.3f mm\n", s[4]);
  std::printf("mean        %.3f mm\n", s[5]);
  std::printf("below %.2f  %d faces, %.2f %% of the area\n", threshold, belowFaces, share);
  if ((int)s[2] > 0) std::printf("no hit      %d faces (open surface or inverted normals)\n", (int)s[2]);
  return 0;
}
