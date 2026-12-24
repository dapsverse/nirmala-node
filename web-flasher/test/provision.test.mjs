// node --test web-flasher/test/provision.test.mjs     (needs a C++ compiler, no hardware)
// The page's "send the settings" against the kiosk's own protocol code (esp32-kiosk/src/provision.h), built for this computer.
import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync, spawn } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { KioskSetup, collect, parseCredentials, machineIdFor, toHex } from '../../ota-dashboard/public/flasher/provision.js';
import { FlashError, frame } from '../../ota-dashboard/public/flasher/avr-flash.js';
import { FakePort } from './fake-port.mjs';

const root = fileURLToPath(new URL('../..', import.meta.url));
const FW = /FW_VERSION "([^"]+)"/.exec(readFileSync(join(root, 'esp32-kiosk/src/version.h'), 'utf8'))[1];   // what the stand-in kiosk reports

// Made-up credentials with the shape of the dashboard's (a set code, an outlet UUID, two 64-hex device secrets). Nothing here is from a real outlet.
const FAKE = {
  setcode: 'SET-AB12',
  outlet: '123e4567-e89b-12d3-a456-426614174000',
  secw: '0123456789abcdef'.repeat(4),
  secd: 'fedcba9876543210'.repeat(4),
};
const dir = mkdtempSync(join(tmpdir(), 'provision-'));
const binary = join(dir, 'kiosk');
execFileSync('c++', ['-std=c++11', '-Wall', '-Werror', '-Wno-unused-variable', '-I', join(root, 'shared/relay_proto'), join(root, 'esp32-kiosk/test/provision_host.cpp'), '-o', binary]);
test.after(() => rmSync(dir, { recursive: true, force: true }));

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const bytes = (text) => new TextEncoder().encode(text);

// A kiosk made of that program, on a FakePort: it ignores input while "booting" after a restart and also prints its normal log
// lines and relay frames, which the page must skip.
class Kiosk {
  constructor({ pin, bootMs = 0, silent = false, dropReplies = [], stuck = false } = {}) {
    Object.assign(this, { bootMs, silent, dropReplies: [...dropReplies], stuck, saved: {}, restarts: 0, readyAt: 0, line: '', received: [] });
    this.process = spawn(binary);
    this.process.stdin.on('error', () => {});
    let out = '';
    this.process.stdout.on('data', (data) => {
      out += data;
      const lines = out.split('\n');
      out = lines.pop();
      for (const line of lines) this.output(line);
    });
    if (pin) this.process.stdin.write(`PIN ${pin}\n`);
    this.port = new FakePort(this);
  }

  output(line) {
    if (line.startsWith('SET ')) {
      const [key, ...value] = line.slice(4).split('=');
      (this.writes ??= []).push(key);
      this.saved[key] = value.join('=');
    } else if (line.startsWith('TX ') && !this.silent) {
      const reply = line.slice(3);
      (this.said ??= []).push(reply);
      const op = /"op":"(\w+)"/.exec(reply)[1];
      const drop = this.dropReplies.indexOf(op);
      if (drop >= 0) { this.dropReplies.splice(drop, 1); return; }
      this.port.deliver(bytes(`RL: link down\n${frame('{"v":1,"id":1,"t":"cmd","op":"hello"}')}${reply}\n`));
    }
  }

  reset() {}                                        // the relay adapter's DTR reset; the ESP32's is on RTS, below

  signals({ dataTerminalReady, requestToSend }) {
    if (requestToSend && !dataTerminalReady) { this.restarts++; this.readyAt = performance.now() + this.bootMs; this.stuck = false; }
  }

  receive(data, baud) {
    if (baud !== 57600 || this.stuck || performance.now() < this.readyAt) return;
    this.line += new TextDecoder().decode(data);
    const lines = this.line.split('\n');
    this.line = lines.pop();
    for (const line of lines) {
      this.received.push(line);
      this.process.stdin.write(`T${Math.round(performance.now())} ${line}\n`);
    }
  }

  stop() { this.process.kill(); }
}

const quick = () => new KioskSetup({ replyMs: 150, tries: 4, bootTries: 8, pause: 20, wifiTries: 3 });
async function run(t, options, values, extra = {}) {
  const kiosk = new Kiosk(options);
  t.after(() => kiosk.stop());
  const { settings, errors } = collect(values);
  assert.deepEqual(errors, {});
  const steps = [];
  const result = quick().send(kiosk.port, extra.settings ?? settings, { pin: extra.pin, onStep: (s) => steps.push(s) });
  return { kiosk, result, settings, steps };
}

test('collect: empty fields are left out, and the Wi-Fi password travels with its name', () => {
  assert.deepEqual(collect({}), { settings: [], errors: {} });
  assert.deepEqual(collect({ ssid: 'Cafe', pass: '', otaurl: '   ' }), { settings: [['ssid', 'Cafe'], ['pass', '']], errors: {} });
  assert.deepEqual(collect({ pass: 'secret123' }).errors, { ssid: 'Enter the Wi-Fi name that goes with the password.' });
  assert.deepEqual(collect({ ssid: ' my net ', pass: ' 12345678 ', mid: ' 07 ' }).settings, [['ssid', ' my net '], ['pass', ' 12345678 '], ['mid', '07']]);
});

test('collect: the same limits as the kiosk, counted in bytes', () => {
  assert.ok(collect({ mid: '12345678' }).errors.mid);
  assert.ok(collect({ ssid: 'é'.repeat(17) }).errors.ssid);              // 17 letters, 34 bytes
  assert.deepEqual(collect({ ssid: 'é'.repeat(16) }).errors, {});
  assert.ok(collect({ ssid: 'net', pass: 'short' }).errors.pass);
  assert.ok(collect({ otaurl: 'http://example.com/manifest.json' }).errors.otaurl);
  assert.ok(collect({ pin: '12345' }).errors.pin);
  assert.ok(collect({ pin: '12345a' }).errors.pin);
  assert.deepEqual(collect({ demo: '1' }), { settings: [], errors: {} }, 'there is no demo setting any more');
  assert.ok(collect({ ssid: 'a\nb' }).errors.ssid);
  assert.deepEqual(collect({ owner: 'a\nb', apikey: 'x', bright: '5' }), { settings: [], errors: {} }, 'settings the page does not ask for are ignored');
});

test('collect: the dashboard credentials are tidied, checked, and name the kiosk after its set', () => {
  const ok = collect(FAKE);
  assert.deepEqual(ok.errors, {});
  assert.deepEqual(ok.settings, [['mid', 'AB12'], ['setcode', 'SET-AB12'], ['outlet', FAKE.outlet], ['secw', FAKE.secw], ['secd', FAKE.secd]]);

  // copying brings spaces and line breaks along, and the case may differ: the kiosk gets the dashboard's own form
  const messy = collect({
    setcode: '  set-ab12\n', outlet: ` ${FAKE.outlet.toUpperCase()} `, secw: `${FAKE.secw.slice(0, 32)} ${FAKE.secw.slice(32).toUpperCase()}`, secd: `${FAKE.secd}\r\n`,
  });
  assert.deepEqual(messy.errors, {});
  assert.deepEqual(messy.settings, ok.settings);

  assert.equal(machineIdFor('SET-7KQ2'), '7KQ2');
  assert.equal(machineIdFor('SET-ABCDEFGHIJK'), 'ABCDEFG', 'at most the 7 characters of a machine ID');
  assert.deepEqual(collect({ setcode: 'SET-7KQ2' }).settings, [['mid', '7KQ2'], ['setcode', 'SET-7KQ2']]);
  assert.deepEqual(collect({ setcode: 'SET-7KQ2', mid: '07' }).settings, [['mid', '07'], ['setcode', 'SET-7KQ2']], 'a machine ID that is given wins');
  assert.deepEqual(collect({ outlet: FAKE.outlet }).settings, [['outlet', FAKE.outlet]], 'no set code, no new name');

  // each one is checked on its own; an empty one keeps what the kiosk has
  for (const [key, bad] of [['setcode', '7KQ2'], ['setcode', 'SET-'], ['setcode', 'SET 7KQ2'], ['setcode', 'SET-AB12-9999'], ['outlet', FAKE.outlet.slice(1)],
    ['outlet', FAKE.outlet.replaceAll('-', '')], ['outlet', FAKE.outlet.replace('e', 'g')], ['secw', FAKE.secw.slice(1)], ['secw', `${FAKE.secw}0`],
    ['secd', FAKE.secd.replace('f', 'z')], ['secd', FAKE.secd.slice(0, 63)]]) {
    const { errors, settings } = collect({ [key]: bad });
    assert.ok(errors[key], `${key}=${bad}`);
    assert.equal(settings.some(([name]) => name === key), false);
  }
  assert.deepEqual(collect({ outlet: FAKE.outlet, secd: FAKE.secd }).settings, [['outlet', FAKE.outlet], ['secd', FAKE.secd]]);

  // the two machines never share a secret: the same one twice is a slip of the clipboard
  assert.ok(collect({ secw: FAKE.secw, secd: FAKE.secw }).errors.secd);
  assert.deepEqual(collect({ secw: FAKE.secw, secd: FAKE.secw.toUpperCase() }).errors, { secd: collect({ secw: FAKE.secw, secd: FAKE.secw }).errors.secd });
});

test('parseCredentials: the dashboard\'s box, copied whole, sorts itself out', () => {
  // the text of the dashboard's "set created" box as a copy puts it: labels, buttons and all
  const box = `Set "Kios Uji" dibuat. Isi kode ini di kiosk:
${FAKE.setcode}
Copy kode
Outlet ID (X-Outlet-Id) ${FAKE.outlet}
Copy Outlet ID
Di kiosk, isi 3 hal: Outlet ID, Set Code, dan device secret (sesuai role: Cuci/Kering).
Device secret (tampil sekali, simpan sekarang):
Cuci ${FAKE.secw} Copy secret
Kering ${FAKE.secd} Copy secret`;
  assert.deepEqual(parseCredentials(box), FAKE);
  assert.deepEqual(parseCredentials(box.toLowerCase().replace(/set-ab12/, 'set-ab12')), FAKE, 'whatever the case');

  // the machines by their words, whichever comes first; English words too
  assert.deepEqual(parseCredentials(`Kering ${FAKE.secd}\nCuci ${FAKE.secw}`), { secw: FAKE.secw, secd: FAKE.secd });
  assert.deepEqual(parseCredentials(`dryer: ${FAKE.secd}, washer: ${FAKE.secw}`), { secw: FAKE.secw, secd: FAKE.secd });
  // no words: the order of the dashboard, washer first
  assert.deepEqual(parseCredentials(`${FAKE.secw}\n${FAKE.secd}`), { secw: FAKE.secw, secd: FAKE.secd });
  // the same word before both: it tells nothing, so the order decides
  assert.deepEqual(parseCredentials(`Cuci ${FAKE.secw} Cuci ${FAKE.secd}`), { secw: FAKE.secw, secd: FAKE.secd });

  // one secret is placed only if its machine is named
  assert.deepEqual(parseCredentials(`Kering ${FAKE.secd}`), { secd: FAKE.secd });
  assert.deepEqual(parseCredentials(FAKE.secd), {});
  assert.deepEqual(parseCredentials(`${FAKE.setcode} ${FAKE.outlet} ${FAKE.secd}`), { setcode: FAKE.setcode, outlet: FAKE.outlet });

  // things that only look a bit like them
  assert.deepEqual(parseCredentials(`${FAKE.secw}00`), {}, 'a run of 66 hex digits is not a secret');
  assert.deepEqual(parseCredentials(`a${FAKE.outlet}`), {}, 'glued to one more hex digit it is not an outlet');
  assert.deepEqual(parseCredentials('SET-AB12-9999'), {}, 'nor is a longer code');
  assert.deepEqual(parseCredentials(''), {});
  assert.deepEqual(parseCredentials(undefined), {});
  assert.deepEqual(parseCredentials('Set Code: nothing here'), {});
});

test('a new kiosk takes every setting, restarting first if it is not running', async (t) => {
  const values = {
    ssid: 'Warung "WiFi" \\ 2', pass: 'p@ss=word {"t":"cfg"}*1A2B', ...FAKE, otaurl: `https://ota.example.com/${'p'.repeat(135)}`,
    pin: '482915',
  };
  const { kiosk, result, settings, steps } = await run(t, { stuck: true, bootMs: 200 }, values);
  assert.equal(values.otaurl.length, 159);                        // the longest value: the longest frame
  assert.deepEqual(await result, { fw: FW, wifi: 'ok', cred: 15, ownPin: true });
  assert.deepEqual(kiosk.saved, Object.fromEntries(settings));
  assert.deepEqual(Object.keys(kiosk.saved).sort(), ['mid', 'otaurl', 'outlet', 'pass', 'pin', 'secd', 'secw', 'setcode', 'ssid']);
  assert.equal(kiosk.saved.mid, 'AB12');
  assert.equal(kiosk.restarts, 1);
  assert.ok(steps.length >= 3);
  assert.equal(kiosk.port.readable, null, 'the port is closed again');
});

test('a running kiosk is not restarted, and says it has no credentials and the factory PIN', async (t) => {
  const { kiosk, result } = await run(t, {}, { mid: '09' });
  assert.deepEqual(await result, { fw: FW, wifi: 'off', cred: 0, ownPin: false });
  assert.equal(kiosk.restarts, 0);
});

test('the kiosk says which credentials it holds, and never gives one back', async (t) => {
  const { kiosk, result } = await run(t, {}, { outlet: FAKE.outlet, secw: FAKE.secw });
  assert.equal((await result).cred, 1 | 4);                       // outlet and washer secret; no set code, no dryer secret
  assert.deepEqual(kiosk.saved, { outlet: FAKE.outlet, secw: FAKE.secw });
  assert.ok(kiosk.said.length >= 5, 'the kiosk answered every step');
  for (const line of kiosk.said) assert.ok(!line.includes(FAKE.secw) && !line.includes(FAKE.secd), line);
  const all = await run(t, {}, FAKE);
  assert.equal((await all.result).cred, 15);
});

test('Wi-Fi that does not connect is reported, with the settings saved', async (t) => {
  const { kiosk, result } = await run(t, {}, { ssid: 'no-such-network' });
  assert.equal((await result).wifi, 'wait');
  assert.equal(kiosk.saved.ssid, 'no-such-network');
});

test('a kiosk with its own PIN changes nothing without it', async (t) => {
  for (const [pin, message] of [[undefined, /has its own admin PIN/], ['000000', /PIN is wrong/]]) {
    const { kiosk, result } = await run(t, { pin: '482915' }, { mid: '09' }, { pin });
    await assert.rejects(result, (error) => error instanceof FlashError && message.test(error.message) && error.needsPin === true);
    assert.deepEqual(kiosk.saved, {});
    assert.equal(kiosk.port.readable, null);
  }
  const { kiosk, result } = await run(t, { pin: '482915' }, { mid: '09' }, { pin: '482915' });
  assert.equal((await result).ownPin, true);
  assert.deepEqual(kiosk.saved, { mid: '09' });
});

test('five wrong PINs lock it, even for the right one', async (t) => {
  const kiosk = new Kiosk({ pin: '482915' });
  t.after(() => kiosk.stop());
  for (let i = 0; i < 5; i++) await assert.rejects(quick().send(kiosk.port, [['mid', '09']], { pin: '000000' }), /PIN is wrong/);
  await assert.rejects(quick().send(kiosk.port, [['mid', '09']], { pin: '482915' }), /Too many wrong PINs/);
  assert.deepEqual(kiosk.saved, {});
});

test('all or nothing: one refused value and nothing is saved', async (t) => {
  const refused = [['otaurl', 'http://plain.example.com/'], ['mid', ''], ['pin', '12'], ['bright', '101'], ['lang', '2'], ['nope', 'x'], ['demo', '0'], ['ssid', 'x'.repeat(33)], ['owner', 'a\u0001b'],
    ['setcode', 'ab'], ['setcode', 'SET 7KQ2'], ['setcode', 'SET-'.padEnd(16, 'A')], ['outlet', FAKE.outlet.replaceAll('-', '')], ['outlet', FAKE.outlet.replace('4', 'x')],
    ['outlet', `${FAKE.outlet}0`], ['secw', FAKE.secw.slice(1)], ['secd', `${FAKE.secd}0`], ['secd', FAKE.secd.replace('a', 'g')], ['secw', '']];
  for (const bad of refused) {
    const { kiosk, result } = await run(t, {}, { mid: '09' }, { settings: [['mid', '09'], bad] });
    await assert.rejects(result, /Nothing was changed/, bad.join('='));
    assert.deepEqual(kiosk.saved, {}, bad[0]);
  }
});

test('lost answers are asked again, and a repeated commit saves once', async (t) => {
  const { kiosk, result } = await run(t, { dropReplies: ['begin', 'set', 'commit'] }, { mid: '09', otaurl: 'https://ota.example.com/m.json' });
  await result;
  assert.deepEqual(kiosk.writes, ['mid', 'otaurl']);
});

test('a save that fails on the kiosk is reported', async (t) => {
  const kiosk = new Kiosk();
  t.after(() => kiosk.stop());
  kiosk.process.stdin.write('SAVE FAIL\n');
  await assert.rejects(quick().send(kiosk.port, [['mid', '09']]), /could not save/);
  assert.deepEqual(kiosk.saved, {});
});

test('firmware without this feature: a clear message after one restart', async (t) => {
  const { kiosk, result } = await run(t, { silent: true }, { mid: '09' });
  await assert.rejects(result, /does not answer/);
  assert.equal(kiosk.restarts, 1);
  assert.equal(kiosk.port.readable, null);
});

test('a damaged frame is ignored, and nothing is applied without begin', async (t) => {
  const kiosk = new Kiosk();
  t.after(() => kiosk.stop());
  const send = (line) => kiosk.process.stdin.write(`T${Math.round(performance.now())} ${line}\n`);
  send('{"v":1,"t":"cfg","id":1,"op":"begin"}*0000');                      // wrong CRC
  send(frame(`{"v":1,"t":"cfg","id":2,"op":"set","k":"mid","x":"${toHex('09')}"}`).trim());
  send(frame('{"v":1,"t":"cfg","id":3,"op":"commit","n":0}').trim());
  await sleep(200);
  assert.deepEqual(kiosk.saved, {});
});
