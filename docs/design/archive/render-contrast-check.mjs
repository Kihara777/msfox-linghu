import fs from 'node:fs';
import zlib from 'node:zlib';
function readPNG(path) {
  const b = fs.readFileSync(path);
  let pos = 8, W=0, H=0, bit = 0, ct = 0; const idat = [];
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
const lum = (h) => { const v=[1,3,5].map(i=>parseInt(h.slice(i,i+2),16)/255).map(c=>c<=0.04045?c/12.92:((c+0.055)/1.055)**2.4); return 0.2126*v[0]+0.7152*v[1]+0.0722*v[2]; };
const ratio = (a,b) => { const [x,y]=[lum(a),lum(b)].sort((p,q)=>q-p); return (x+0.05)/(y+0.05); };
// 用法：node docs/design/render-contrast-check.mjs <png>[...]
const files = process.argv.slice(2);
if (!files.length) { console.error('用法：node render-contrast-check.mjs <png> [...]'); process.exit(2); }
for (const file of files) {
  const { W, H, bpp, data } = readPNG(file);
  const name = file.split('/').pop();
  const counts = new Map();
  for (let y = 100; y < 1250; y += 2) for (let x = 260; x < 2050; x += 2) {
    const i = (y * W + x) * bpp;
    const key = '#' + [0,1,2].map(k => data[i+k].toString(16).padStart(2,'0')).join('');
    counts.set(key, (counts.get(key) || 0) + 1);
  }
  const top = [...counts.entries()].sort((a,b)=>b[1]-a[1]).slice(0, 10);
  console.log(name, `${W}x${H} bpp=${bpp}`, 'top:');
  for (const [k, n] of top) console.log(' ', k, n);
  const bg = top[0][0];
  const bright = top.filter(([,n]) => n > 200).map(([k]) => k).sort((a,b)=>lum(b)-lum(a))[0];
  console.log('  bg', bg, 'brightest', bright, 'ratio', ratio(bg, bright).toFixed(2));
}
