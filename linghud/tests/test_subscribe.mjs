// sensors.subscribe 推送测试（dry-run）。用法: node tests/test_subscribe.mjs [build-dir]
import { createConnection } from 'node:net';
import { spawn } from 'node:child_process';
import { mkdtempSync, rmSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

const binDir = process.argv[2] ?? './build';
const dir = mkdtempSync(join(tmpdir(), 'lld-sub-'));
const sock = join(dir, 's.sock');
const state = join(dir, 'state');

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let failed = false;
const fail = (msg) => { console.error('FAIL:', msg); failed = true; };

const daemon = spawn(join(binDir, 'linghud'), [], {
  env: { ...process.env, LINGHUD_SOCKET: sock, LINGHUD_STATE: state, LINGHUD_DRYRUN: '1' },
  stdio: 'ignore',
});
try {
  for (let i = 0; i < 50 && !existsSync(sock); i++) await sleep(100);
  if (!existsSync(sock)) throw new Error('socket not created');

  const lines = [];
  const conn = createConnection(sock);
  let buf = '';
  conn.on('data', (c) => {
    buf += c.toString('utf8');
    let i;
    while ((i = buf.indexOf('\n')) >= 0) { lines.push(JSON.parse(buf.slice(0, i))); buf = buf.slice(i + 1); }
  });
  await new Promise((res, rej) => { conn.on('connect', res); conn.on('error', rej); });
  const send = (o) => conn.write(JSON.stringify(o) + '\n');

  send({ id: 1, method: 'sensors.subscribe', interval_ms: 200 });
  await sleep(100);
  const sub = lines.find((l) => l.id === 1);
  if (!sub || !sub.ok || !sub.result?.subscribed) fail('subscribe reply');

  await sleep(700);
  const events = lines.filter((l) => l.event === 'sensors');
  if (events.length < 2) fail(`expected >=2 sensor events, got ${events.length}`);
  else if (typeof events[0].data?.cpu_temp_c !== 'number') fail('event data missing cpu_temp_c');

  send({ id: 2, method: 'sensors.unsubscribe' });
  await sleep(100);
  const un = lines.find((l) => l.id === 2);
  if (!un || !un.ok) fail('unsubscribe reply');

  send({ id: 3, method: 'shutdown' });
  await sleep(200);
  conn.destroy();
  console.log(failed ? 'SUBSCRIBE: FAIL' : `SUBSCRIBE: OK (${events.length} events)`);
} catch (e) {
  console.error('error:', e.message);
  failed = true;
} finally {
  try { daemon.kill('SIGTERM'); } catch {}
  await sleep(100);
  rmSync(dir, { recursive: true, force: true });
  process.exit(failed ? 1 : 0);
}
