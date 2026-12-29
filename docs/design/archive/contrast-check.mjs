#!/usr/bin/env node
// 对比度复核：读 qt-app/tokens.h 的 hex 常量 → WCAG 2.x 相对亮度比 → 断言设计值达到 AA。
// 用法：node docs/design/contrast-check.mjs
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

const here = dirname(fileURLToPath(import.meta.url));
const src = readFileSync(join(here, '../../qt-app/tokens.h'), 'utf8');
const tok = {};
for (const m of src.matchAll(/inline constexpr const char \*(\w+) = "(#[0-9A-Fa-f]{6})";/g)) tok[m[1]] = m[2];

const lum = (hex) => {
  const [r, g, b] = [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16) / 255)
    .map((c) => (c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4));
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
};
const ratio = (a, b) => {
  const [x, y] = [lum(a), lum(b)].sort((p, q) => q - p);
  return (x + 0.05) / (y + 0.05);
};
let fail = 0;
const check = (label, fg, bg, min) => {
  const v = ratio(tok[fg], tok[bg]);
  const ok = v >= min;
  if (!ok) fail++;
  console.log(`${ok ? 'PASS' : 'FAIL'}  ${v.toFixed(2).padStart(5)}:1  ${label}  (${fg} ${tok[fg]} on ${bg} ${tok[bg]}, min ${min})`);
};
const bgs = ['Bg0', 'Bg1', 'Bg2', 'SurfaceHover', 'SurfaceSelected'];
for (const bg of bgs) {
  check(`主文字 ${bg}`, 'TextPrimary', bg, 4.5);
  check(`次文字 ${bg}`, 'TextSecondary', bg, 4.5);
  check(`弱文字 ${bg}`, 'TextMuted', bg, 4.5);
  check(`焦点环 ${bg}`, 'FocusRing', bg, 3);
  check(`控件边 ${bg}`, 'BorderControl', bg, 3);
}
for (const c of ['Violet', 'Cyan', 'Success', 'Warning', 'Error', 'Info']) check(`强调 ${c} on Bg1`, c, 'Bg1', 4.5);
check('金底深字', 'OnBright', 'Gold', 4.5);
check('金 hover 深字', 'OnBright', 'GoldHover', 4.5);
check('金 pressed 深字', 'OnBright', 'GoldPressed', 4.5);
check('白字在金上（应 <3，不可用）', 'TextPrimary', 'Gold', 1.0);
check('青填充对轨道', 'Cyan', 'MeterTrack', 3);
check('轨道对 Bg1', 'MeterTrack', 'Bg1', 3);
console.log(fail === 0 ? '\n全部 CHECK 通过（设计值；不等于最终渲染像素实测）' : `\n${fail} 项未达阈值`);
process.exit(fail === 0 ? 0 : 1);
