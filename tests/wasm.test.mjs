import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

const here = dirname(fileURLToPath(import.meta.url));
const wasm = readFileSync(join(here, '..', 'docs', 'wallcheck.wasm'));
const { instance } = await WebAssembly.instantiate(wasm, {});
const ex = instance.exports;

const FACES = [
  [0, 2, 1], [0, 3, 2], [4, 5, 6], [4, 6, 7],
  [0, 1, 5], [0, 5, 4], [1, 2, 6], [1, 6, 5],
  [2, 3, 7], [2, 7, 6], [3, 0, 4], [3, 4, 7]
];

function box(x, y, z, s, inward) {
  const v = [
    [x, y, z], [x + s, y, z], [x + s, y + s, z], [x, y + s, z],
    [x, y, z + s], [x + s, y, z + s], [x + s, y + s, z + s], [x, y + s, z + s]
  ];
  return FACES.map((f) => {
    const t = [v[f[0]], v[f[1]], v[f[2]]];
    return inward ? [t[0], t[2], t[1]] : t;
  });
}

function binaryStl(tris) {
  const buf = new ArrayBuffer(84 + tris.length * 50);
  const dv = new DataView(buf);
  dv.setUint32(80, tris.length, true);
  let o = 84;
  for (const t of tris) {
    o += 12;
    for (const v of t) {
      dv.setFloat32(o, v[0], true);
      dv.setFloat32(o + 4, v[1], true);
      dv.setFloat32(o + 8, v[2], true);
      o += 12;
    }
    o += 2;
  }
  return new Uint8Array(buf);
}

function asciiStl(tris) {
  let s = 'solid test\n';
  for (const t of tris) {
    s += 'facet normal 0 0 0\nouter loop\n';
    for (const v of t) s += 'vertex ' + v[0] + ' ' + v[1] + ' ' + v[2] + '\n';
    s += 'endloop\nendfacet\n';
  }
  return new TextEncoder().encode(s + 'endsolid test\n');
}

function hollow(outer, wall) {
  return box(0, 0, 0, outer, false).concat(box(wall, wall, wall, outer - 2 * wall, true));
}

function run(stl) {
  ex.wc_reset();
  const ptr = ex.wc_alloc(stl.length);
  assert.ok(ptr, 'the core allocates the file');
  new Uint8Array(ex.memory.buffer, ptr, stl.length).set(stl);
  const tris = ex.wc_load(ptr, stl.length);
  assert.ok(tris > 0, 'the core loads the file');
  assert.equal(ex.wc_measure(20000), 0, 'the core measures');

  const n = ex.wc_triangles();
  const sPtr = ex.wc_alloc(36);
  ex.wc_summary(sPtr);
  const s = new Float32Array(ex.memory.buffer, sPtr, 9).slice();
  const values = new Float32Array(ex.memory.buffer, ex.wc_values(), n).slice();
  return { triangles: n, sampled: s[1], noHit: s[2], min: s[3], median: s[4], mean: s[5], values };
}

test('solid 20 mm block measures 20 mm', () => {
  const r = run(binaryStl(box(0, 0, 0, 20, false)));
  assert.equal(r.triangles, 12);
  assert.ok(Math.abs(r.min - 20) < 0.02);
  assert.ok(Math.abs(r.median - 20) < 0.02);
});

test('hollow 1 mm box measures 1 mm from both surfaces', () => {
  const r = run(binaryStl(hollow(20, 1)));
  assert.equal(r.triangles, 24);
  assert.ok(Math.abs(r.median - 1) < 0.02);
  assert.ok(Math.abs(r.min - 1) < 0.02);
  assert.equal(r.noHit, 0);
});

test('hollow 0.4 mm box measures 0.4 mm', () => {
  const r = run(binaryStl(hollow(20, 0.4)));
  assert.ok(Math.abs(r.median - 0.4) < 0.02);
});

test('an open box reports faces without a hit', () => {
  const stl = binaryStl(box(0, 0, 0, 20, false));
  const open = stl.slice(0, stl.length - 100);
  new DataView(open.buffer).setUint32(80, 10, true);
  assert.ok(run(open).noHit > 0);
});

test('ASCII STL parses and measures', () => {
  const r = run(asciiStl(box(0, 0, 0, 2, false)));
  assert.equal(r.triangles, 12);
  assert.ok(Math.abs(r.median - 2) < 0.01);
});

test('a short file is rejected', () => {
  ex.wc_reset();
  const ptr = ex.wc_alloc(8);
  new Uint8Array(ex.memory.buffer, ptr, 8).fill(0);
  assert.ok(ex.wc_load(ptr, 8) < 0);
});

test('the 1 mm demo file matches the core', () => {
  const buf = readFileSync(join(here, '..', 'docs', 'sample-wall-1mm.stl'));
  const r = run(new Uint8Array(buf));
  assert.equal(r.triangles, 24);
  assert.ok(Math.abs(r.median - 1) < 0.02);
});
