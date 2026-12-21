// Renders the golden frames and the app thumbnails from the clock look reference.
// Usage, from the repo root: node tools/gen_clock_golden.js
'use strict';
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');

const ROOT = path.resolve(__dirname, '..');
const HTML = path.join(ROOT, 'docs/superpowers/specs/2026-12-21-off-mode-clock-mockups.html');
const GOLDEN_DIR = path.join(ROOT, 'firmware/test/fixtures/clock');
const THUMB_DIR = path.join(ROOT, 'android/app/src/main/res/drawable-nodpi');

const FACE_NAMES = ['flip', 'record', 'tape', 'hifi', 'sunset'];   // order of the reference's FACES list
// Weekday 1 = Monday, day 21 in every case.
const CASES = {
  steady: { hour: 18, minute: 7, second: 23, ms: 400, hour24: false },
  hour: { hour: 10, minute: 0, second: 0, ms: 250, hour24: false },
  noon: { hour: 12, minute: 0, second: 0, ms: 400, hour24: false },
  h24: { hour: 7, minute: 5, second: 41, ms: 900, hour24: true }
};
const THUMB = { hour: 10, minute: 8, second: 30, ms: 0, hour24: false };

// The reference's face code: the text between its two marker lines.
const html = fs.readFileSync(HTML, 'utf8');
const b = html.indexOf('// FACES-BEGIN'), e = html.indexOf('// FACES-END');
if (b < 0 || e < b) throw new Error('FACES-BEGIN / FACES-END markers not found in ' + HTML);
const ref = new Function(html.slice(b, e) + '\nreturn { FACES: FACES, ctxFromFields: ctxFromFields };')();

function render(face, spec) {
  const c = ref.ctxFromFields({ hour: spec.hour, minute: spec.minute, second: spec.second, ms: spec.ms, weekday: 1, day: 21 }, spec.hour24);
  const fb = new Float32Array(64 * 64 * 3);
  ref.FACES[face].draw(fb, c);
  const out = Buffer.alloc(64 * 64 * 3);
  for (let i = 0; i < out.length; i++) out[i] = Math.min(255, Math.max(0, Math.round(fb[i])));
  return out;
}

const crcTable = new Uint32Array(256);
for (let n = 0; n < 256; n++) { let v = n; for (let k = 0; k < 8; k++) v = v & 1 ? 0xedb88320 ^ (v >>> 1) : v >>> 1; crcTable[n] = v >>> 0; }
function crc32(buf) { let v = 0xffffffff; for (const x of buf) v = crcTable[(v ^ x) & 255] ^ (v >>> 8); return (v ^ 0xffffffff) >>> 0; }
function chunk(type, data) {
  const len = Buffer.alloc(4); len.writeUInt32BE(data.length);
  const td = Buffer.concat([Buffer.from(type, 'ascii'), data]);
  const crc = Buffer.alloc(4); crc.writeUInt32BE(crc32(td));
  return Buffer.concat([len, td, crc]);
}
function png(rgb, w, h) {
  const raw = Buffer.alloc((w * 3 + 1) * h);
  for (let y = 0; y < h; y++) rgb.copy(raw, y * (w * 3 + 1) + 1, y * w * 3, (y + 1) * w * 3);   // filter byte 0
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4); ihdr[8] = 8; ihdr[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr),
    chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]);
}

function write(file, data) {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, data);
  console.log(path.relative(ROOT, file).replace(/\\/g, '/'));
}

FACE_NAMES.forEach((name, face) => {
  for (const [cs, spec] of Object.entries(CASES)) write(path.join(GOLDEN_DIR, name + '_' + cs + '.rgb'), render(face, spec));
});
FACE_NAMES.forEach((name, face) => write(path.join(THUMB_DIR, 'clock_' + name + '.png'), png(render(face, THUMB), 64, 64)));
