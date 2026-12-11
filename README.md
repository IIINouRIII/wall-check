# Wall Check

[![tests](https://github.com/IIINouRIII/wall-check/actions/workflows/tests.yml/badge.svg)](https://github.com/IIINouRIII/wall-check/actions/workflows/tests.yml)
[![license: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

**Wall thickness of an STL mesh, in your browser.** Drop a file and every
surface point gets a thickness from a ray that crosses the wall. The result is a
colour map, plus the thinnest wall, the median and the share of the area below
your limit.

The core is C++, compiled to WebAssembly. No install, no account, no upload —
the file is read in your browser and never leaves your computer.

![Wall Check window: a 0.4 mm hollow box in orange, report with thinnest 0.400 mm, median 0.400 mm and 100 % of the area below 0.80 mm](docs/screenshot.png)

**[Open the app →](https://iiinouriii.github.io/wall-check/)** · three built-in
samples: a 1 mm wall, a 0.4 mm wall and a solid 20 mm block.

## Why

Thin walls are the first reason a printed part or a milled crown fails. Most
tools that show wall thickness are part of a CAD seat or a slicer. Wall Check is
one static page: useful before a print, before a mill job and before you send a
file to a colleague.

## What it reports

| Value | Meaning |
| --- | --- |
| Thinnest wall | Smallest distance found on any measured face |
| Median wall | Middle value — a robust typical thickness |
| Mean wall | Average over all measured faces |
| Below the limit | Faces and share of the surface area under your limit |
| No hit | Faces where no wall was found: open surface or inverted normal |
| Size X × Y × Z | Bounding box in millimetres |

The limit is a slider from 0.2 mm to 2 mm. The colour map goes from red (below
the limit) through amber (at the limit) to green and blue (thick). "Show only
thin walls" hides the rest.

## How the maths works

- **A ray per face.** For every sampled triangle, the code starts a ray at the
  centroid, a tiny step off the surface, and looks for the nearest hit on
  another triangle. The distance is the wall at that point.
- **Both directions.** A ray goes inwards along the inverted normal and
  outwards along the normal; the smaller positive distance wins. This matters
  for the inner surface of a cavity: the wall is behind it, not across the
  cavity.
- **Speed.** Triangles are bucketed into a uniform grid. A 3D DDA walk visits
  only the cells along the ray and stops as soon as a hit is nearer than the
  cell exit. Big triangles that do not fit the grid go into a short list that is
  always tested.
- **Sampling.** Up to 20 000 faces are measured, evenly strided over the file.
  All faces get their area, so the area share stays correct.
- **Median** is a heap sort of the hit distances, so a few bad faces cannot
  move it. **Mean** is unweighted, one value per measured face.

## How it is built

| File | Role |
| --- | --- |
| `core/wallcheck.cpp` | The engine. Freestanding C++17: no libc, no STL, no exceptions. Binary and ASCII STL parser, grid, DDA ray casting, statistics. |
| `docs/wallcheck.wasm` | The same C++ file compiled for wasm32 — 11 KB |
| `docs/wasm.js` | Loads the module, copies the file into wasm memory, reads the result back |
| `docs/ui.js` | Report, controls, colour map on a canvas, drag to turn, copy and JSON |
| `cli/main.cpp` | `wallcheck model.stl` for the command line, text or `--json` |

There is no emscripten and no runtime library in the wasm build: the core has
its own 64 MB bump allocator, so JavaScript hands it a pointer and a length.

## Build it

Windows, with the C++ workload of Visual Studio (Clang and wasm-ld are in the
same install):

```bat
build.bat        :: build\wallcheck.exe and build\test_core.exe
build-wasm.bat   :: docs\wallcheck.wasm
```

Linux or macOS:

```bash
clang++ -std=c++17 -O2 -o wallcheck cli/main.cpp core/wallcheck.cpp
clang++ -std=c++17 -O2 -o test_core tests/test_core.cpp core/wallcheck.cpp && ./test_core
clang++ --target=wasm32 -std=c++17 -O2 -ffreestanding -fno-exceptions -fno-rtti -nostdlib \
  -Wl,--no-entry -Wl,--export-all -Wl,--export-memory \
  -o docs/wallcheck.wasm core/wallcheck.cpp
```

Then serve the folder: `python -m http.server 8771 --bind 127.0.0.1` and open
`http://127.0.0.1:8771/`.

```bash
./wallcheck docs/sample-wall-0.4mm.stl --threshold 0.8
./wallcheck part.stl --threshold 0.6 --json
```

## Tests

- `tests/test_core.cpp` — 13 checks on meshes built in memory: a solid 20 mm
  block, hollow boxes with a 1 mm and a 0.4 mm wall, an open box, a single
  triangle and a short file. The thickness must match the analytic answer.
- `tests/wasm.test.mjs` — 7 checks against the wasm build in Node, including the
  shipped 1 mm sample.
- `docs/tests.html` — 12 checks in the browser against the same wasm file.

GitHub Actions builds the native core, the command line tool and the wasm
module on every push and runs both suites.

## Limits

- It measures a wall, not a gap: two separate bodies count as "no hit".
- The surface normal comes from the triangle winding. A mesh with mixed winding
  gives wrong directions; those faces show as "no hit".
- The answer is a ray sample, not the exact medial axis. Very curved surfaces
  and sharp corners read a little high.
- Units are read as millimetres. STL has no units.
- No repair, no OBJ or 3MF. The wasm build holds one file at a time.

## License

MIT.
