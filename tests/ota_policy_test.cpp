// Host test of the updater's decisions (esp32-kiosk/src/ota_policy.h): versions, manifest fields, install verdict, TLS heap gate.
#include "ota_policy.h"
#include <stdio.h>

static int fails = 0, total = 0;
#define CHECK(c, m) do { total++; if (!(c)) { fails++; printf("FAIL: %s\n", m); } } while (0)

int main() {
  // versions
  CHECK(otaCmpVer("1.8.5", "1.8.4") > 0, "1.8.5 > 1.8.4");
  CHECK(otaCmpVer("1.8.4", "1.8.5") < 0, "1.8.4 < 1.8.5");
  CHECK(otaCmpVer("1.8.5", "1.8.5") == 0, "equal");
  CHECK(otaCmpVer("1.8.10", "1.8.5") > 0, "1.8.10 > 1.8.5 (numbers, not text)");
  CHECK(otaCmpVer("1.10.0", "1.9.9") > 0, "1.10.0 > 1.9.9");
  CHECK(otaCmpVer("2.0", "1.9.9") > 0, "two numbers: 2.0 > 1.9.9");
  CHECK(otaCmpVer("v1.8.5", "1.8.5") == 0, "leading v ignored");
  CHECK(otaCmpVer("garbage", "1.8.5") == 0 && otaCmpVer("1.8.5", "") == 0, "not a version: equal, never newer");
  int v[3];
  CHECK(otaParseVer("1.8.5", v) && v[0] == 1 && v[1] == 8 && v[2] == 5, "parse");
  CHECK(!otaParseVer("1", v) && !otaParseVer("", v) && !otaParseVer(NULL, v) && !otaParseVer("abc", v), "parse refuses non versions");

  // manifest fields
  const char *sha = "050b99a7050b99a7050b99a7050b99a7050b99a7050b99a7050b99a7050b99a7";
  CHECK(otaManifestFieldsOk("1.8.5", sha, 1800000), "good manifest");
  CHECK(otaManifestFieldsOk("1.8.5", "ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789", 100000), "upper-case hex, minimum size");
  CHECK(!otaManifestFieldsOk("1.8.5", sha, 99999), "too small");
  CHECK(!otaManifestFieldsOk("1.8.5", "abc", 1800000), "short sha");
  CHECK(!otaManifestFieldsOk("1.8.5", "zz0b99a7050b99a7050b99a7050b99a7050b99a7050b99a7050b99a7050b99a7", 1800000), "non-hex sha");
  CHECK(!otaManifestFieldsOk("latest", sha, 1800000), "version must parse");
  CHECK(!otaManifestFieldsOk("1.8.5", NULL, 1800000), "null sha");

  // verdict
  CHECK(otaVerdict("1.8.5", "1.8.4", "", "") == OV_NEWER, "newer");
  CHECK(otaVerdict("1.8.4", "1.8.4", "", "") == OV_UP_TO_DATE, "same");
  CHECK(otaVerdict("1.8.3", "1.8.4", "", "") == OV_UP_TO_DATE, "older manifest never downgrades");
  CHECK(otaVerdict("1.8.5", "1.8.4", "1.8.5", "") == OV_REFUSED_BAD, "version that failed before is refused");
  CHECK(otaVerdict("1.8.6", "1.8.4", "1.8.5", "") == OV_NEWER, "a later version than the bad one is fine");
  CHECK(otaVerdict("1.9.0", "1.8.4", "", "1.8.5") == OV_NEED_STEP, "min_version above installed: step first");
  CHECK(otaVerdict("1.9.0", "1.8.5", "", "1.8.5") == OV_NEWER, "min_version equal to installed is allowed");
  CHECK(otaVerdict("1.8.5", "1.8.4", NULL, NULL) == OV_NEWER, "null optional fields");

  // heap gate
  CHECK(!otaHeapOk(61000, 24500), "Wi-Fi + open API connection (58-61 KB, 24.5 KB block): not yet, the connection must let go first");
  CHECK(!otaHeapOk(44800, 20000), "TLS low point: no");
  CHECK(otaHeapOk(88000, 30000), "estimate once the API connection is closed: go");
  CHECK(!otaHeapOk(90000, 12000), "plenty free but fragmented: no");
  CHECK(otaHeapOk(OTA_MIN_FREE, OTA_MIN_BLOCK) && !otaHeapOk(OTA_MIN_FREE - 1, OTA_MIN_BLOCK) && !otaHeapOk(OTA_MIN_FREE, OTA_MIN_BLOCK - 1), "edges");
  CHECK(OTA_MIN_FREE > 61000UL, "the gate is above everything seen while the API connection is open");

  printf("ota policy: %d checks, %d failed\n", total, fails);
  return fails ? 1 : 0;
}
