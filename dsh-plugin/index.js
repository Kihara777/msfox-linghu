/** Linglong Host control tool, backed by the shared linghud service. */
import { connect } from 'node:net';
import { readFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { join } from 'node:path';
import { defineTool } from '@deepseek-ai/dsh-tools';

export const name = 'linghu';
export const inject = ['tools'];

const METHODS = [
  'deps.get', 'state.get', 'sensors.get', 'mode.get', 'mode.set', 'style.set',
  'profiles.get', 'profile.set', 'policy.apply', 'fan.set', 'led.set',
  'touchpad.set', 'tdp.get', 'tdp.set',
];

/** 每个方法需要哪些 feature（对应 dep.features 里的标签）。 */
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
};

function parseTarget(spec) {
  if (spec.startsWith('/') || spec.endsWith('.sock')) return { path: spec, label: spec };
  const i = spec.lastIndexOf(':');
  return { host: spec.slice(0, i) || '127.0.0.1', port: Number(spec.slice(i + 1)), label: spec };
}

/** 目标：LINGHUD_ADDR / LINGHUD_TCP → ~/.config/linghud/addr → LINGHUD_SOCKET → 默认 unix socket。
 *  addr 文件写 "host:port" 即切到 TCP（远程测试用），写 /path 即 unix socket。 */
function target() {
  const env = process.env.LINGHUD_ADDR || process.env.LINGHUD_TCP;
  if (env) return parseTarget(env);
  try {
    const cfg = readFileSync(join(homedir(), '.config/linghud/addr'), 'utf8').trim();
    if (cfg) return parseTarget(cfg);
  } catch {}
  return parseTarget(process.env.LINGHUD_SOCKET || '/run/linghud.sock');
}

function callDaemon(method, params = {}, timeoutMs = 5000) {
  return new Promise((resolve) => {
    const t = target();
    const sock = t.path ? connect(t.path) : connect(t.port, t.host);
    let buf = '';
    let done = false;
    const finish = (value) => {
      if (done) return;
      done = true;
      sock.destroy();
      resolve(value);
    };
    sock.setTimeout(timeoutMs, () =>
      finish({ ok: false, error: `linghud timeout after ${timeoutMs}ms` }));
    sock.on('error', (err) =>
      finish({ ok: false, error: `cannot reach linghud (${t.label}): ${err.code ?? err.message}` }));
    sock.on('connect', () => {
      sock.write(JSON.stringify({ id: 1, method, ...params }) + '\n');
    });
    sock.on('data', (chunk) => {
      buf += chunk.toString('utf8');
      const nl = buf.indexOf('\n');
      if (nl >= 0) {
        const line = buf.slice(0, nl);
        try {
          finish(JSON.parse(line));
        } catch {
          finish({ ok: false, error: `linghud sent non-JSON: ${line.slice(0, 200)}` });
        }
      }
    });
    sock.on('close', () => {
      if (!done) finish({ ok: false, error: 'linghud closed the connection before replying' });
    });
  });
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

const NIXOS_SNIPPET = [
  '{ inputs, ... }: {',
  '  imports = [ inputs.linglong.nixosModules.linghud ];',
  '  kix.linghud = { enable = true; plasmoid = true; qtApp = true; };',
  '  boot.extraModulePackages = [ config.boot.kernelPackages.ryzen-smu ];',
  '  boot.kernelModules = [ "ryzen_smu" ];',
  '}',
].join('\n');

const GENERIC_STEPS = [
  'nix build <project-root>#linghu-suite 得到包含 libexec/linghud、bin/llctl、bin/linghu-qt、lib/liblinghu.so 的目录（依赖 /nix/store）。',
  '创建 linglong 组并把登录用户加入：groupadd linglong && usermod -aG linglong <user>。',
  '写 systemd 单元：[Service] ExecStart=<suite>/libexec/linghud / Environment=LINGHUD_GROUP=linglong / Restart=on-failure；[Install] WantedBy=multi-user.target。',
  'systemctl daemon-reload && systemctl enable --now linghud，再用 llctl deps.get 检查依赖（缺 ryzen_smu / ryzenadj / /dev/port / root 会明确报告）。',
  '真正的通用自包含包（AppImage 捆绑 Qt 依赖）尚未实现——当前目录包依赖 Nix store。',
];

export function apply(ctx) {
  ctx.tools.register(defineTool({
    name: 'linghu',
    host: 'independent',
    description:
      'Control a Linglong Host (口袋玲珑) through the shared linghud service: read sensors/state/deps, ' +
      'set fan/TDP/LED/touchpad, and switch power mode/style (smart|manual|system + performance|battery|quiet). ' +
      'Before acting it checks the dependencies needed by the method and reports missing ones explicitly. ' +
      'Requires linghud running (socket /run/linghud.sock or $LINGHUD_SOCKET).',
    parameters: {
      method: {
        type: 'string',
        required: true,
        enum: METHODS,
        description: 'linghud JSON-line method to invoke.',
      },
      params: {
        type: 'object',
        additionalProperties: true,
        description: 'Additional request fields merged into the JSON line (e.g. {"mode":"smart"} or {"enable":true,"percent":50}).',
      },
    },
    output: {
      schema: { type: 'json' },
      render: (_args, value) => [{ type: 'text', text: JSON.stringify(value) }],
    },
    async execute(args) {
      const params = args.params ?? {};
      const features = METHOD_FEATURES[args.method];
      if (features) {
        const deps = await callDaemon('deps.get');
        if (!deps.ok) return deps;
        const missing = featureMissing(deps, features);
        if (missing.length > 0) {
          return { ok: false, error: 'missing dependencies', method: args.method, features, missing };
        }
      }
      return callDaemon(args.method, params);
    },
  }));

  ctx.tools.register(defineTool({
    name: 'linghu_install',
    host: 'independent',
    description:
      'Describe how to install the Linghu components (linghud service, Plasma widget, Qt app and this DSH plugin) ' +
      'for NixOS (declarative flake snippet) or for another Linux distribution (linghu-suite folder + systemd unit). ' +
      'Returns installation steps only; it does not modify the system.',
    parameters: {
      target: {
        type: 'string',
        required: true,
        enum: ['nixos', 'generic'],
        description: 'Target platform: nixos for the flake module snippet, generic for the directory + systemd unit steps.',
      },
    },
    output: {
      schema: { type: 'json' },
      render: (_args, value) => [{ type: 'text', text: JSON.stringify(value) }],
    },
    async execute(args) {
      if (args.target === 'nixos') {
        return { target: 'nixos', snippet: NIXOS_SNIPPET, notes: [
          'linghud 需要 root（/dev/port）与 ryzen_smu 模块（ryzenadj 在 PATH 里）。',
          'Plasma 小组件与 linglong-qt 由 kix.linghud.{plasmoid,qtApp} 控制。',
          'DSH 插件本身通过 Plugins → Add plugin 选 dsh-plugin/ 目录安装。',
        ] };
      }
      return { target: 'generic', steps: GENERIC_STEPS };
    },
  }));
}
