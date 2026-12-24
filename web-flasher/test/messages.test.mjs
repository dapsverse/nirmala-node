// node --test web-flasher/test/messages.test.mjs     (no hardware, no compiler)
// The Indonesian version of the flasher's messages (ota-dashboard/public/flasher/messages.js). The modules that raise them
// (avr-flash.js, relay-tester.js, provision.js) are written in English and their own tests check those words, so the page
// translates them on the way to the screen. These tests feed it the messages those modules really produce.
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { translateMessage } from '../../ota-dashboard/public/flasher/messages.js';
import { FlashError, parseHex } from '../../ota-dashboard/public/flasher/avr-flash.js';
import { collect } from '../../ota-dashboard/public/flasher/provision.js';

const flasher = fileURLToPath(new URL('../../ota-dashboard/public/flasher/', import.meta.url));

// an Intel HEX record with a correct checksum
const record = (address, type, data = []) => {
  const body = [data.length, address >> 8, address & 0xff, type, ...data];
  const sum = (0x100 - (body.reduce((a, b) => a + b, 0) & 0xff)) & 0xff;
  return ':' + [...body, sum].map((v) => v.toString(16).padStart(2, '0')).join('').toUpperCase();
};
const messageOf = (run) => { try { run(); } catch (error) { return error.message; } assert.fail('it did not throw'); };

test('a message nobody wrote a rule for is shown as it is', () => {
  assert.equal(translateMessage('Something new and unexpected.'), 'Something new and unexpected.');
  assert.equal(translateMessage(''), '');
});

test('the errors of a bad firmware file', () => {
  const cases = [
    ['hello', 'Berkas firmware rusak, baris 1: bukan rekaman HEX.'],
    [':0200000000', 'Berkas firmware rusak, baris 1: panjang salah.'],
    [':00000001FE', 'Berkas firmware rusak, baris 1: checksum tidak cocok.'],
    [record(0, 9), 'Berkas firmware rusak, baris 1: jenis rekaman tidak dikenal 9.'],
    [`${record(0, 0, [1, 2])}\nnope`, 'Berkas firmware rusak, baris 2: bukan rekaman HEX.'],
    ['', 'Berkas firmware rusak: kosong atau terpotong.'],
  ];
  for (const [text, indonesian] of cases) {
    const english = messageOf(() => parseHex(text));
    assert.notEqual(english, indonesian);
    assert.equal(translateMessage(english), indonesian, english);
  }
  const english = messageOf(() => parseHex(`${record(0x100, 0, [1, 2])}\n${record(0, 1)}`, 16));
  assert.equal(translateMessage(english), 'Berkas firmware rusak, baris 1: firmware tidak muat di board ini.');
});

test('every check of the kiosk settings form has an Indonesian version', () => {
  const { errors } = collect({
    ssid: '', pass: 'short', mid: '', otaurl: 'http://x', pin: '12', demo: '3', setcode: '7KQ2', outlet: '1234', secw: 'abc', secd: 'xyz',
  });
  const wrong = Object.values(errors);
  assert.ok(wrong.length >= 7, `expected a message per bad field, got ${JSON.stringify(errors)}`);
  const more = [
    collect({ ssid: 'x', mid: '12345678' }).errors.mid,                 // too long
    collect({ pass: '12345678' }).errors.ssid,                          // a password without a name
    collect({ ssid: 'a\nb' }).errors.ssid,                              // a line break
    collect({ secw: '0123456789abcdef'.repeat(4), secd: '0123456789abcdef'.repeat(4) }).errors.secd,   // the same secret twice
  ];
  for (const english of [...wrong, ...more]) {
    assert.ok(english, 'a check did not fire');
    assert.notEqual(translateMessage(english), english, `no Indonesian version of: ${english}`);
  }
  assert.equal(translateMessage(errors.pin), 'PIN harus tepat 6 digit.');
  assert.equal(translateMessage(errors.setcode), 'Set Code berbentuk SET-AB12. Salin dari dashboard.');
  assert.equal(translateMessage(errors.outlet), 'Outlet ID terdiri dari 36 karakter, seperti 123e4567-e89b-12d3-a456-426614174000. Salin dari dashboard.');
  assert.equal(translateMessage(errors.secw), 'Device secret terdiri dari 64 karakter: hanya 0-9 dan a-f. Salin dari dashboard.');
  assert.equal(translateMessage('Too long: at most 7 characters.'), 'Terlalu panjang: paling banyak 7 karakter.');
});

test('the kiosk\'s refusals keep the setting name and say that nothing was changed', () => {
  assert.equal(translateMessage('The current admin PIN is wrong. (pin) Nothing was changed.'), 'PIN admin saat ini salah. (pin) Tidak ada yang diubah.');
  assert.equal(translateMessage('Too many wrong PINs. Wait a minute, then try again. Nothing was changed.'), 'Terlalu banyak PIN salah. Tunggu semenit, lalu coba lagi. Tidak ada yang diubah.');
  assert.equal(translateMessage('The kiosk answered “boom”. (ssid) Nothing was changed.'), 'Kios menjawab “boom”. (ssid) Tidak ada yang diubah.');
});

test('the settings step: no answer, and a kiosk that has its own PIN', () => {
  assert.match(translateMessage('The kiosk does not answer. Check that it was installed from this page (older firmware cannot take settings), '
    + 'that the relay driver’s wire is off IO3 and that no other program uses the port.'), /^Kios tidak menjawab\. Periksa bahwa kios dipasang dari halaman ini/);
  assert.match(translateMessage('This kiosk has its own admin PIN: enter it under “Current admin PIN” and press Send again. '
    + '(Forgotten? Install again with “Erase device” ticked.)'), /^Kios ini punya PIN admin sendiri: isi di kolom “PIN admin saat ini”/);
  for (const step of ['Waiting for the kiosk to start…', 'Sending the settings…', 'Saved. Waiting for the kiosk to join the Wi-Fi…']) {
    assert.notEqual(translateMessage(step), step);
  }
});

test('messages with numbers and names in them', () => {
  assert.equal(translateMessage('Verification failed at address 0x01a0. Flash again.'), 'Verifikasi gagal di alamat 0x01a0. Pasang firmware lagi.');
  assert.equal(translateMessage('This chip is not an ATmega328P (signature 1e9514). Nothing was written.'), 'Chip ini bukan ATmega328P (signature 1e9514). Tidak ada yang ditulis.');
  assert.equal(translateMessage('Bootloader found at 57600 baud.'), 'Bootloader ditemukan pada 57600 baud.');
  assert.equal(translateMessage('ATmega328P (signature 1e950f). Writing 5120 bytes.'), 'ATmega328P (signature 1e950f). Menulis 5120 byte.');
  assert.equal(translateMessage('Could not open the port. Close other programs that use it and try again. (Failed to open serial port.)'),
    'Tidak bisa membuka port. Tutup program lain yang memakai port itu, lalu coba lagi. (Failed to open serial port.)');
  assert.equal(translateMessage('Could not load the firmware file (HTTP 404).'), 'Tidak bisa memuat berkas firmware (HTTP 404).');
  assert.equal(translateMessage('This driver runs firmware 0.2.0 with 4 relays. Flash it first.'), 'Pengendali ini memakai firmware 0.2.0 dengan 4 relay. Pasang firmware lebih dulu.');
});

// A safety net: a new plain message written in one of the modules must get a rule here, or the Indonesian page would show it in English.
test('every fixed message of the flasher modules has an Indonesian version', () => {
  const found = [];
  for (const file of ['avr-flash.js', 'relay-tester.js', 'provision.js']) {
    const source = readFileSync(flasher + file, 'utf8');
    for (const [, , text] of source.matchAll(/FlashError\(\s*(['"])((?:\\.|(?!\1).)*)\1\s*[,)]/g)) found.push([file, text.replace(/\\(.)/g, '$1')]);
    for (const [, text] of source.matchAll(/^\s+(?:\w+):\s*'((?:\\.|[^'\\])*)',?$/gm)) if (file === 'provision.js' && /^The |^Too many/.test(text)) found.push([file, text.replace(/\\(.)/g, '$1')]);
  }
  assert.ok(found.length >= 8, `the scan found only ${found.length} messages`);
  for (const [file, english] of found) assert.notEqual(translateMessage(english), english, `${file}: no Indonesian version of: ${english}`);
  assert.ok(new FlashError('x') instanceof Error);
});
