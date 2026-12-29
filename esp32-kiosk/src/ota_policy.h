#pragma once
/*
 * The decisions of the over-the-air updater as pure functions (no Arduino, no FreeRTOS), so the host tests can run them
 * (tests/ota_policy_test.cpp): which version is newer, what a manifest must hold, and whether the heap is big enough to start a TLS session.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- memory for one TLS session (check or download). Measured on a kiosk with Wi-Fi AND the Machine API connection open: free 58-61 KB, largest block 24.5 KB.
// The gate has to be ABOVE what that state offers (otherwise it opens while the API connection still holds its ~25-30 KB and two TLS sessions collide) and BELOW what
// is reachable once the connection has let go (about 85-90 KB free, an estimate, see esp32-kiosk/README.md "OTA memory"). The old rule asked for a 60 KB largest block,
// which a heap with LVGL's 32 KB pool, Wi-Fi and the network task in it is unlikely to ever offer. A TLS session itself needs one block of about 17 KB (record buffer)
// and the task stack one of 12 KB; the rest is many small allocations: so the TOTAL free heap is what has to be large, the block only has to be sane.
#define OTA_MIN_FREE    72000UL
#define OTA_MIN_BLOCK   24000UL
inline bool otaHeapOk(uint32_t freeBytes, uint32_t largestBlock) { return freeBytes >= OTA_MIN_FREE && largestBlock >= OTA_MIN_BLOCK; }

// ---- versions: "1.8.5" or "v1.8.5" (the third number may be missing)
inline bool otaParseVer(const char *s, int v[3]) {
  v[0] = v[1] = v[2] = 0;
  if (!s) return false;
  if (*s == 'v' || *s == 'V') s++;
  return sscanf(s, "%d.%d.%d", &v[0], &v[1], &v[2]) >= 2;
}
inline int otaCmpVer(const char *a, const char *b) {   // <0 a older, 0 equal (or not a version), >0 a newer
  int x[3], y[3];
  if (!otaParseVer(a, x) || !otaParseVer(b, y)) return 0;
  for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] - y[i];
  return 0;
}

// ---- manifest.json: what it must hold
#define OTA_MIN_IMAGE_BYTES 100000UL
inline bool otaIsHex64(const char *s) {
  if (!s || strlen(s) != 64) return false;
  for (int i = 0; i < 64; i++) {
    char c = s[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
  }
  return true;
}
inline bool otaManifestFieldsOk(const char *version, const char *sha, uint32_t size) {
  int v[3];
  return otaParseVer(version, v) && otaIsHex64(sha) && size >= OTA_MIN_IMAGE_BYTES;
}

enum OtaVerdict : uint8_t { OV_NEWER = 0, OV_UP_TO_DATE, OV_REFUSED_BAD, OV_NEED_STEP };
// installed = FW_VERSION, bad = the version that failed here before ("" = none), minVersion = manifest's optional min_version ("" = none)
inline OtaVerdict otaVerdict(const char *manifestVersion, const char *installed, const char *bad, const char *minVersion) {
  if (otaCmpVer(manifestVersion, installed) <= 0) return OV_UP_TO_DATE;
  if (bad && bad[0] && otaCmpVer(manifestVersion, bad) == 0) return OV_REFUSED_BAD;
  if (minVersion && minVersion[0] && otaCmpVer(installed, minVersion) < 0) return OV_NEED_STEP;
  return OV_NEWER;
}
