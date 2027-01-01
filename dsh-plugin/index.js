/** 玲狐（Linghu）DSH 插件：与 qt-app 功能对齐的三类工具 + 连接管理 + 内嵌技能。
 *
 * 工具：
 *   linghu_info      信息收集展示（state / sensors / sysinfo / deps / mode / profiles / tdp / gpu / vdisplay / sunshine / hotspot / btkeyboard / touchpad / events）
 *   linghu_config    功能配置（mode.set / style.set / profile.set / tdp.set / fan.set / led.set / touchpad.set / vdisplay.set / hotspot.start|stop / btkeyboard.set / gpu.set|apply / policy.apply / events.set）
 *   linghu_test      运行测试（doctor / calibrate.* / gpu.verify* / power.probe* / events.simulate）
 *   linghu_assistant 玲狐小姐（本地 llama-server OpenAI 兼容：chat / models / health）
 *   linghu_connect   玲珑检测 + 连接方式（本机 socket / 远程 tcp / 远程 ssh 隧道）
 *   linghu_install   安装说明（NixOS / generic / AppImage 安装服务）
 *   linghu           通用原始调用（向下兼容）
 *
 * 内嵌技能：linghu（skills/linghu/SKILL.md），说明工具用法、连接配置与安全边界。
 */
import { connect } from 'node:net';
import { existsSync, mkdirSync, readFileSync, renameSync, statSync, unlinkSync, writeFileSync } from 'node:fs';
import { homedir, networkInterfaces, tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { defineTool } from '@deepseek-ai/dsh-tools';

export const name = 'linghu';
export const inject = ['tools', 'skills'];

const HERE = dirname(fileURLToPath(import.meta.url));
const SKILL_NAME = 'linghu';
const SKILL_FILE = join(HERE, 'skills', SKILL_NAME, 'SKILL.md');
const SKILL_BODY = () => readFileSync(SKILL_FILE, 'utf8');

/** 每个方法需要哪些 feature（对应 deps.get 的 dep.features 标签）。 */
const METHOD_FEATURES = {
  'sensors.get': ['sensors'],
  'state.get': ['sensors'],
  'fan.set': ['ec', 'fan'],
  'led.set': ['ec', 'led'],
  'touchpad.set': ['touchpad'],
  'tdp.get': ['tdp'],
  'tdp.set': ['tdp'],
  'mode.set': ['tdp', 'ec', 'fan'],
  'style.set': ['tdp', 'ec', 'fan'],
  'policy.apply': ['tdp', 'ec', 'fan'],
  'vdisplay.set': ['vdisplay'],
  'hotspot.start': ['hotspot'],
  'hotspot.stop': ['hotspot'],
  'btkeyboard.get': [],
  'btkeyboard.set': [],
  'events.get': ['events'],
  'events.set': ['events'],
  'events.simulate': ['events'],
  'calibrate.start': ['tdp', 'ec', 'fan', 'sensors'],
  'power.probe': ['tdp', 'ec', 'fan'],
};

const INFO_METHODS = {
  state: 'state.get',
  sensors: 'sensors.get',
  sysinfo: 'sysinfo.get',
  deps: 'deps.get',
  mode: 'mode.get',
  profiles: 'profiles.get',
  tdp: 'tdp.get',
  gpu: 'gpu.get',
  vdisplay: 'vdisplay.get',
  sunshine: 'sunshine.get',
  hotspot: 'hotspot.get',
  btkeyboard: 'btkeyboard.get',
  touchpad: 'touchpad.get',
  events: 'events.get',
};

const CONFIG_ACTIONS = [
  'mode.set', 'style.set', 'profile.set', 'tdp.set', 'fan.set', 'led.set',
  'touchpad.set', 'vdisplay.set', 'hotspot.start', 'hotspot.stop',
  'btkeyboard.set', 'gpu.set', 'gpu.apply', 'policy.apply', 'events.set',
];

const TEST_ACTIONS = [
  'doctor', 'calibrate.start', 'calibrate.status', 'calibrate.apply',
  'calibrate.discard', 'calibrate.cancel', 'gpu.verify', 'gpu.verify.status',
  'power.probe', 'power.probe.status', 'events.simulate',
];

const ALL_METHODS = [
  'deps.get', 'state.get', 'sensors.get', 'mode.get', 'mode.set', 'style.set',
  'profiles.get', 'profile.set', 'policy.apply', 'fan.set', 'led.set',
  'touchpad.set', 'tdp.get', 'tdp.set', 'vdisplay.get', 'vdisplay.set',
  'hotspot.get', 'hotspot.start', 'hotspot.stop', 'btkeyboard.get', 'btkeyboard.set',
  'sunshine.get', 'sysinfo.get', 'gpu.get', 'gpu.set', 'gpu.apply', 'gpu.verify',
  'gpu.verify.status', 'calibrate.start', 'calibrate.status', 'calibrate.apply',
  'calibrate.discard', 'calibrate.cancel', 'power.probe', 'power.probe.status',
  'events.get', 'events.set', 'events.simulate', 'sensors.subscribe', 'sensors.unsubscribe',
];

// ---------------------------------------------------------------------------
// 连接配置
// ---------------------------------------------------------------------------

function parseHostPort(spec) {
  if (spec.startsWith('/') || spec.endsWith('.sock')) return { transport: 'socket', socket: spec };
  const i = spec.lastIndexOf(':');
  if (i > 0) return { transport: 'tcp', host: spec.slice(0, i) || '127.0.0.1', port: Number(spec.slice(i + 1)) };
  return { transport: 'socket', socket: spec };
}

function configFile() { return join(homedir(), '.config/linghu/connection.json'); }

function readConfigFile() {
  for (const p of [configFile(), join(homedir(), '.config/linghud/addr')]) {
    try {
      const s = readFileSync(p, 'utf8').trim();
      if (!s) continue;
      const o = JSON.parse(s);
      if (o && typeof o === 'object') {
        if (o.transport === 'tcp' && o.host && o.port) return { transport: 'tcp', host: String(o.host), port: Number(o.port), source: p };
        if (o.transport === 'socket' && o.socket) return { transport: 'socket', socket: String(o.socket), source: p };
        if (o.transport === 'ssh' && o.host) {
          return {
            transport: 'ssh', host: String(o.host), user: o.user ? String(o.user) : undefined,
            port: o.port ?? o.sshPort ?? 22, identityFile: o.identityFile ? String(o.identityFile) : undefined,
            remoteSocket: o.remoteSocket ? String(o.remoteSocket) : '/run/linghud.sock',
            sshOptions: Array.isArray(o.sshOptions) ? o.sshOptions.map(String) : undefined, source: p,
          };
        }
        if (o.transport === 'usb4') {
          return {
            transport: 'usb4', host: o.host ? String(o.host) : undefined,
            port: Number(o.port ?? USB4_PORT), source: p,
          };
        }
      }
    } catch { /* 非法 JSON 或文件缺失：取下一处 */ }
    try {
      const s = readFileSync(p, 'utf8').trim();
      if (s) { const t = parseHostPort(s); t.source = p; return t; }
    } catch { /* ignore */ }
  }
  return null;
}

/** 当前生效的连接目标。优先级：env LINGHUD_ADDR/LINGHUD_TCP → 配置文件 → LINGHUD_SOCKET → /run/linghud.sock。 */
function target() {
  const env = process.env.LINGHUD_ADDR || process.env.LINGHUD_TCP;
  if (env) { const t = parseHostPort(env); t.source = 'env'; return t; }
  const cfg = readConfigFile();
  if (cfg) return cfg;
  return { transport: 'socket', socket: process.env.LINGHUD_SOCKET || '/run/linghud.sock', source: 'default' };
}

function describeTarget(t) {
  if (t.transport === 'socket') return `unix:${t.socket}`;
  if (t.transport === 'tcp') return `tcp:${t.host}:${t.port}`;
  if (t.transport === 'ssh') return `ssh:${t.user ? t.user + '@' : ''}${t.host}:${t.port} → ${t.remoteSocket}`;
  if (t.transport === 'usb4') return `usb4:${t.host || usb4DefaultPeer()}:${t.port ?? USB4_PORT}`;
  return JSON.stringify(t);
}

const USB4_PORT = 1053;                        // linghud TCP 默认端口（NixOS services.linghu.tcp）
const USB4_PEER_FROM_HOST = '169.254.20.3';   // 主机侧看到的玲珑（设备侧 udev 固定这个地址）
const USB4_PEER_FROM_DEVICE = '169.254.20.2'; // 玲珑侧看到的主机

/** USB4 host-to-host 链路探测：thunderbolt* 网络接口、carrier、IPv4 地址。 */
function detectUsb4() {
  const out = { present: false, carrier: false, interfaces: [] };
  try {
    for (const [name, addrs] of Object.entries(networkInterfaces())) {
      if (!/^thunderbolt\d+$/i.test(name)) continue;
      out.present = true;
      let carrier = null;
      try { carrier = readFileSync(`/sys/class/net/${name}/carrier`, 'utf8').trim() === '1'; } catch { /* 没有 carrier 文件 */ }
      if (carrier === true) out.carrier = true;
      out.interfaces.push({
        name,
        carrier,
        addresses: (addrs || []).filter((a) => a.family === 'IPv4').map((a) => a.address),
      });
    }
  } catch { /* ignore */ }
  return out;
}

/** USB4 对端地址：本机是玲珑 → 主机（.2），否则 → 玲珑（.3）。 */
function usb4DefaultPeer() {
  return detectLocal().isLinglong ? USB4_PEER_FROM_DEVICE : USB4_PEER_FROM_HOST;
}

/** 玲珑硬件检测（本机）：DMI 产品名 ARB33P（系统/主板）+ vendor SU 是玲珑的标识。 */
function detectLocal() {
  const read = (p) => { try { return readFileSync(p, 'utf8').trim(); } catch { return ''; } };
  const product = read('/sys/class/dmi/id/product_name');
  const vendor = read('/sys/class/dmi/id/sys_vendor');
  const board = read('/sys/class/dmi/id/board_name');
  const isLinglong = /ARB33P/i.test(product) || /ARB33P/i.test(board);
  return { isLinglong, dmi: { product, vendor, board } };
}

// ---------------------------------------------------------------------------
// linghud 调用（unix socket / tcp / ssh 隧道）
// ---------------------------------------------------------------------------

function rawCall(sock, method, params, timeoutMs) {
  return new Promise((resolve) => {
    const s = sock.path ? connect(sock.path) : connect(sock.port, sock.host);
    let buf = '';
    let done = false;
    const finish = (value) => {
      if (done) return;
      done = true;
      s.destroy();
      resolve(value);
    };
    s.setTimeout(timeoutMs, () => finish({ ok: false, error: `linghud timeout after ${timeoutMs}ms` }));
    s.on('error', (err) => finish({ ok: false, error: `cannot reach linghud (${sock.label}): ${err.code ?? err.message}` }));
    s.on('connect', () => { s.write(JSON.stringify({ id: 1, method, ...params }) + '\n'); });
    s.on('data', (chunk) => {
      buf += chunk.toString('utf8');
      const nl = buf.indexOf('\n');
      if (nl >= 0) {
        const line = buf.slice(0, nl);
        try { finish(JSON.parse(line)); }
        catch { finish({ ok: false, error: `linghud sent non-JSON: ${line.slice(0, 200)}` }); }
      }
    });
    s.on('close', () => { if (!done) finish({ ok: false, error: 'linghud closed the connection before replying' }); });
  });
}

function killQuiet(child) {
  try { child.kill('SIGTERM'); } catch { /* ignore */ }
}

async function callViaSsh(t, method, params, timeoutMs) {
  const local = join(tmpdir(), `linghu-ssh-${process.pid}-${Math.random().toString(36).slice(2, 8)}.sock`);
  const args = ['-o', 'BatchMode=yes', '-o', 'ExitOnForwardFailure=yes', '-o', 'StrictHostKeyChecking=accept-new', '-N', '-L',
    `${local}:${t.remoteSocket || '/run/linghud.sock'}`];
  if (t.port) args.push('-p', String(t.port));
  if (t.identityFile) args.push('-i', t.identityFile);
  if (Array.isArray(t.sshOptions)) args.push(...t.sshOptions);
  args.push(t.user ? `${t.user}@${t.host}` : t.host);
  const child = spawn('ssh', args, { stdio: ['ignore', 'ignore', 'pipe'] });
  let stderr = '';
  child.stderr.on('data', (d) => { stderr += d.toString('utf8'); });
  try {
    let ready = false;
    for (let i = 0; i < 60; i++) {
      if (child.exitCode !== null) break;
      if (existsSync(local)) { ready = true; break; }
      await new Promise((r) => setTimeout(r, 100));
    }
    if (!ready) {
      return { ok: false, error: `ssh tunnel failed (${t.user ? t.user + '@' : ''}${t.host}): ${stderr.trim() || 'local socket never appeared'}` };
    }
    return await rawCall({ path: local, label: `ssh:${t.host}` }, method, params, Math.min(timeoutMs, 5000));
  } finally {
    killQuiet(child);
    try { unlinkSync(local); } catch { /* ignore */ }
  }
}

async function callDaemon(method, params = {}, timeoutMs = 5000, opts = {}) {
  if (!opts.unconfirmed && !connected) return connectionGate();
  const t = target();
  if (t.transport === 'ssh') return callViaSsh(t, method, params, timeoutMs);
  if (t.transport === 'usb4') {
    const host = t.host || usb4DefaultPeer();
    const port = t.port ?? USB4_PORT;
    return rawCall({ host, port, label: `usb4:${host}:${port}` }, method, params, timeoutMs);
  }
  if (t.transport === 'tcp') return rawCall({ host: t.host, port: t.port, label: `tcp:${t.host}:${t.port}` }, method, params, timeoutMs);
  return rawCall({ path: t.socket, label: `unix:${t.socket}` }, method, params, timeoutMs);
}

// 连接状态：由用户发起 → linghu_connect action="test" 成功 → 其他工具才放行。
// 进程内状态；set/clear 后回到未确认，必须重新 test。
let connected = false;

function connectionGate() {
  return {
    ok: false,
    error: 'connection not confirmed: the connection must be initiated by the user — call linghu_connect action="test" (after action="set" if needed) and let it succeed before using other linghu tools',
  };
}

function featureMissing(depsResult, features) {
  const deps = depsResult?.result?.deps ?? [];
  const missing = [];
  for (const f of features) {
    for (const d of deps) {
      const tags = String(d.features ?? '').split(',');
      if (!tags.includes(f)) continue;
      if (!d.satisfied) missing.push({ id: d.id, feature: f, detail: d.detail });
    }
  }
  return missing;
}

/** 调硬件方法前检查依赖；缺就明确拒绝（不静默通过）。 */
async function callWithDeps(method, params) {
  const features = METHOD_FEATURES[method];
  if (features && features.length > 0) {
    const deps = await callDaemon('deps.get');
    if (!deps.ok) return deps;
    const missing = featureMissing(deps, features);
    if (missing.length > 0) {
      return { ok: false, error: 'missing dependencies', method, features, missing };
    }
  }
  return callDaemon(method, params);
}

// ---------------------------------------------------------------------------
// 玲狐小姐（本地 llama-server，OpenAI 兼容）
// ---------------------------------------------------------------------------

function modelsDir() {
  return process.env.LINGHU_MODELS_DIR || join(homedir(), '.local/share/linghu/models');
}

function officialModelsFile() {
  const cands = [
    process.env.LINGHU_OFFICIAL_MODELS,
    '/run/current-system/sw/share/linghu/official-models.json',
    '/usr/share/linghu/official-models.json',
    '/opt/linghu/usr/share/linghu/official-models.json',
  ].filter(Boolean);
  for (const p of cands) if (existsSync(p)) return p;
  return '';
}

function readOfficialModels() {
  const p = officialModelsFile();
  if (!p) return { ok: false, error: 'official-models.json not found (set LINGHU_OFFICIAL_MODELS to its path; shipped with linghu-qt / the AppImage under share/linghu/)' };
  try { return { ok: true, path: p, models: JSON.parse(readFileSync(p, 'utf8')) }; }
  catch (e) { return { ok: false, error: 'cannot parse ' + p + ': ' + e.message }; }
}

function modelById(models, id) {
  return (models ?? []).find((m) => m.id === id || m.name === id);
}

function fileSize(p) {
  try { return statSync(p).size; } catch { return -1; }
}

function assistantBase() {
  return (process.env.LINGHU_ASSISTANT_URL || 'http://127.0.0.1:8080').replace(/\/+$/, '');
}

async function assistantJson(path, init = {}, timeoutMs = 60000) {
  try {
    const res = await fetch(assistantBase() + path, { ...init, signal: AbortSignal.timeout(timeoutMs) });
    const text = await res.text();
    let body;
    try { body = JSON.parse(text); } catch { body = text; }
    if (!res.ok) return { ok: false, httpStatus: res.status, error: `llama-server HTTP ${res.status}`, body };
    return { ok: true, body };
  } catch (err) {
    return { ok: false, error: `cannot reach llama-server at ${assistantBase()} (${err.name === 'TimeoutError' ? 'timeout' : err.message})` };
  }
}

const jsonOutput = {
  schema: { type: 'json' },
  render: (_args, value) => [{ type: 'text', text: JSON.stringify(value) }],
};

// ---------------------------------------------------------------------------
// 技能 provider
// ---------------------------------------------------------------------------

const SKILL_CANDIDATE = {
  name: SKILL_NAME,
  description: '使用玲狐（Linghu）插件控制口袋玲珑（Linglong Host）硬件：查看传感器/状态，配置性能模式、TDP、风扇、LED、触控板、核显、虚拟显示器、热点、键盘模式、Fn 事件，运行校准/GPU 验证/功耗探测，以及用玲狐小姐本地助手。包含连接配置（本机 socket / 远程 tcp / 远程 ssh 隧道）与依赖缺失时的正确做法；在调用 linghu_* 工具前先加载。',
  invocation: { modelInvocable: true, userInvocable: true },
  provider: 'linghu',
  source: 'custom',
  resourceBase: { kind: 'directory', path: HERE },
  rank: 600,
  locator: SKILL_FILE,
};

const skillProvider = {
  name: 'linghu',
  list: () => Promise.resolve([SKILL_CANDIDATE]),
  async get() {
    return {
      name: SKILL_CANDIDATE.name,
      description: SKILL_CANDIDATE.description,
      invocation: SKILL_CANDIDATE.invocation,
      provider: SKILL_CANDIDATE.provider,
      source: SKILL_CANDIDATE.source,
      resourceBase: SKILL_CANDIDATE.resourceBase,
      content: SKILL_BODY(),
    };
  },
};

// ---------------------------------------------------------------------------
// 插件入口
// ---------------------------------------------------------------------------

export function apply(ctx) {
  // 内嵌技能：DSH 的 skills 服务注册 provider
  if (ctx.skills && typeof ctx.skills.registerProvider === 'function') {
    ctx.skills.registerProvider(() => skillProvider);
  }

  // ---- 连接管理 ----
  ctx.tools.register(defineTool({
    name: 'linghu_connect',
    host: 'independent',
    description:
      'Inspect or configure the connection to linghud (the Linghu daemon): local hardware check (Linglong DMI ARB33P), ' +
      'the effective target (unix socket / tcp host:port / ssh tunnel / usb4), reachability and a device sysinfo probe. ' +
      'THE CONNECTION IS INITIATED BY THE USER: only call this tool when the user asks to connect (or asks about the connection); ' +
      'never switch or create a connection on your own. action="set" writes ~/.config/linghu/connection.json; ' +
      'action="test" probes the target and, on success, unlocks the other linghu tools; ' +
      'other linghu tools refuse to run until such a test has succeeded. ' +
      'The normal remote transport is transport "tcp" (enable services.linghu.tcp on the host, e.g. host 169.254.20.3 port 1053 over USB4). ' +
      'transport "ssh" is a development/debug shortcut ONLY and must be used only when the user explicitly asks for ssh. ' +
      'transport "usb4" talks to the USB4 host-to-host peer (thunderbolt0, default 169.254.20.3 / .2 when this is the Linglong) over linghud TCP (default port 1053). ' +
      'action="clear" removes the config.',
    parameters: {
      action: { type: 'string', required: true, enum: ['status', 'set', 'clear', 'test'], description: 'status: probe and report (no lock); set: write connection config; test: confirm the connection and unlock other tools; clear: delete connection config.' },
      transport: { type: 'string', enum: ['socket', 'tcp', 'ssh', 'usb4'], description: 'transport for set.' },
      socket: { type: 'string', description: 'unix socket path (transport=socket).' },
      host: { type: 'string', description: 'remote host (transport=tcp|ssh|usb4; usb4 defaults to the USB4 peer).' },
      port: { type: 'number', description: 'TCP port (transport=tcp: linghud LINGHUD_TCP port; transport=ssh: ssh port).' },
      user: { type: 'string', description: 'ssh user (transport=ssh).' },
      identityFile: { type: 'string', description: 'ssh identity file (transport=ssh).' },
      remoteSocket: { type: 'string', description: 'remote linghud unix socket for ssh tunnel (default /run/linghud.sock).' },
      sshOptions: { type: 'array', items: { type: 'string' }, description: 'extra ssh options for the tunnel, e.g. ["-o","UserKnownHostsFile=/dev/null"].' },
    },
    output: jsonOutput,
    async execute(args) {
      const cfgPath = configFile();
      if (args.action === 'set') {
        connected = false;
        let cfg;
        if (args.transport === 'socket') {
          if (!args.socket) return { ok: false, error: 'transport=socket requires socket' };
          cfg = { transport: 'socket', socket: args.socket };
        } else if (args.transport === 'tcp') {
          if (!args.host || !args.port) return { ok: false, error: 'transport=tcp requires host and port' };
          cfg = { transport: 'tcp', host: args.host, port: Number(args.port) };
        } else if (args.transport === 'ssh') {
          if (!args.host) return { ok: false, error: 'transport=ssh requires host' };
          cfg = {
            transport: 'ssh', host: args.host, user: args.user,
            port: Number(args.port ?? 22), identityFile: args.identityFile,
            remoteSocket: args.remoteSocket || '/run/linghud.sock',
            sshOptions: Array.isArray(args.sshOptions) ? args.sshOptions.map(String) : undefined,
          };
        } else if (args.transport === 'usb4') {
          cfg = { transport: 'usb4', host: args.host, port: Number(args.port ?? USB4_PORT) };
        } else {
          return { ok: false, error: 'transport must be socket, tcp, ssh or usb4' };
        }
        mkdirSync(dirname(cfgPath), { recursive: true });
        writeFileSync(cfgPath, JSON.stringify(cfg, null, 2) + '\n', { mode: 0o600 });
        return { ok: true, path: cfgPath, target: describeTarget(cfg), note: 'written; call linghu_connect action="test" to confirm the connection before using other tools' };
      }
      if (args.action === 'clear') {
        connected = false;
        try { unlinkSync(cfgPath); return { ok: true, removed: cfgPath }; }
        catch { return { ok: true, removed: false, note: 'no connection config file' }; }
      }
      if (args.action === 'test') {
        const t = target();
        const st = await callDaemon('state.get', {}, 5000, { unconfirmed: true });
        if (st.ok === true) {
          connected = true;
          return { ok: true, reachable: true, confirmed: true, target: describeTarget(t), targetSource: t.source,
                   note: 'connection confirmed; other linghu tools are now available' };
        }
        connected = false;
        return { ok: false, reachable: false, confirmed: false, target: describeTarget(t), targetSource: t.source, error: st.error };
      }
      // status
      const t = target();
      const local = detectLocal();
      const state = await callDaemon('state.get', {}, 5000, { unconfirmed: true });
      const out = {
        ok: state.ok === true,
        local,
        connected,
        usb4: detectUsb4(),
        usb4Peer: usb4DefaultPeer(),
        target: describeTarget(t),
        targetSource: t.source,
        reachable: state.ok === true,
      };
      // 不要给成功路径留 error: undefined —— DSH 的 tool 输出要求 lossless JSON，
      // 含 undefined 的值会被判 invalid output（2026-12-31 实测）
      if (!state.ok) out.error = state.error;
      if (state.ok) {
        out.state = state.result;
        const si = await callDaemon('sysinfo.get', {}, 5000, { unconfirmed: true });
        if (si.ok) {
          out.sysinfo = si.result;
          out.remoteIsLinglong = /ARB33P/i.test(String(si.result?.product ?? '')) || /^SU$/i.test(String(si.result?.vendor ?? ''));
        }
      } else if (!local.isLinglong) {
        out.hint = 'This machine does not look like a Linglong Host and linghud is not reachable. Configure a remote target: linghu_connect action="set" transport="tcp"|"ssh" host=... [port=...]';
      } else {
        out.hint = 'Local Linglong hardware detected but linghud is not reachable. Install/start linghud (linghu_install) or configure a connection.';
      }
      return out;
    },
  }));

  // ---- 信息收集展示 ----
  ctx.tools.register(defineTool({
    name: 'linghu_info',
    host: 'independent',
    description:
      'Read Linghu device information (one-to-one with the linghu-qt pages): state (dashboard: sensors + mode + style + fan + tdp), ' +
      'sensors, sysinfo, deps, mode, profiles, tdp, gpu (iGPU tuning page), vdisplay + sunshine (virtual display page), ' +
      'hotspot (Wi-Fi hotspot page), btkeyboard + touchpad + events (keyboard mode page). Read-only.',
    parameters: {
      query: { type: 'string', required: true, enum: Object.keys(INFO_METHODS), description: 'Which information to read.' },
    },
    output: jsonOutput,
    async execute(args) {
      const method = INFO_METHODS[args.query];
      if (!method) return { ok: false, error: `unknown query: ${args.query}` };
      return callDaemon(method);
    },
  }));

  // ---- 功能配置 ----
  ctx.tools.register(defineTool({
    name: 'linghu_config',
    host: 'independent',
    description:
      'Configure the Linghu device (hardware methods; dependency-checked). Actions map to linghu-qt controls: ' +
      'mode.set {mode: smart|manual|system}, style.set {style: performance|battery|quiet}, ' +
      'profile.set {which, stapm_mw?, fast_mw?, slow_mw?, fan_percent?, temp_limit?}, ' +
      'tdp.set {stapm_mw, fast_mw, slow_mw}, fan.set {enable, percent?}, led.set {index:1|2, on}, ' +
      'touchpad.set {enabled}, vdisplay.set {enable}, hotspot.start {ifname, ssid, psk?}, hotspot.stop, ' +
      'btkeyboard.set {enable}, gpu.set {profile, pl?, gtt_pages?, auto_apply?}, gpu.apply {profile}, ' +
      'policy.apply, events.set {enabled}. Put method arguments into params.',
    parameters: {
      action: { type: 'string', required: true, enum: CONFIG_ACTIONS, description: 'Configuration method to invoke.' },
      params: { type: 'object', additionalProperties: true, description: 'Arguments for the method (e.g. {"mode":"smart"} or {"enable":true,"percent":50}).' },
    },
    output: jsonOutput,
    async execute(args) {
      const method = args.action;
      if (!CONFIG_ACTIONS.includes(method)) return { ok: false, error: `unknown action: ${method}` };
      return callWithDeps(method, args.params ?? {});
    },
  }));

  // ---- 运行测试 ----
  ctx.tools.register(defineTool({
    name: 'linghu_test',
    host: 'independent',
    description:
      'Run tests/diagnostics on the Linghu device: "doctor" (connectivity + deps + state sysinfo summary), ' +
      'calibrate.start {step_ms?, steps?, source: ac|dc, styles?} / calibrate.status / calibrate.apply / calibrate.discard / calibrate.cancel, ' +
      'gpu.verify {profile} / gpu.verify.status (GPU load verification via ffmpeg VAAPI), ' +
      'power.probe {source} / power.probe.status, events.simulate {scan} (test a Fn hotkey).',
    parameters: {
      action: { type: 'string', required: true, enum: TEST_ACTIONS, description: 'Test action to run.' },
      params: { type: 'object', additionalProperties: true, description: 'Arguments for the method.' },
    },
    output: jsonOutput,
    async execute(args) {
      const method = args.action;
      if (method === 'doctor') {
        const local = detectLocal();
        const t = target();
        const deps = await callDaemon('deps.get');
        const out = { local, target: describeTarget(t), reachable: deps.ok === true };
        if (!deps.ok) { out.error = deps.error; return out; }
        const depsArr = deps.result?.deps ?? [];
        out.missingDeps = depsArr.filter((d) => !d.satisfied).map((d) => ({ id: d.id, kind: d.kind, required: d.required, features: d.features, detail: d.detail }));
        const state = await callDaemon('state.get');
        if (state.ok) out.state = state.result;
        const si = await callDaemon('sysinfo.get');
        if (si.ok) out.sysinfo = si.result;
        out.verdict = out.missingDeps.length > 0
          ? `linghud reachable, ${out.missingDeps.length} dependency(ies) missing`
          : 'linghud reachable, all dependencies satisfied';
        return out;
      }
      if (!TEST_ACTIONS.includes(method)) return { ok: false, error: `unknown action: ${method}` };
      return callWithDeps(method, args.params ?? {});
    },
  }));

  // ---- 玲狐小姐 ----
  ctx.tools.register(defineTool({
    name: 'linghu_assistant',
    host: 'independent',
    description:
      'Use the local 「玲狐小姐」(Ms. Linghu) assistant served by llama-server (OpenAI-compatible, default http://127.0.0.1:8080, ' +
      'override with $LINGHU_ASSISTANT_URL): action "models" lists models, action "health" checks the server, ' +
      'action "chat" sends {message, system?, model?} and returns the reply text. ' +
      'Model manager (same as the linghu-qt "Model management" dialog): action "official_models" lists the official Novamax model table ' +
      '(official-models.json), action "download" {modelId} starts a resumable curl download into ~/.local/share/linghu/models, ' +
      'action "download_status" {modelId} reports partial/downloaded progress.',
    parameters: {
      action: { type: 'string', required: true, enum: ['models', 'health', 'chat', 'official_models', 'download', 'download_status'], description: 'assistant operation: models/health/chat (llama-server); official_models/download/download_status (model manager, same as the linghu-qt "Model management" dialog)' },
      message: { type: 'string', description: 'user message for chat' },
      system: { type: 'string', description: 'optional system prompt' },
      model: { type: 'string', description: 'optional model id (chat; defaults to the first model reported by /v1/models)' },
      modelId: { type: 'string', description: 'official model id (download / download_status), as listed by official_models' },
    },
    output: jsonOutput,
    async execute(args) {
      if (args.action === 'official_models') {
        const r = readOfficialModels();
        if (!r.ok) return r;
        const dir = modelsDir();
        const list = r.models.map((m) => {
          const f = (m.files ?? [])[0];
          const target = f ? join(dir, f.name) : '';
          const have = f ? fileSize(target) : -1;
          return { id: m.id, name: m.name, quant: m.quant, tier: m.tier, size: m.size, multi: !!m.multi, downloaded: !!f && have === f.size, files: (m.files ?? []).map((x) => x.name) };
        });
        return { ok: true, source: r.path, dir, count: list.length, models: list };
      }
      if (args.action === 'download_status' || args.action === 'download') {
        if (!args.modelId) return { ok: false, error: args.action + ' requires modelId' };
        const r = readOfficialModels();
        if (!r.ok) return r;
        const m = modelById(r.models, args.modelId);
        if (!m) return { ok: false, error: 'unknown model id: ' + args.modelId };
        if (m.multi || (m.files ?? []).length > 1) return { ok: false, error: 'multi-file models are not supported (same as linghu-qt)', model: m.id };
        const f = (m.files ?? [])[0];
        if (!f) return { ok: false, error: 'model has no file entry', model: m.id };
        const dir = modelsDir();
        const target = join(dir, f.name);
        const part = target + '.part';
        const have = fileSize(target);
        const partHave = fileSize(part);
        if (args.action === 'download_status') {
          const size = f.size ?? m.size ?? 0;
          const bytes = have === size ? size : (partHave > 0 ? partHave : 0);
          let state = have === size ? 'downloaded' : (partHave >= 0 ? 'partial' : 'absent');
          if (state === 'partial' && size > 0 && partHave >= size) {
            try { renameSync(part, target); state = 'downloaded'; } catch { /* rename failed: report partial */ }
          }
          return { ok: true, model: m.id, file: f.name, target, part, state, bytes, size, percent: size > 0 ? Math.min(100, Math.round(bytes * 100 / size)) : 0 };
        }
        // download: detached curl -C - into .part (same as linghu-qt), resume supported
        if (have === (f.size ?? m.size)) return { ok: true, model: m.id, state: 'downloaded', target };
        mkdirSync(dir, { recursive: true });
        const child = spawn('curl', ['-sS', '-L', '--fail', '-C', '-', '-o', part, f.url], { detached: true, stdio: 'ignore' });
        child.unref();
        return { ok: true, model: m.id, started: true, pid: child.pid, target, part, url: f.url, note: 'curl runs in the background; poll download_status. When the .part reaches the full size, download_status renames it to the final file.' };
      }
      if (args.action === 'health') {
        const r = await assistantJson('/health', {}, 3000);
        return { ok: r.ok, url: assistantBase() + '/health', ...r };
      }
      if (args.action === 'models') {
        const r = await assistantJson('/v1/models', {}, 5000);
        if (!r.ok) return r;
        const models = (r.body?.data ?? []).map((m) => m.id ?? m.name).filter(Boolean);
        return { ok: true, url: assistantBase() + '/v1/models', models };
      }
      if (!args.message) return { ok: false, error: 'chat requires message' };
      let model = args.model;
      if (!model) {
        const ml = await assistantJson('/v1/models', {}, 5000);
        if (!ml.ok) return ml;
        model = (ml.body?.data ?? [])[0]?.id ?? (ml.body?.data ?? [])[0]?.name;
      }
      const messages = [];
      if (args.system) messages.push({ role: 'system', content: args.system });
      messages.push({ role: 'user', content: args.message });
      const r = await assistantJson('/v1/chat/completions', {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify({ model, messages, stream: false }),
      });
      if (!r.ok) return r;
      const content = r.body?.choices?.[0]?.message?.content ?? '';
      return { ok: true, model, content, usage: r.body?.usage };
    },
  }));

  // ---- 安装说明 ----
  const NIXOS_SNIPPET = [
    'nixpkgs.lib.nixosSystem {',
    '  system = "x86_64-linux";',
    '  specialArgs = { hostUser = "<user>"; };  # 本机登录名（模块参数，不是 NixOS 选项）',
    '  modules = [',
    '    inputs.linghu.nixosModules.linghu',
    '    {',
    '      services.linghu = { enable = true; qtApp = true; assistant = false; sunshine = false; comfyui = false; };',
    '    }',
    '  ];',
    '}',
  ].join('\n');
  const GENERIC_STEPS = [
    '下载并在本机运行 linghu AppImage（含 Qt 前端与内置 linghud 后台服务）。',
    '在应用里点「安装服务」→ 输入管理员密码（pkexec）：把服务装到 /opt/linghu、建 linghu 组、启用 systemd 服务 linghud.service。',
    '也可以命令行：sudo <AppImage> --install-service（同样的效果）。',
    '安装后重新登录一次（让 linghu 组生效），再从应用里「重新检测」。',
    '检查：systemctl is-active linghud；/run/linghud.sock 存在且属组 linghu。',
  ].join('\n');
  ctx.tools.register(defineTool({
    name: 'linghu_install',
    host: 'independent',
    description:
      'Describe how to install the Linghu backend (linghud service) and frontend: target "nixos" (flake module snippet), ' +
      '"appimage" (AppImage bundled linghud + in-app install button / --install-service), or "generic" (steps). ' +
      'Returns instructions only; it does not modify the system.',
    parameters: {
      target: { type: 'string', required: true, enum: ['nixos', 'appimage', 'generic'], description: 'Target platform.' },
    },
    output: jsonOutput,
    async execute(args) {
      if (args.target === 'nixos') {
        return { target: 'nixos', snippet: NIXOS_SNIPPET, notes: [
          'linghud 需要 root（/dev/port）与 ryzen_smu 模块（ryzenadj 在 PATH 里）。',
          'Plasma 小组件与 linghu-qt 由 services.linghu.{qtApp,btKeyboard,assistant,sunshine,comfyui} 控制。',
          'DSH 插件通过 NixKits 插件索引安装，或把 dsh-plugin/ 作为本地插件加载。',
        ] };
      }
      if (args.target === 'appimage') {
        return { target: 'appimage', steps: GENERIC_STEPS.split('\n'), notes: [
          'AppImage 自带 linghud、ryzenadj 与 liblinghu；不依赖 /nix/store。',
          '外部依赖：NetworkManager 的 nmcli（热点）、kmod 的 modprobe（虚拟显示器）、ffmpeg（GPU 负载验证，可选）。',
          'NixOS 上请用 flake 模块，而不是 AppImage 的安装脚本（脚本会检测 /etc/NIXOS 并拒绝）。',
        ] };
      }
      return { target: 'generic', steps: GENERIC_STEPS.split('\n') };
    },
  }));

  // ---- 通用原始调用（向下兼容） ----
  ctx.tools.register(defineTool({
    name: 'linghu',
    host: 'independent',
    description:
      'Call a linghud JSON-line method directly (low-level; prefer linghu_info / linghu_config / linghu_test). ' +
      'Checks required dependencies first and returns an explicit "missing dependencies" error when unsatisfied. ' +
      'Connection: linghu_connect (local unix socket / tcp / ssh tunnel).',
    parameters: {
      method: { type: 'string', required: true, enum: ALL_METHODS, description: 'linghud method' },
      params: { type: 'object', additionalProperties: true, description: 'Additional request fields merged into the JSON line.' },
    },
    output: jsonOutput,
    async execute(args) {
      return callWithDeps(args.method, args.params ?? {});
    },
  }));
}
