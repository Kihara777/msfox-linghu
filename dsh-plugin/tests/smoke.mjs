// dsh-plugin 冒烟测试。
// 用法: DSH_NODE_MODULES=<dsh 的 node_modules 路径> node tests/smoke.mjs
// 用一个假的 linghud（unix socket JSON-line mock）验证工具注册、三类工具、连接配置与内嵌技能。
import { cpSync, mkdirSync, mkdtempSync, readFileSync, rmSync, symlinkSync, existsSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:net';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const pluginDir = join(here, '..');
const dshModules = process.env.DSH_NODE_MODULES;
if (!dshModules) { console.error('need DSH_NODE_MODULES'); process.exit(2); }

const work = mkdtempSync(join(tmpdir(), 'dsh-plugin-smoke-'));
process.env.HOME = work;
process.env.LINGHU_ASSISTANT_URL = 'http://127.0.0.1:1';

let failed = false;
const fail = (m) => { console.error('FAIL:', m); failed = true; };
const ok = (cond, m) => { if (!cond) fail(m); };

// --- mock linghud ---
const sockPath = join(work, 'mock-linghud.sock');
const handler = (sock) => {
  let buf = '';
  sock.on('data', (d) => {
    buf += d.toString('utf8');
    let nl;
    while ((nl = buf.indexOf('\n')) >= 0) {
      const line = buf.slice(0, nl); buf = buf.slice(nl + 1);
      let req = {};
      try { req = JSON.parse(line); } catch { /* ignore */ }
      const method = req.method;
      let result = { echoed: method };
      if (method === 'deps.get') result = { deps: [
        { id: 'ryzenadj', kind: 'binary', required: false, satisfied: true, features: 'tdp', detail: 'mock' },
        { id: 'librt', kind: 'libc', required: true, satisfied: true, features: 'all', detail: 'mock' },
      ] };
      if (method === 'state.get') result = { mode: 'smart', style: 'performance', sensors: { cpu_temp_c: 42.5 }, tdp: { available: true } };
      if (method === 'sysinfo.get') result = { hostname: 'Linglong', vendor: 'SU', product: 'ARB33P', os: 'mock' };
      sock.write(JSON.stringify({ id: req.id ?? 1, ok: true, result }) + '\n');
    }
  });
};
const server = createServer(handler);
await new Promise((r) => server.listen(sockPath, r));
const tcpServer = createServer(handler);
await new Promise((r) => tcpServer.listen(0, '127.0.0.1', r));
const tcpPort = tcpServer.address().port;

try {
  cpSync(join(pluginDir, 'index.js'), join(work, 'index.js'));
  cpSync(join(pluginDir, 'package.json'), join(work, 'package.json'));
  cpSync(join(pluginDir, 'skills'), join(work, 'skills'), { recursive: true });
  symlinkSync(dshModules, join(work, 'node_modules'), 'dir');

  const mod = await import(join(work, 'index.js'));
  const tools = {};
  let provider = null;
  mod.apply({
    tools: { register: (t) => { tools[t.name] = t; } },
    skills: { registerProvider: (fn) => { provider = fn(); } },
  });
  const want = ['linghu', 'linghu_install', 'linghu_connect', 'linghu_info', 'linghu_config', 'linghu_test', 'linghu_assistant'];
  for (const w of want) ok(!!tools[w], `tool not registered: ${w}`);
  ok(!!provider, 'skill provider not registered');

  // 用户发起连接：未确认前其他工具必须拒绝；action="test" 成功后才放行
  process.env.LINGHUD_SOCKET = sockPath;
  const blocked = await tools.linghu_info.execute({ query: 'state' }, {});
  ok(blocked.ok === false && /connection not confirmed/.test(String(blocked.error)), 'unconfirmed connection should be blocked: ' + JSON.stringify(blocked).slice(0, 200));
  const initc = await tools.linghu_connect.execute({ action: 'test' }, {});
  ok(initc.ok === true && initc.confirmed === true, 'connect action=test failed: ' + JSON.stringify(initc).slice(0, 200));

  // info（经 mock 的 state.get）
  const st = await tools.linghu_info.execute({ query: 'state' }, {});
  ok(st.ok === true && st.result?.sensors?.cpu_temp_c === 42.5, 'linghu_info state failed: ' + JSON.stringify(st).slice(0, 200));

  // config：依赖检查通过 → 走 mock
  const cf = await tools.linghu_config.execute({ action: 'tdp.set', params: { stapm_mw: 10000, fast_mw: 15000, slow_mw: 12000 } }, {});
  ok(cf.ok === true && cf.result?.echoed === 'tdp.set', 'linghu_config tdp.set failed: ' + JSON.stringify(cf).slice(0, 200));

  // test: doctor
  const doc = await tools.linghu_test.execute({ action: 'doctor' }, {});
  ok(doc.reachable === true && Array.isArray(doc.missingDeps) && doc.missingDeps.length === 0, 'doctor failed: ' + JSON.stringify(doc).slice(0, 300));

  // 通用调用保留
  const raw = await tools.linghu.execute({ method: 'sensors.get' }, {});
  ok(raw.ok === true, 'raw linghu method failed');

  // connect status：mock 上可达；本机 DMI 检测给出布尔
  const cs = await tools.linghu_connect.execute({ action: 'status' }, {});
  ok(cs.reachable === true && typeof cs.local?.isLinglong === 'boolean' && cs.remoteIsLinglong === true, 'connect status: ' + JSON.stringify(cs).slice(0, 300));
  ok(typeof cs.usb4?.present === 'boolean' && typeof cs.usb4Peer === 'string', 'connect status usb4: ' + JSON.stringify(cs.usb4));

  // connect set → 写配置；再 clear
  const setr = await tools.linghu_connect.execute({ action: 'set', transport: 'tcp', host: '10.1.2.3', port: 7777 }, {});
  ok(setr.ok === true && setr.target === 'tcp:10.1.2.3:7777', 'connect set tcp failed');
  const cfg = JSON.parse(readFileSync(join(work, '.config/linghu/connection.json'), 'utf8'));
  ok(cfg.transport === 'tcp' && cfg.host === '10.1.2.3' && cfg.port === 7777, 'connection.json content wrong: ' + JSON.stringify(cfg));
  const unreach = await tools.linghu_connect.execute({ action: 'test' }, {});
  ok(unreach.ok === false && unreach.confirmed === false, 'connect action=test to unreachable should fail: ' + JSON.stringify(unreach).slice(0, 200));
  // tcp 连接路径（连 mock 的 TCP 端口）
  const settcp = await tools.linghu_connect.execute({ action: 'set', transport: 'tcp', host: '127.0.0.1', port: tcpPort }, {});
  ok(settcp.ok === true, 'connect set tcp(mock) failed');
  const badtest = await tools.linghu_connect.execute({ action: 'test' }, {});
  ok(badtest.ok === true, 'connect action=test tcp(mock) failed');
  const tcpInfo = await tools.linghu_info.execute({ query: 'state' }, {});
  ok(tcpInfo.ok === true && tcpInfo.result?.sensors?.cpu_temp_c === 42.5, 'tcp path failed: ' + JSON.stringify(tcpInfo).slice(0, 200));
  const setssh = await tools.linghu_connect.execute({ action: 'set', transport: 'ssh', host: 'dev.lan', user: 'kix', identityFile: '/tmp/key' }, {});
  ok(setssh.ok === true && setssh.target.startsWith('ssh:kix@dev.lan'), 'connect set ssh failed');
  const setusb4 = await tools.linghu_connect.execute({ action: 'set', transport: 'usb4' }, {});
  ok(setusb4.ok === true && setusb4.target.startsWith('usb4:') && setusb4.target.endsWith(':1053'), 'connect set usb4 failed: ' + JSON.stringify(setusb4).slice(0, 200));
  const cfg4 = JSON.parse(readFileSync(join(work, '.config/linghu/connection.json'), 'utf8'));
  ok(cfg4.transport === 'usb4' && cfg4.port === 1053, 'usb4 cfg wrong: ' + JSON.stringify(cfg4));
  const cleared = await tools.linghu_connect.execute({ action: 'clear' }, {});
  ok(cleared.ok === true && !existsSync(join(work, '.config/linghu/connection.json')), 'connect clear failed');

  // install
  const nixos = await tools.linghu_install.execute({ target: 'nixos' }, {});
  ok(typeof nixos.snippet === 'string' && nixos.snippet.includes('nixosModules.linghu'), 'nixos snippet');
  const appimg = await tools.linghu_install.execute({ target: 'appimage' }, {});
  ok(Array.isArray(appimg.steps) && appimg.steps.join(' ').includes('--install-service'), 'appimage steps');

  // 模型管理：official_models / download_status
  const offPath = join(work, 'official-models.json');
  writeFileSync(offPath, JSON.stringify([{ name: 'Tiny', id: 'tiny', quant: 'Q4_K_M', tier: 'tested', size: 100, multi: false, files: [{ name: 'tiny.gguf', size: 100, url: 'http://127.0.0.1:1/tiny.gguf' }] }]));
  process.env.LINGHU_OFFICIAL_MODELS = offPath;
  process.env.LINGHU_MODELS_DIR = join(work, 'models');
  const om = await tools.linghu_assistant.execute({ action: 'official_models' }, {});
  ok(om.ok === true && om.count === 1 && om.models[0].downloaded === false, 'official_models: ' + JSON.stringify(om).slice(0, 200));
  const ds0 = await tools.linghu_assistant.execute({ action: 'download_status', modelId: 'tiny' }, {});
  ok(ds0.ok === true && ds0.state === 'absent', 'download_status absent: ' + JSON.stringify(ds0).slice(0, 200));
  mkdirSync(join(work, 'models'), { recursive: true });
  writeFileSync(join(work, 'models/tiny.gguf.part'), Buffer.alloc(50));
  const ds1 = await tools.linghu_assistant.execute({ action: 'download_status', modelId: 'tiny' }, {});
  ok(ds1.ok === true && ds1.state === 'partial' && ds1.percent === 50, 'download_status partial: ' + JSON.stringify(ds1).slice(0, 200));
  writeFileSync(join(work, 'models/tiny.gguf.part'), Buffer.alloc(100));
  const ds2 = await tools.linghu_assistant.execute({ action: 'download_status', modelId: 'tiny' }, {});
  ok(ds2.ok === true && ds2.state === 'downloaded' && existsSync(join(work, 'models/tiny.gguf')), 'download_status completed: ' + JSON.stringify(ds2).slice(0, 200));
  const om2 = await tools.linghu_assistant.execute({ action: 'official_models' }, {});
  ok(om2.ok === true && om2.models[0].downloaded === true, 'official_models downloaded flag');

  // assistant 不可达时必须明确报错（不静默通过）
  const as = await tools.linghu_assistant.execute({ action: 'health' }, {});
  ok(as.ok === false && as.error, 'assistant down should return ok:false');

  // 技能
  const list = await provider.list();
  ok(list.length === 1 && list[0].name === 'linghu', 'skill list');
  const def = await provider.get(list[0]);
  ok(def.content.includes('linghu_config') && def.content.includes('linghu_connect'), 'skill content');

  // 连不上 linghud 时必须明确报错
  process.env.LINGHUD_SOCKET = join(work, 'no-such.sock');
  const down = await tools.linghu.execute({ method: 'state.get' }, {});
  ok(down.ok === false && down.error, 'down daemon should return ok:false');
  const downInfo = await tools.linghu_info.execute({ query: 'state' }, {});
  ok(downInfo.ok === false && downInfo.error, 'down info should return ok:false');
} catch (e) {
  fail('exception: ' + (e?.stack ?? e));
} finally {
  server.close();
  tcpServer.close();
  rmSync(work, { recursive: true, force: true });
}
if (failed) process.exit(1);
console.log('smoke ok');
