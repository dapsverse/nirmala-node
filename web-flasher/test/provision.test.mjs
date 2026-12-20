// node --test web-flasher/test/provision.test.mjs     (needs a C++ compiler, no hardware)
// The page's "send the settings" against the kiosk's own protocol code (esp32-kiosk/src/provision.h), built for this computer.
import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync, spawn } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { KioskSetup, collect, toHex } from '../../ota-dashboard/public/flasher/provision.js';
import { FlashError, frame } from '../../ota-dashboard/public/flasher/avr-flash.js';
import { FakePort } from './fake-port.mjs';

const root = fileURLToPath(new URL('../..', import.meta.url));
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
  assert.deepEqual(collect({ ssid: 'Cafe', pass: '', owner: '   ' }), { settings: [['ssid', 'Cafe'], ['pass', '']], errors: {} });
  assert.deepEqual(collect({ pass: 'secret123' }).errors, { ssid: 'Enter the Wi-Fi name that goes with the password.' });
  assert.deepEqual(collect({ ssid: ' my net ', pass: ' 12345678 ', mid: ' 07 ' }).settings, [['ssid', ' my net '], ['pass', ' 12345678 '], ['mid', '07']]);
});

test('collect: the same limits as the kiosk, counted in bytes', () => {
  assert.ok(collect({ mid: '12345678' }).errors.mid);
  assert.ok(collect({ owner: 'é'.repeat(16) }).errors.owner);           // 16 letters, 32 bytes
  assert.deepEqual(collect({ owner: 'é'.repeat(15) }).errors, {});
  assert.ok(collect({ ssid: 'net', pass: 'short' }).errors.pass);
  assert.ok(collect({ apiurl: 'api.example.com' }).errors.apiurl);
  assert.ok(collect({ otaurl: 'http://example.com/manifest.json' }).errors.otaurl);
  assert.ok(collect({ pin: '12345' }).errors.pin);
  assert.ok(collect({ pin: '12345a' }).errors.pin);
  assert.ok(collect({ bright: '10' }).errors.bright);
  assert.ok(collect({ owner: 'a\nb' }).errors.owner);
});

test('a new kiosk takes every setting, restarting first if it is not running', async (t) => {
  const values = {
    ssid: 'Warung "WiFi" \\ 2', pass: 'p@ss=word {"t":"cfg"}*1A2B', mid: '07', owner: 'Laundry Bérsih ✨', ownerid: 'OWN-0042',
    apiurl: 'https://api.example.com/v1?x=1&y=2', apikey: 'k'.repeat(63), otaurl: `https://ota.example.com/${'p'.repeat(135)}`,
    pin: '482915', lang: '1', theme: '0', bright: '80', demo: '0',
  };
  const { kiosk, result, settings, steps } = await run(t, { stuck: true, bootMs: 200 }, values);
  assert.equal(values.otaurl.length, 159);                        // the longest value: the longest frame
  assert.deepEqual(await result, { fw: '1.3.0', wifi: 'ok' });
  assert.deepEqual(kiosk.saved, Object.fromEntries(settings));
  assert.equal(kiosk.restarts, 1);
  assert.ok(steps.length >= 3);
  assert.equal(kiosk.port.readable, null, 'the port is closed again');
});

test('a running kiosk is not restarted', async (t) => {
  const { kiosk, result } = await run(t, {}, { mid: '09' });
  assert.deepEqual(await result, { fw: '1.3.0', wifi: 'off' });
  assert.equal(kiosk.restarts, 0);
});

test('Wi-Fi that does not connect is reported, with the settings saved', async (t) => {
  const { kiosk, result } = await run(t, {}, { ssid: 'no-such-network' });
  assert.equal((await result).wifi, 'wait');
  assert.equal(kiosk.saved.ssid, 'no-such-network');
});

test('a kiosk with its own PIN changes nothing without it', async (t) => {
  for (const [pin, message] of [[undefined, /has its own admin PIN/], ['000000', /PIN is wrong/]]) {
    const { kiosk, result } = await run(t, { pin: '482915' }, { mid: '09' }, { pin });
    await assert.rejects(result, (error) => error instanceof FlashError && message.test(error.message));
    assert.deepEqual(kiosk.saved, {});
    assert.equal(kiosk.port.readable, null);
  }
  const { kiosk, result } = await run(t, { pin: '482915' }, { mid: '09' }, { pin: '482915' });
  await result;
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
  for (const bad of [['otaurl', 'http://plain.example.com/'], ['mid', ''], ['pin', '12'], ['bright', '101'], ['lang', '2'], ['nope', 'x'], ['ssid', 'x'.repeat(33)], ['owner', 'a\u0001b']]) {
    const { kiosk, result } = await run(t, {}, { mid: '09' }, { settings: [['mid', '09'], bad] });
    await assert.rejects(result, /Nothing was changed/, bad.join('='));
    assert.deepEqual(kiosk.saved, {}, bad[0]);
  }
});

test('lost answers are asked again, and a repeated commit saves once', async (t) => {
  const { kiosk, result } = await run(t, { dropReplies: ['begin', 'set', 'commit'] }, { mid: '09', owner: 'A' });
  await result;
  assert.deepEqual(kiosk.writes, ['mid', 'owner']);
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
