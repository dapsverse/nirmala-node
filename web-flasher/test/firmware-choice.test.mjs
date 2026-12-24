// node --test web-flasher/test/firmware-choice.test.mjs     (no hardware, no compiler)
// The kiosk card offers two firmwares, production and demo (ota-dashboard/public/flasher/index.html, app.js). Their files are built by
// tools/build_flasher.py (whose --check also looks inside the binaries). These tests tie the page to those files: what the page switches
// between must exist, be named so a person can tell them apart, and be the right build.
import test from 'node:test';
import assert from 'node:assert/strict';
import { existsSync, readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../../ota-dashboard/public/', import.meta.url));
const read = (path, encoding = 'utf8') => readFileSync(root + path, encoding);
const html = read('flasher/index.html');
const script = read('flasher/app.js');

const manifestOf = (url) => JSON.parse(read(url.replace(/^\//, '')));

test('the page offers production and demo, and production is ticked', () => {
  const radios = [...html.matchAll(/<input type="radio" name="variant" value="(\w+)"([^>]*)>/g)].map((m) => ({ value: m[1], checked: /\bchecked\b/.test(m[2]) }));
  assert.deepEqual(radios.map((r) => r.value), ['production', 'demo']);
  assert.deepEqual(radios.map((r) => r.checked), [true, false], 'the safe choice must be the one that is ticked when the page opens');
});

test('the page starts on the production manifest and the script knows both', () => {
  const start = html.match(/<esp-web-install-button manifest="([^"]+)"/)?.[1];
  const table = Object.fromEntries([...script.matchAll(/(production|demo): '([^']+)'/g)].map((m) => [m[1], m[2]]));
  assert.deepEqual(Object.keys(table).sort(), ['demo', 'production']);
  assert.equal(start, table.production);
  assert.notEqual(table.demo, table.production);
  for (const url of Object.values(table)) assert.ok(existsSync(root + url.replace(/^\//, '')), `${url} is not in the site folder`);
});

test('each manifest lists the four flash images, all of them present', () => {
  const info = JSON.parse(read('flasher/build.json'));
  for (const url of ['/flasher/esp32/manifest.json', '/flasher/esp32-demo/manifest.json']) {
    const manifest = manifestOf(url);
    assert.equal(manifest.version, info.kiosk, url);
    assert.equal(manifest.new_install_prompt_erase, true, `${url}: without this the installer erases the kiosk's settings`);
    const parts = manifest.builds[0].parts;
    assert.deepEqual(parts.map((p) => p.offset), [0x1000, 0x8000, 0xe000, 0x10000], url);
    for (const part of parts) {
      const folder = url.slice(0, url.lastIndexOf('/') + 1);
      assert.ok(existsSync(root + (folder + part.path).replace(/^\//, '')), `${folder}${part.path} is listed but missing`);
    }
  }
});

test('a person can tell the two installers apart by their names', () => {
  const production = manifestOf('/flasher/esp32/manifest.json').name;
  const demo = manifestOf('/flasher/esp32-demo/manifest.json').name;
  assert.ok(!/demo/i.test(production), production);
  assert.match(demo, /demo/i);
});

test('the demo firmware is the demo one and the production firmware holds none of it', () => {
  const production = read('flasher/esp32/firmware.bin', null);
  const demo = read('flasher/esp32-demo/firmware.bin', null);
  for (const text of ['Demo: anggap sudah dibayar', 'Demo: lompat ke selesai', 'Kamu member']) {
    assert.ok(demo.includes(text), `the demo firmware lacks "${text}"`);
    assert.ok(!production.includes(text), `the production firmware holds "${text}"`);
  }
  assert.notEqual(production.length, demo.length);
});

test('everything the chooser says is said in both languages', () => {
  const block = (open) => {
    const start = html.indexOf(open);
    assert.ok(start >= 0, open);
    return html.slice(start, html.indexOf('</fieldset>', start));
  };
  const chooser = block('<fieldset class="variants"');
  const count = (text, lang) => (text.match(new RegExp(`<span lang="${lang}"`, 'g')) ?? []).length;
  // "Firmware" (the legend) and "Demo" (a name) are the same in both languages and are written once
  assert.equal(count(chooser, 'id'), count(chooser, 'en'));
  assert.ok(count(chooser, 'id') >= 4);
  // what only matters for the demo firmware: its warning, its button label and the update URL note
  const notes = [...html.matchAll(/class="[^"]*\bdemo-only\b[^"]*"/g)].length;
  assert.ok(notes >= 3, 'the demo-only notes are missing');
  assert.equal(count(html, 'id'), count(html, 'en'), 'a text of the page is missing in one language');
});
