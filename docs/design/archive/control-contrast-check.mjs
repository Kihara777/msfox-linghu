#!/usr/bin/env node
// 控件渲染对比度：从实拍 PNG 采样控件区域，报 top 两色与实际 WCAG 2.x 对比度。
// 目的：把「控件渲染采样」纳入对比度检查（第二轮 GPT 复核要求）。
// 用法：node docs/design/control-contrast-check.mjs <png> <x>,<y>,<w>,<h>[,label][,fg=#rrggbb] [...]
//   坐标为 PNG 原始像素（2560×1440 全屏，或活动窗口截图的自身尺寸）。
//   判定：区域里 top-1 与 top-2 两色对比度 ≥ 3:1（WCAG 非文本对比度下限）。
//   若给了 fg=#rrggbb：以该色为前景（例如控件边框色）、区域里最多的颜色为背景，
//   前提是该色在区域里真实出现（否则 FAIL 为「渲染里没有这个颜色」）。
import fs from 'node:fs';
import zlib from 'node:zlib';

function readPNG(path) {
  const b = fs.readFileSync(path);
  let pos = 8, W = 0, H = 0, bit = 0, ct = 0; const idat = [];
  while (pos < b.length) {
    const len = b.readUInt32BE(pos);
    const type = b.toString('ascii', pos + 4, pos + 8);
    const data = b.subarray(pos + 8, pos + 8 + len);
    pos += 12 + len;
    if (type === 'IHDR') { W = data.readUInt32BE(0); H = data.readUInt32BE(4); bit = data[8]; ct = data[9]; }
    else if (type === 'IDAT') idat.push(data);
    else if (type === 'IEND') break;
  }
  if (bit !== 8) throw new Error('bitdepth ' + bit);
  const bpp = ct === 6 ? 4 : ct === 2 ? 3 : ct === 0 ? 1 : null;
  if (!bpp) throw new Error('colorType ' + ct);
  const raw = zlib.inflateSync(Buffer.concat(idat));
  const stride = W * bpp;
  const out = Buffer.alloc(H * stride);
  let p = 0;
  for (let y = 0; y < H; y++) {
    const f = raw[p++]; const row = raw.subarray(p, p + stride); p += stride; const o = y * stride;
    for (let x = 0; x < stride; x++) {
      const a = x >= bpp ? out[o + x - bpp] : 0;
      const up = y > 0 ? out[o - stride + x] : 0;
      const c = (x >= bpp && y > 0) ? out[o - stride + x - bpp] : 0;
      let v = row[x];
      if (f === 1) v += a; else if (f === 2) v += up; else if (f === 3) v += (a + up) >> 1;
      else if (f === 4) { const pa = Math.abs(up - c), pb = Math.abs(a - c), pc = Math.abs(a + up - 2 * c); v += (pa <= pb && pa <= pc) ? a : (pb <= pc ? up : c); }
      out[o + x] = v & 255;
    }
  }
  return { W, H, bpp, data: out };
}

const lum = (h) => {
  const v = [1, 3, 5].map((i) => parseInt(h.slice(i, i + 2), 16) / 255)
    .map((c) => (c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4));
  return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2];
};
const ratio = (a, b) => { const [x, y] = [lum(a), lum(b)].sort((p, q) => q - p); return (x + 0.05) / (y + 0.05); };

const args = process.argv.slice(2);
if (args.length < 2) {
  console.error('用法：node control-contrast-check.mjs <png> <x>,<y>,<w>,<h>[,label] [...]');
  process.exit(2);
}
const file = args[0];
const img = readPNG(file);
console.log(`${file.split('/').pop()}  ${img.W}x${img.H}`);
let fail = 0;
for (const spec of args.slice(1)) {
  const parts = spec.split(',');
  if (parts.length < 4) { console.error('坏区域：' + spec); fail++; continue; }
  const [x0, y0, w, h] = parts.slice(0, 4).map(Number);
  const fgArg = parts.slice(4).find((p) => p.startsWith('fg='));
  const label = parts.slice(4).filter((p) => !p.startsWith('fg=')).join(',') || `${x0},${y0}`;
  const counts = new Map();
  for (let y = Math.max(0, y0); y < Math.min(img.H, y0 + h); y++) {
    for (let x = Math.max(0, x0); x < Math.min(img.W, x0 + w); x++) {
      const i = (y * img.W + x) * img.bpp;
      const key = '#' + [0, 1, 2].map((k) => img.data[i + k].toString(16).padStart(2, '0')).join('');
      counts.set(key, (counts.get(key) || 0) + 1);
    }
  }
  const top = [...counts.entries()].sort((a, b) => b[1] - a[1]).slice(0, 2);
  if (top.length < 2) { console.log(`SKIP ${label}（区域内只有一种颜色）`); continue; }
  if (fgArg) {
    const fg = fgArg.slice(3).toLowerCase();
    const fgCount = counts.get(fg) || 0;
    const bg = top[0][0] === fg ? top[1][0] : top[0][0];
    if (!fgCount) { console.log(`FAIL  ${label}  渲染里没有前景色 ${fg}（区域 top: ${top[0][0]}×${top[0][1]}）`); fail++; continue; }
    const r = ratio(fg, bg);
    const ok = r >= 3;
    if (!ok) fail++;
    console.log(`${ok ? 'PASS' : 'FAIL'}  ${r.toFixed(2).padStart(5)}:1  ${label}  fg ${fg}×${fgCount} vs bg ${bg}×${top[0][1]}`);
    continue;
  }
  const r = ratio(top[0][0], top[1][0]);
  const ok = r >= 3;
  if (!ok) fail++;
  console.log(`${ok ? 'PASS' : 'FAIL'}  ${r.toFixed(2).padStart(5)}:1  ${label}  top1 ${top[0][0]}×${top[0][1]} vs top2 ${top[1][0]}×${top[1][1]}`);
}
process.exit(fail ? 1 : 0);
