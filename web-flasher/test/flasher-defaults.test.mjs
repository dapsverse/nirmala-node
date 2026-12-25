// The update address the flasher page fills in for itself (ota-dashboard/scripts/prepare-flasher.mjs).
import test from 'node:test';
import assert from 'node:assert/strict';
import { flasherDefaults, DEFAULT_OTA_URL } from '../../ota-dashboard/scripts/prepare-flasher.mjs';

test('the default is the flasher project\'s static manifest', () => {
  assert.equal(DEFAULT_OTA_URL, 'https://nirmala-node-flasher.vercel.app/fw/manifest.json');
  assert.deepEqual(flasherDefaults({}), { otaurl: DEFAULT_OTA_URL });
});

test('the default never turns the kiosk into a fleet node (an address ending in /ota/manifest.json)', () => {
  assert.ok(!DEFAULT_OTA_URL.endsWith('/ota/manifest.json'));
  assert.ok(DEFAULT_OTA_URL.startsWith('https://'));
  assert.ok(DEFAULT_OTA_URL.length <= 159);                       // what the kiosk can store
});

test('the old setting NEXT_PUBLIC_API_URL no longer decides the address', () => {
  assert.equal(flasherDefaults({ NEXT_PUBLIC_API_URL: 'https://ota.example.com' }).otaurl, DEFAULT_OTA_URL);
});

test('FLASHER_OTA_URL overrides it; spaces do not matter', () => {
  assert.equal(flasherDefaults({ FLASHER_OTA_URL: ' https://example.com/fw/manifest.json ' }).otaurl, 'https://example.com/fw/manifest.json');
});

test('FLASHER_OTA_URL=none leaves the field empty', () => {
  assert.equal(flasherDefaults({ FLASHER_OTA_URL: 'none' }).otaurl, '');
  assert.equal(flasherDefaults({ FLASHER_OTA_URL: 'NONE' }).otaurl, '');
});

test('an override that is not https, has spaces, or is too long for the kiosk is left out', () => {
  for (const value of ['http://example.com/m.json', 'example.com', 'https://', 'https://a b.example.com', 'https://' + 'a'.repeat(150) + '.example.com']) {
    assert.equal(flasherDefaults({ FLASHER_OTA_URL: value }).otaurl, '', value);
  }
});
