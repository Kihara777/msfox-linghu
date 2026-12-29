// dsh-plugin 冒烟测试。
// 用法: DSH_NODE_MODULES=<dsh 的 node_modules 路径> [LINGHUD_BIN=<linghud 路径>] node tests/smoke.mjs
// 需要 dsh 安装里的 @deepseek-ai/dsh-tools（用软链提供，不改仓库）。
import { cpSync, mkdtempSync, mkdirSync, rmSync, symlinkSync } from 'node:fs';
import { spawn } from 'node:child_process';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const pluginDir = join(here, '..');
const dshModules = process.env.DSH_NODE_MODULES;
if (!dshModules) { console.error('need DSH_NODE_MODULES'); process.exit(2); }

const work = mkdtempSync(join(tmpdir(), 'dsh-plugin-smoke-'));
process.env.HOME = work; // 隔离 ~/.config/linghud/addr，保证 down 测试走本地 socket

let failed = false;
const fail = (m) => { console.error('FAIL:', m); failed = true; };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

try {
  cpSync(join(pluginDir, 'index.js'), join(work, 'index.js'));
  cpSync(join(pluginDir, 'package.json'), join(work, 'package.json'));
  symlinkSync(dshModules, join(work, 'node_modules'));
  const mod = await import(join(work, 'index.js'));
  const tools = {};
  mod.apply({ tools: { register: (t) => { tools[t.name] = t; } } });
  if (!tools.linghu || !tools.linghu_install) fail('tools not registered: ' + Object.keys(tools));

  const nixos = await tools.linghu_install.execute({ target: 'nixos' }, {});
  if (!nixos.snippet?.includes('kix.linghud')) fail('nixos snippet');
  const generic = await tools.linghu_install.execute({ target: 'generic' }, {});
  if (!Array.isArray(generic.steps) || generic.steps.length < 3) fail('generic steps');

  // 连不上 linghud 时必须明确报错（不静默通过）
  process.env.LINGHUD_SOCKET = join(work, 'no-such.sock');
  const down = await tools.linghu.execute({ method: 'state.get' }, {});
  if (down.ok !== false || !down.error) fail('down daemon should return ok:false');

  const lld = process.env.LINGHUD_BIN;
  if (lld) {
    const sock = join(work, 's.sock');
    const daemon = spawn(lld, [], { env: { ...process.env, LINGHUD_SOCKET: sock, LINGHUD_STATE: join(work, 'state'), LINGHUD_DRYRUN: '1' }, stdio: 'ignore' });
    process.env.LINGHUD_SOCKET = sock;
    for (let i = 0; i < 50; i++) { try { const r = await tools.linghu.execute({ method: 'deps.get' }, {}); if (r.ok) break; } catch {} await sleep(100); }
    const st = await tools.linghu.execute({ method: 'state.get' }, {});
    if (!st.ok || typeof st.result?.sensors !== 'object') fail('state.get via daemon');
    try { daemon.kill('SIGTERM'); } catch {}
  }
  console.log(failed ? 'DSH-PLUGIN: FAIL' : 'DSH-PLUGIN: OK');
} catch (e) {
  console.error('error:', e?.stack || e);
  failed = true;
} finally {
  rmSync(work, { recursive: true, force: true });
  process.exit(failed ? 1 : 0);
}
