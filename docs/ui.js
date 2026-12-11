(function () {
  'use strict';

  const drop = document.getElementById('drop');
  const fileInput = document.getElementById('file');
  const canvas = document.getElementById('view');
  const ctx = canvas.getContext('2d');
  const rowsEl = document.getElementById('rows');
  const verdictEl = document.getElementById('verdict');
  const hintEl = document.getElementById('viewHint');
  const copyBtn = document.getElementById('copy');
  const jsonBtn = document.getElementById('json');
  const rawEl = document.getElementById('raw');
  const legend = document.getElementById('legend');
  const bar = document.getElementById('bar');
  const midLabel = document.getElementById('midLabel');
  const thresholdInput = document.getElementById('threshold');
  const thresholdValue = document.getElementById('thresholdValue');
  const thinOnlyInput = document.getElementById('thinOnly');
  const sampleButtons = {
    sampleWall: 'sample-wall-1mm.stl',
    sampleThin: 'sample-wall-0.4mm.stl',
    sampleSolid: 'sample-solid-20mm.stl'
  };

  let core = null;
  let model = null;
  let threshold = 0.8;
  let thinOnly = false;
  let angle = 0.6;
  let tilt = 0.42;
  let palette = [];
  let drag = null;

  const MAX_DRAW = 30000;
  const fmt = (n, d) => (isFinite(n) ? n.toLocaleString('en-US', { minimumFractionDigits: d, maximumFractionDigits: d }) : '—');

  // ------------------------------------------------------------- colour ----

  function hslToRgb(h, s, l) {
    s /= 100; l /= 100;
    const k = (n) => (n + h / 30) % 12;
    const a = s * Math.min(l, 1 - l);
    const f = (n) => l - a * Math.max(-1, Math.min(k(n) - 3, Math.min(9 - k(n), 1)));
    return [Math.round(255 * f(0)), Math.round(255 * f(8)), Math.round(255 * f(4))];
  }

  // ratio = thickness / limit. Red below the limit, amber at the limit,
  // green up to three times the limit, blue above.
  function colourFor(ratio) {
    let h;
    if (ratio < 1) h = 45 * Math.max(0, ratio);
    else if (ratio < 3) h = 45 + 95 * (ratio - 1) / 2;
    else h = 140 + 70 * Math.min(1, (ratio - 3) / 6);
    return hslToRgb(h, 72, 55);
  }

  const SHADES = 8;

  function shadeString(rgb, level) {
    const f = 0.55 + 0.45 * (level / (SHADES - 1));
    return 'rgb(' + Math.round(rgb[0] * f) + ',' + Math.round(rgb[1] * f) + ',' + Math.round(rgb[2] * f) + ')';
  }

  function buildPalette() {
    palette = new Array(256);
    for (let i = 0; i < 256; i++) {
      const rgb = colourFor(9 * Math.pow(i / 255, 2));
      const set = new Array(SHADES);
      for (let k = 0; k < SHADES; k++) set[k] = shadeString(rgb, k);
      palette[i] = set;
    }
    const at = (ratio, stop) => 'rgb(' + colourFor(ratio).join(',') + ') ' + stop;
    bar.style.background = 'linear-gradient(90deg, ' + at(0, '0%') + ', ' + at(1, '33%') + ', ' + at(3, '100%') + ')';
  }

  function paletteIndex(value) {
    const r = value / threshold;
    const i = Math.round(255 * Math.sqrt(Math.min(1, Math.max(0, r / 9))));
    return i;
  }

  // -------------------------------------------------------------- state ----

  function setVerdict(kind, text) {
    verdictEl.className = 'verdict ' + kind;
    verdictEl.lastElementChild.textContent = text;
  }

  function row(label, value, cls) {
    const div = document.createElement('div');
    div.className = 'row';
    const a = document.createElement('span'); a.textContent = label;
    const b = document.createElement('b'); b.textContent = value;
    if (cls) b.className = cls;
    div.append(a, b);
    rowsEl.appendChild(div);
  }

  function statsFor(m, limit) {
    const v = m.values, a = m.areas;
    let belowArea = 0, sampledArea = 0, belowFaces = 0;
    for (let i = 0; i < v.length; i++) {
      if (v[i] < 0) continue;
      sampledArea += a[i];
      if (v[i] < limit) { belowArea += a[i]; belowFaces++; }
    }
    return {
      belowShare: sampledArea > 0 ? belowArea / sampledArea : 0,
      belowFaces: belowFaces
    };
  }

  function report() {
    if (!model) return;
    const m = model;
    const s = statsFor(m, threshold);
    rowsEl.innerHTML = '';
    row('File', m.name);
    row('Triangles', m.triangles.toLocaleString());
    row('Faces measured', (m.sampled || m.triangles).toLocaleString());
    row('Size X × Y × Z', fmt(m.dims[0], 2) + ' × ' + fmt(m.dims[1], 2) + ' × ' + fmt(m.dims[2], 2) + ' mm');
    row('Thinnest wall', fmt(m.min, 3) + ' mm', m.min < threshold ? 'warn' : '');
    row('Median wall', fmt(m.median, 3) + ' mm');
    row('Mean wall', fmt(m.mean, 3) + ' mm');
    row('Below ' + fmt(threshold, 2) + ' mm', s.belowFaces.toLocaleString() + ' faces · ' + fmt(s.belowShare * 100, 1) + ' % of the area',
      s.belowFaces ? 'warn' : '');
    if (m.noHit > 0) row('No hit', m.noHit.toLocaleString() + ' faces (open or inverted)', 'warn');

    if (m.noHit === m.sampled) setVerdict('broken', 'No wall measured · check the surface');
    else if (s.belowFaces > 0) setVerdict('broken', 'Thin walls below ' + fmt(threshold, 2) + ' mm');
    else setVerdict('ok', 'No wall below ' + fmt(threshold, 2) + ' mm');

    midLabel.textContent = 'limit ' + fmt(threshold, 2) + ' mm';
    copyBtn.disabled = false;
    jsonBtn.disabled = false;
  }

  // --------------------------------------------------------------- draw ----

  function resize() {
    const w = canvas.clientWidth || 600, h = canvas.clientHeight || 340;
    const dpr = window.devicePixelRatio || 1;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr);
      canvas.height = Math.round(h * dpr);
    }
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    return { w: w, h: h };
  }

  function draw() {
    const size = resize();
    const w = size.w, h = size.h;
    ctx.clearRect(0, 0, w, h);
    if (!model) return;

    const m = model;
    const maxDim = Math.max(m.dims[0], m.dims[1], m.dims[2]) || 1;
    const scale = 0.72 * Math.min(w, h) / maxDim;
    const ca = Math.cos(angle), sa = Math.sin(angle);
    const ct = Math.cos(tilt), st = Math.sin(tilt);
    const c = m.center;
    const n = m.triangles;
    const step = Math.ceil(n / MAX_DRAW);
    const count = Math.ceil(n / step);
    const px = m.positions, sy = m.sy, sx = m.sx, dep = m.dep, order = m.order, vals = m.values;
    const nrm = m.normals, shades = m.shades;

    let k = 0;
    for (let t = 0; t < n; t += step) {
      let sum = 0;
      for (let v = 0; v < 3; v++) {
        const o = (t * 3 + v) * 3;
        const x = px[o] - c[0];
        const y = px[o + 1] - c[1];
        const z = px[o + 2] - c[2];
        const rx = x * ca + z * sa;
        const rz = -x * sa + z * ca;
        const ry = y * ct - rz * st;
        const rz2 = y * st + rz * ct;
        sx[t * 3 + v] = w / 2 + rx * scale;
        sy[t * 3 + v] = h / 2 - ry * scale;
        sum += rz2;
      }
      dep[t] = sum / 3;
      const no = t * 3;
      const nx = nrm[no], ny = nrm[no + 1], nz = nrm[no + 2];
      const nxr = nx * ca + nz * sa;
      const nzr = -nx * sa + nz * ca;
      const nyr = ny * ct - nzr * st;
      const nz2 = ny * st + nzr * ct;
      const b = 0.35 + 0.65 * Math.abs(nz2);
      shades[t] = Math.max(0, Math.min(SHADES - 1, Math.round((b - 0.35) / 0.65 * (SHADES - 1))));
      order[k++] = t;
    }

    const view = order.subarray(0, count);
    view.sort(function (a, b) { return dep[a] - dep[b]; });

    const missing = 'rgba(124, 138, 160, 0.28)';
    for (let i = 0; i < count; i++) {
      const t = view[i];
      const value = vals[t];
      if (thinOnly && (value < 0 || value >= threshold)) continue;
      ctx.fillStyle = value < 0 ? missing : palette[paletteIndex(value)][shades[t]];
      const a = t * 3;
      ctx.beginPath();
      ctx.moveTo(sx[a], sy[a]);
      ctx.lineTo(sx[a + 1], sy[a + 1]);
      ctx.lineTo(sx[a + 2], sy[a + 2]);
      ctx.closePath();
      ctx.fill();
    }
  }

  // --------------------------------------------------------------- file ----

  function setBusy(on) {
    hintEl.textContent = on ? 'Measuring…' : hintEl.textContent;
  }

  function fail(message) {
    model = null;
    rowsEl.innerHTML = '';
    setVerdict('broken', message);
    hintEl.textContent = 'No model loaded.';
    legend.classList.add('hidden');
    copyBtn.disabled = true;
    jsonBtn.disabled = true;
    rawEl.classList.add('hidden');
    ctx.clearRect(0, 0, canvas.width, canvas.height);
  }

  function use(name, bytes) {
    core.load(bytes);
    const result = core.measure(20000);
    let minX = Infinity, minY = Infinity, minZ = Infinity;
    let maxX = -Infinity, maxY = -Infinity, maxZ = -Infinity;
    const p = result.positions;
    for (let i = 0; i < p.length; i += 3) {
      if (p[i] < minX) minX = p[i];
      if (p[i + 1] < minY) minY = p[i + 1];
      if (p[i + 2] < minZ) minZ = p[i + 2];
      if (p[i] > maxX) maxX = p[i];
      if (p[i + 1] > maxY) maxY = p[i + 1];
      if (p[i + 2] > maxZ) maxZ = p[i + 2];
    }
    const n = result.triangles;
    const normals = new Float32Array(n * 3);
    for (let t = 0; t < n; t++) {
      const o = t * 9;
      const ux = p[o + 3] - p[o], uy = p[o + 4] - p[o + 1], uz = p[o + 5] - p[o + 2];
      const vx = p[o + 6] - p[o], vy = p[o + 7] - p[o + 1], vz = p[o + 8] - p[o + 2];
      const nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
      const len = Math.sqrt(nx * nx + ny * ny + nz * nz) || 1;
      normals[t * 3] = nx / len;
      normals[t * 3 + 1] = ny / len;
      normals[t * 3 + 2] = nz / len;
    }
    model = Object.assign(result, {
      name: name,
      center: [(minX + maxX) / 2, (minY + maxY) / 2, (minZ + maxZ) / 2],
      normals: normals,
      shades: new Uint8Array(n),
      sx: new Float32Array(n * 3),
      sy: new Float32Array(n * 3),
      dep: new Float32Array(n),
      order: new Uint32Array(n)
    });
    hintEl.textContent = 'Drag to turn the model.';
    legend.classList.remove('hidden');
    report();
    draw();
  }

  function readFile(file) {
    if (!core) { fail('The core is still loading.'); return; }
    const reader = new FileReader();
    reader.onload = function () {
      setBusy(true);
      setTimeout(function () {
        try {
          use(file.name, new Uint8Array(reader.result));
        } catch (err) {
          fail(err.message);
        }
        setBusy(false);
      }, 20);
    };
    reader.onerror = function () { fail('The file could not be read.'); };
    reader.readAsArrayBuffer(file);
  }

  function readSample(file) {
    if (!core) return;
    setBusy(true);
    fetch(file).then(function (r) {
      if (!r.ok) throw new Error('Cannot load the sample (' + r.status + ').');
      return r.arrayBuffer();
    }).then(function (buf) {
      try {
        use(file, new Uint8Array(buf));
      } catch (err) {
        fail(err.message);
      }
      setBusy(false);
    }).catch(function (err) {
      fail(err.message);
      setBusy(false);
    });
  }

  // -------------------------------------------------------------- export ---

  function summaryText() {
    const m = model;
    const s = statsFor(m, threshold);
    return [
      'Wall Check — ' + m.name,
      'Thinnest ' + fmt(m.min, 3) + ' mm, median ' + fmt(m.median, 3) + ' mm, mean ' + fmt(m.mean, 3) + ' mm',
      'Below ' + fmt(threshold, 2) + ' mm: ' + s.belowFaces + ' of ' + m.triangles + ' faces, ' + fmt(s.belowShare * 100, 1) + ' % of the area',
      'Size ' + fmt(m.dims[0], 2) + ' × ' + fmt(m.dims[1], 2) + ' × ' + fmt(m.dims[2], 2) + ' mm',
      'Measured with the Wall Check C++ core in WebAssembly.'
    ].join('\n');
  }

  function summaryJson() {
    const m = model;
    const s = statsFor(m, threshold);
    return JSON.stringify({
      file: m.name,
      triangles: m.triangles,
      sampled: m.sampled,
      noHit: m.noHit,
      sizeMm: m.dims.map(function (d) { return +d.toFixed(3); }),
      thinnestMm: +m.min.toFixed(4),
      medianMm: +m.median.toFixed(4),
      meanMm: +m.mean.toFixed(4),
      thresholdMm: threshold,
      belowThresholdFaces: s.belowFaces,
      belowThresholdAreaPercent: +(s.belowShare * 100).toFixed(2)
    }, null, 2);
  }

  // --------------------------------------------------------------- wire ----

  drop.addEventListener('click', function () { fileInput.click(); });
  drop.addEventListener('keydown', function (e) {
    if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); fileInput.click(); }
  });
  fileInput.addEventListener('change', function () {
    if (fileInput.files && fileInput.files[0]) readFile(fileInput.files[0]);
    fileInput.value = '';
  });
  ['dragenter', 'dragover'].forEach(function (type) {
    drop.addEventListener(type, function (e) { e.preventDefault(); drop.classList.add('hot'); });
  });
  ['dragleave', 'drop'].forEach(function (type) {
    drop.addEventListener(type, function (e) { e.preventDefault(); drop.classList.remove('hot'); });
  });
  drop.addEventListener('drop', function (e) {
    const file = e.dataTransfer.files && e.dataTransfer.files[0];
    if (file) readFile(file);
  });

  Object.keys(sampleButtons).forEach(function (id) {
    document.getElementById(id).addEventListener('click', function () { readSample(sampleButtons[id]); });
  });

  thresholdInput.addEventListener('input', function () {
    threshold = Number(thresholdInput.value);
    thresholdValue.textContent = fmt(threshold, 2) + ' mm';
    buildPalette();
    if (model) { report(); draw(); }
  });

  thinOnlyInput.addEventListener('change', function () {
    thinOnly = thinOnlyInput.checked;
    draw();
  });

  copyBtn.addEventListener('click', function () {
    if (!model) return;
    navigator.clipboard.writeText(summaryText()).then(function () {
      copyBtn.textContent = 'Copied';
      setTimeout(function () { copyBtn.textContent = 'Copy report'; }, 1400);
    });
  });

  jsonBtn.addEventListener('click', function () {
    if (!model) return;
    rawEl.textContent = summaryJson();
    rawEl.classList.remove('hidden');
    const blob = new Blob([rawEl.textContent], { type: 'application/json' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = (model.name.replace(/\.stl$/i, '') || 'model') + '-wall-check.json';
    a.click();
    setTimeout(function () { URL.revokeObjectURL(a.href); }, 4000);
  });

  canvas.addEventListener('pointerdown', function (e) {
    if (!model) return;
    drag = { x: e.clientX, y: e.clientY };
    canvas.classList.add('dragging');
    canvas.setPointerCapture(e.pointerId);
  });
  canvas.addEventListener('pointermove', function (e) {
    if (!drag) return;
    angle += (e.clientX - drag.x) * 0.01;
    tilt += (e.clientY - drag.y) * 0.006;
    tilt = Math.max(-1.3, Math.min(1.3, tilt));
    drag = { x: e.clientX, y: e.clientY };
    draw();
  });
  ['pointerup', 'pointercancel'].forEach(function (type) {
    canvas.addEventListener(type, function () {
      drag = null;
      canvas.classList.remove('dragging');
    });
  });
  window.addEventListener('resize', draw);

  // --------------------------------------------------------------- boot ----

  buildPalette();
  thresholdValue.textContent = fmt(threshold, 2) + ' mm';
  draw();

  WallCheckCore.load('wallcheck.wasm').then(function (c) {
    core = c;
    Object.keys(sampleButtons).forEach(function (id) { document.getElementById(id).disabled = false; });
    hintEl.textContent = 'Ready. Drop an STL or try a sample.';
  }).catch(function (err) {
    setVerdict('broken', err.message);
  });
})();
