// The update address the flasher page fills in for itself (ota-dashboard/scripts/prepare-flasher.mjs).
import test from 'node:test';
import assert from 'node:assert/strict';
import { flasherDefaults } from '../../ota-dashboard/scripts/prepare-flasher.mjs';

test('the address is the site\'s own server plus /ota/manifest.json', () => {
  assert.deepEqual(flasherDefaults({ NEXT_PUBLIC_API_URL: 'https://ota.example.com' }), { otaurl: 'https://ota.example.com/ota/manifest.json' });
});

test('a trailing slash and spaces around it do not matter', () => {
  assert.equal(flasherDefaults({ NEXT_PUBLIC_API_URL: ' https://ota.example.com/ ' }).otaurl, 'https://ota.example.com/ota/manifest.json');
});

test('nothing is filled in when the setting is missing, empty, or not https', () => {
  for (const value of [undefined, '', '   ', 'http://ota.example.com', 'ota.example.com', 'https://', 'https://a b.example.com']) {
    assert.equal(flasherDefaults({ NEXT_PUBLIC_API_URL: value }).otaurl, '', String(value));
  }
});

test('an address longer than the kiosk can store is left out', () => {
  assert.equal(flasherDefaults({ NEXT_PUBLIC_API_URL: 'https://' + 'a'.repeat(150) + '.example.com' }).otaurl, '');
});
