// Loader for the C++ core compiled to WebAssembly. No emscripten, no libc:
// the module exports plain C functions and one memory.

(function (root) {
  'use strict';

  const ERRORS = {
    '-1': 'The file is empty or unreadable.',
    '-10': 'The ASCII STL has no complete triangles.',
    '-11': 'The mesh is too big for the core.',
    '-12': 'Not enough memory for the vertices.',
    '-13': 'The ASCII STL ended early.',
    '-20': 'The file is too small to be a binary STL.',
    '-21': 'The binary STL has zero triangles.',
    '-22': 'The binary STL header does not match the file size.',
    '-23': 'The mesh is too big for the core.',
    '-24': 'Not enough memory for the vertices.'
  };

  function errorText(code) {
    return ERRORS[String(code)] || 'The core rejected the file (' + code + ').';
  }

  function Core(exports) {
    this.ex = exports;
  }

  Core.prototype.reset = function () {
    this.ex.wc_reset();
  };

  Core.prototype.load = function (bytes) {
    const ex = this.ex;
    ex.wc_reset();
    const ptr = ex.wc_alloc(bytes.byteLength);
    if (!ptr) throw new Error('The file is too big for the core.');
    new Uint8Array(ex.memory.buffer, ptr, bytes.byteLength).set(bytes);
    const tris = ex.wc_load(ptr, bytes.byteLength);
    if (tris <= 0) throw new Error(errorText(tris));
    return tris;
  };

  Core.prototype.measure = function (maxSamples) {
    const ex = this.ex;
    const rc = ex.wc_measure(maxSamples || 20000);
    if (rc !== 0) throw new Error('Measurement failed (code ' + rc + ').');

    const n = ex.wc_triangles();
    const summaryPtr = ex.wc_alloc(36);
    if (!summaryPtr) throw new Error('Not enough memory for the result.');
    ex.wc_summary(summaryPtr);

    const buf = ex.memory.buffer;
    const s = new Float32Array(buf, summaryPtr, 9).slice();
    const values = new Float32Array(buf, ex.wc_values(), n).slice();
    const areas = new Float32Array(buf, ex.wc_areas(), n).slice();
    const positions = new Float32Array(buf, ex.wc_positions(), n * 9).slice();

    return {
      triangles: n,
      sampled: s[1],
      noHit: s[2],
      min: s[3],
      median: s[4],
      mean: s[5],
      dims: [s[6], s[7], s[8]],
      values: values,
      areas: areas,
      positions: positions
    };
  };

  async function load(url) {
    const res = await fetch(url);
    if (!res.ok) throw new Error('Cannot load the core (' + res.status + ').');
    const bytes = await res.arrayBuffer();
    const { instance } = await WebAssembly.instantiate(bytes, {});
    if (!instance.exports.wc_load) throw new Error('The core has no wc_load export.');
    return new Core(instance.exports);
  }

  root.WallCheckCore = { load: load };
})(typeof window !== 'undefined' ? window : globalThis);
