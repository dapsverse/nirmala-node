#include "ota.h"
#include "version.h"
#include "i18n.h"
#include "sys_reason.h"
#include "ota_policy.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Update.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <mbedtls/sha256.h>
#include <time.h>

// Mozilla CA bundle embedded via board_build.embed_files (data/cert/x509_crt_bundle.bin)
extern const uint8_t rootca_crt_bundle_start[] asm("_binary_data_cert_x509_crt_bundle_bin_start");

OtaInfo ota = { OTA_DISABLED, 0, "", "", 0 };
OtaTelemetry otaTel = {};

static char gManifestUrl[160] = "";
static char gFwUrl[200] = "";
static char gSha[65] = "";
static uint32_t gSize = 0;
static uint32_t nextCheckMs = OTA_FIRST_CHECK_MS;
static uint8_t failCount = 0;
static bool gFleet = false;                        // manifest URL is a self-hosted .../ota/manifest.json: identify this kiosk and send heartbeats
static uint32_t nextBeatMs = OTA_FIRST_BEAT_MS;
static volatile bool beatBusy = false;
static volatile bool gNeedRoom = false;                // a TLS session is due but the heap is too small for it while the Machine API connection is open
static bool ntpStarted = false, healthDone = false, pendingFlag = false, forceCheck = false;

// ---------------------------------------------------------------- version helpers: ota_policy.h (otaCmpVer, otaVerdict), tested on the host
static inline int cmpVer(const char *a, const char *b) { return otaCmpVer(a, b); }

// ---------------------------------------------------------------- serial log: every line starts with "OTA:" and says the heap when it matters
static void heapNow(char *out, size_t n) {
  snprintf(out, n, "heap free %u, min %u, blk %u", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
}
static void logHeap(const char *what) {
  char h[72]; heapNow(h, sizeof h);
  Serial.printf("OTA: %s (%s)\n", what, h);
}

// ---------------------------------------------------------------- tiny JSON field readers
static bool jsonStr(const String &b, const char *key, char *out, size_t n) {
  String k = String("\"") + key + "\"";
  int i = b.indexOf(k);
  if (i < 0) return false;
  i = b.indexOf(':', i);
  if (i < 0) return false;
  i = b.indexOf('"', i);
  if (i < 0) return false;
  int j = b.indexOf('"', i + 1);
  if (j < 0) return false;
  strlcpy(out, b.substring(i + 1, j).c_str(), n);
  return true;
}
static bool jsonNum(const String &b, const char *key, uint32_t &out) {
  String k = String("\"") + key + "\"";
  int i = b.indexOf(k);
  if (i < 0) return false;
  i = b.indexOf(':', i);
  if (i < 0) return false;
  out = (uint32_t)strtoul(b.c_str() + i + 1, NULL, 10);
  return true;
}

static void setError(const char *m) {
  char h[72]; heapNow(h, sizeof h);
  Serial.printf("OTA: FAILED: %s (%s)\n", m, h);
  strlcpy(ota.msg, m, sizeof ota.msg);
  ota.state = OTA_ERROR;
  if (failCount < 3) failCount++;
}

// ---------------------------------------------------------------- identity
static void deviceId(char out[13]) {               // factory MAC as 12 lowercase hex digits
  uint64_t m = ESP.getEfuseMac();
  snprintf(out, 13, "%02x%02x%02x%02x%02x%02x", (unsigned)(m & 0xff), (unsigned)((m >> 8) & 0xff), (unsigned)((m >> 16) & 0xff),
           (unsigned)((m >> 24) & 0xff), (unsigned)((m >> 32) & 0xff), (unsigned)((m >> 40) & 0xff));
}

// ---------------------------------------------------------------- HTTP open (TLS with CA bundle, redirects)
static bool httpBegin(HTTPClient &http, WiFiClientSecure &sc, WiFiClient &pc, const char *url) {
  if (!strncmp(url, "https://", 8)) {
    sc.setCACertBundle(rootca_crt_bundle_start);
    sc.setTimeout(15);
    if (!http.begin(sc, url)) return false;
  } else {
#if OTA_ALLOW_HTTP
    if (!http.begin(pc, url)) return false;
#else
    return false;
#endif
  }
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.setTimeout(15000);
  http.setReuse(false);
  http.setUserAgent("washable-ota/" FW_VERSION);
  if (gFleet) {                                    // lets the server see this kiosk and decide which release it may get
    char id[13]; deviceId(id);
    http.addHeader("X-Device-Id", id);
    http.addHeader("X-Machine-Id", otaTel.machine);
    http.addHeader("X-FW-Version", FW_VERSION);
  }
  return true;
}

// the reason a request failed: the HTTP client's text, plus the TLS library's own when there is one
static void logHttpFail(const char *what, int code, WiFiClientSecure &sc) {
  char tls[80] = "";
  sc.lastError(tls, sizeof tls);
  Serial.printf("OTA: %s failed: HTTP %d (%s)%s%s\n", what, code, HTTPClient::errorToString(code).c_str(), tls[0] ? ", TLS: " : "", tls);
}

// ---------------------------------------------------------------- check task
static void checkTask(void *) {
  ota.state = OTA_CHECKING;
  char url[160];
  strlcpy(url, gManifestUrl, sizeof url);
  logHeap("check: start");
  WiFiClientSecure sc;
  WiFiClient pc;
  HTTPClient http;
  if (!httpBegin(http, sc, pc, url)) { setError("URL harus https"); vTaskDelete(NULL); return; }
  int code = http.GET();
  if (code != 200) {
    logHttpFail("manifest", code, sc);
    char m[56]; snprintf(m, sizeof m, "manifest HTTP %d", code);
    http.end(); setError(m); vTaskDelete(NULL); return;
  }
  if (http.getSize() > 4096) { http.end(); setError("manifest terlalu besar"); vTaskDelete(NULL); return; }
  String body = http.getString();
  http.end();
  logHeap("check: manifest read");

  char ver[16] = "", minv[16] = "", sha[65] = "";
  uint32_t size = 0;
  if (!jsonStr(body, "version", ver, sizeof ver) || !jsonStr(body, "sha256", sha, sizeof sha) || !jsonNum(body, "size", size) || !otaManifestFieldsOk(ver, sha, size)) {
    Serial.printf("OTA: manifest rejected: version=\"%s\" sha256 length=%u size=%lu\n", ver, (unsigned)strlen(sha), (unsigned long)size);
    setError("manifest tidak valid"); vTaskDelete(NULL); return;
  }
  jsonStr(body, "min_version", minv, sizeof minv);
  strlcpy(ota.latest, ver, sizeof ota.latest);
  ota.lastCheckMs = millis();

  Preferences p;
  p.begin("ota", true);
  String bad = p.isKey("badver") ? p.getString("badver", "") : String();
  p.end();

  OtaVerdict verdict = otaVerdict(ver, FW_VERSION, bad.c_str(), minv);
  Serial.printf("OTA: manifest version=%s size=%lu min_version=%s installed=%s badver=%s -> %s\n", ver, (unsigned long)size, minv[0] ? minv : "-", FW_VERSION,
                bad.length() ? bad.c_str() : "-", verdict == OV_NEWER ? "newer, update available" : verdict == OV_UP_TO_DATE ? "not newer, nothing to do" : verdict == OV_REFUSED_BAD ? "refused (failed here before)" : "needs an intermediate version first");
  if (verdict == OV_UP_TO_DATE) { strlcpy(ota.msg, "terbaru", sizeof ota.msg); failCount = 0; ota.state = OTA_IDLE; vTaskDelete(NULL); return; }
  if (verdict == OV_REFUSED_BAD) { strlcpy(ota.msg, "versi ditolak (gagal sebelumnya)", sizeof ota.msg); ota.state = OTA_IDLE; vTaskDelete(NULL); return; }
  if (verdict == OV_NEED_STEP) { strlcpy(ota.msg, "perlu pembaruan bertahap", sizeof ota.msg); ota.state = OTA_IDLE; vTaskDelete(NULL); return; }

  // firmware.bin always lives next to manifest.json (never a URL taken from the manifest)
  strlcpy(gFwUrl, url, sizeof gFwUrl);
  char *slash = strrchr(gFwUrl, '/');
  if (!slash || (size_t)(slash - gFwUrl) + 14 >= sizeof gFwUrl) { setError("URL manifest salah"); vTaskDelete(NULL); return; }
  strcpy(slash + 1, "firmware.bin");
  strlcpy(gSha, sha, sizeof gSha);
  gSize = size;
  failCount = 0;
  ota.msg[0] = 0;
  Serial.printf("OTA: available v%s, firmware at %s\n", ver, gFwUrl);
  ota.state = OTA_AVAILABLE;
  vTaskDelete(NULL);
}

// ---------------------------------------------------------------- heartbeat (fleet dashboard)
static void beatTask(void *) {
  char url[sizeof gManifestUrl + 8];
  strlcpy(url, gManifestUrl, sizeof url);
  char *slash = strrchr(url, '/');
  if (slash && (size_t)(slash - url) + 10 < sizeof url) {
    strcpy(slash + 1, "heartbeat");
    WiFiClientSecure sc;
    WiFiClient pc;
    HTTPClient http;
    if (httpBegin(http, sc, pc, url)) {
      char body[300];
      snprintf(body, sizeof body,
               "{\"fw\":\"%s\",\"up\":%lu,\"heap\":%lu,\"maxblk\":%lu,\"rssi\":%d,\"rst\":%d,\"relay\":%u,\"relayfw\":\"%s\",\"relayrst\":\"%s\",\"jobs\":%u,\"scr\":%u,\"ota\":%u,\"latest\":\"%s\"}",
               FW_VERSION, (unsigned long)(millis() / 1000), (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMaxAllocHeap(),
               (int)WiFi.RSSI(), (int)esp_reset_reason(), (unsigned)otaTel.relayOk, otaTel.relayFw, otaTel.relayRst,
               (unsigned)otaTel.jobs, (unsigned)otaTel.screen, (unsigned)ota.state, ota.latest);
      http.addHeader("Content-Type", "application/json");
      http.POST((uint8_t *)body, strlen(body));
      http.end();
    }
  }
  beatBusy = false;
  vTaskDelete(NULL);
}

// ---------------------------------------------------------------- install task
static void installTask(void *) {
  ota.state = OTA_DOWNLOADING;
  ota.progress = 0;
  logHeap("download: start");
  WiFiClientSecure sc;
  WiFiClient pc;
  HTTPClient http;
  if (!httpBegin(http, sc, pc, gFwUrl)) { setError("URL firmware salah"); vTaskDelete(NULL); return; }
  int code = http.GET();
  if (code != 200) { logHttpFail("firmware", code, sc); char m[56]; snprintf(m, sizeof m, "firmware HTTP %d", code); http.end(); setError(m); vTaskDelete(NULL); return; }
  int len = http.getSize();
  logHeap("download: connected");
  if (len <= 0 || (uint32_t)len != gSize) { Serial.printf("OTA: size mismatch: server says %d, manifest says %lu\n", len, (unsigned long)gSize); http.end(); setError("ukuran firmware tidak cocok"); vTaskDelete(NULL); return; }
  if (!Update.begin(len)) { Serial.printf("OTA: Update.begin(%d) failed (error %u)\n", len, (unsigned)Update.getError()); http.end(); setError("ruang OTA tidak cukup"); vTaskDelete(NULL); return; }

  mbedtls_sha256_context ctx;
  mbedtls_sha256_init(&ctx);
  mbedtls_sha256_starts(&ctx, 0);
  WiFiClient *stream = http.getStreamPtr();
  static uint8_t buf[1436];
  int done = 0;
  uint32_t lastData = millis();
  while (done < len) {
    size_t avail = stream->available();
    if (avail) {
      size_t want = avail > sizeof buf ? sizeof buf : avail;
      if ((int)want > len - done) want = len - done;
      int n = stream->readBytes(buf, want);
      if (n <= 0) continue;
      mbedtls_sha256_update(&ctx, buf, n);
      if (Update.write(buf, n) != (size_t)n) { Update.abort(); mbedtls_sha256_free(&ctx); http.end(); setError("gagal menulis flash"); vTaskDelete(NULL); return; }
      done += n;
      ota.progress = (uint8_t)((uint64_t)done * 100 / len);
      lastData = millis();
    } else {
      if (!stream->connected() && !stream->available()) break;
      if (millis() - lastData > 20000) { Update.abort(); mbedtls_sha256_free(&ctx); http.end(); setError("unduhan terputus"); vTaskDelete(NULL); return; }
      vTaskDelay(pdMS_TO_TICKS(5));
    }
  }
  http.end();
  Serial.printf("OTA: downloaded %d of %d bytes\n", done, len);
  if (done != len) { Update.abort(); mbedtls_sha256_free(&ctx); setError("unduhan tidak lengkap"); vTaskDelete(NULL); return; }

  ota.state = OTA_VERIFYING;
  uint8_t h[32];
  mbedtls_sha256_finish(&ctx, h);
  mbedtls_sha256_free(&ctx);
  char hex[65];
  for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", h[i]);
  if (strcasecmp(hex, gSha) != 0) { Serial.printf("OTA: SHA-256 MISMATCH: expected %s, got %s\n", gSha, hex); Update.abort(); setError("SHA-256 tidak cocok"); vTaskDelete(NULL); return; }
  Serial.printf("OTA: SHA-256 verified (%s)\n", hex);

  Preferences p;                                   // arm the rollback guard BEFORE the new image can boot
  p.begin("ota", false);
  p.putBool("pend", true);
  p.putUChar("boots", 0);
  p.end();
  if (!Update.end(true)) { Serial.printf("OTA: Update.end failed (error %u)\n", (unsigned)Update.getError()); Update.abort(); setError("verifikasi image gagal"); vTaskDelete(NULL); return; }
  {                                                // remember when this update was installed (clock is NTP-synced by the install gate)
    Preferences q;
    if (q.begin("ota", false)) {
      q.putUInt("prevupd", q.getUInt("lastupd", 0));
      q.putString("prevver", q.getString("lastver", ""));
      q.putUInt("lastupd", (uint32_t)time(nullptr));
      q.putString("lastver", ota.latest);
      q.end();
    }
  }
  Serial.printf("OTA: v%s written to the other slot, restarting\n", ota.latest);
  vTaskDelay(pdMS_TO_TICKS(800));
  sysRestart("update installed");
}

// ---------------------------------------------------------------- public API
void otaBoot() {
  Preferences p;
  if (!p.begin("ota", false)) return;
  if (p.getBool("pend", false)) {
    pendingFlag = true;
    uint8_t b = p.getUChar("boots", 0) + 1;
    p.putUChar("boots", b);
    Serial.printf("OTA: first boots of new image: %u/3\n", b);
    if (b >= 3) {                                  // new image keeps failing -> go back to the other slot
      p.putString("badver", FW_VERSION);
      uint32_t pu = p.getUInt("prevupd", 0);
      if (pu) { p.putUInt("lastupd", pu); p.putString("lastver", p.getString("prevver", "")); }
      else { p.remove("lastupd"); p.remove("lastver"); }
      p.putBool("pend", false);
      p.putUChar("boots", 0);
      const esp_partition_t *run = esp_ota_get_running_partition();
      const esp_partition_t *other = esp_ota_get_next_update_partition(run);
      Serial.println("OTA: rolling back to the previous image");
      if (other && esp_ota_set_boot_partition(other) == ESP_OK) { p.end(); delay(100); sysRestart("update rolled back"); }
      Serial.println("OTA: rollback failed (other slot not bootable)");
    }
  }
  p.end();
}

void otaHealthTick(uint32_t nowMs) {
  if (healthDone || !pendingFlag || nowMs < 60000UL) return;
  Preferences p;
  if (p.begin("ota", false)) {
    p.putBool("pend", false);
    p.putUChar("boots", 0);
    p.end();
  }
  healthDone = true;
  Serial.println("OTA: new image marked good");
}

void otaConfigure(const char *url) {
  strlcpy(gManifestUrl, url ? url : "", sizeof gManifestUrl);
  size_t ul = strlen(gManifestUrl), sl = strlen("/ota/manifest.json");
  gFleet = ul > sl && !strcmp(gManifestUrl + ul - sl, "/ota/manifest.json");
  if (!gManifestUrl[0]) { ota.state = OTA_DISABLED; strlcpy(ota.msg, "URL belum diatur", sizeof ota.msg); }
  else if (ota.state == OTA_DISABLED) { ota.state = OTA_IDLE; ota.msg[0] = 0; }
}

void otaForceCheck() { forceCheck = true; }

void otaMakeRoom() { gNeedRoom = true; }          // the install gate asks the Machine API connection to let go of its memory
bool otaNetBusy() { return gNeedRoom || beatBusy || ota.state == OTA_CHECKING || ota.state == OTA_DOWNLOADING || ota.state == OTA_VERIFYING; }

void otaTick(uint32_t nowMs, bool wifiUp, bool canCheck) {
  gNeedRoom = false;
  if (wifiUp && !ntpStarted) {
    configTime(OTA_TZ_SECONDS, 0, "pool.ntp.org", "time.google.com");
    ntpStarted = true;
  }
  if (!gManifestUrl[0]) return;
  if (gFleet && wifiUp && !beatBusy && nowMs >= nextBeatMs && ota.state != OTA_CHECKING && ota.state != OTA_DOWNLOADING && ota.state != OTA_VERIFYING) {
    if (otaHeapOk(ESP.getFreeHeap(), ESP.getMaxAllocHeap())) {
      beatBusy = true;
      nextBeatMs = nowMs + OTA_BEAT_MS;
      xTaskCreatePinnedToCore(beatTask, "ota_beat", 10240, NULL, 1, NULL, 0);
    } else gNeedRoom = true;
  }
  if (ota.state == OTA_ERROR || ota.state == OTA_IDLE) {
    bool due = forceCheck || (nowMs >= nextCheckMs);
    if (due && wifiUp && canCheck && ota.state != OTA_CHECKING) {
      if (!otaHeapOk(ESP.getFreeHeap(), ESP.getMaxAllocHeap())) {            // not enough room for a TLS session: the Machine API connection lets go of its memory
        gNeedRoom = true;
        static uint32_t said = 0;
        if (nowMs - said > 30000UL) { said = nowMs; char h[72]; heapNow(h, sizeof h); Serial.printf("OTA: check waits for memory (%s; needs free >= %lu and blk >= %lu)\n", h, (unsigned long)OTA_MIN_FREE, (unsigned long)OTA_MIN_BLOCK); }
        return;
      }
      forceCheck = false;
      static const uint32_t backoff[4] = { OTA_CHECK_MS, 3600000UL, 7200000UL, 14400000UL };
      nextCheckMs = nowMs + (failCount ? backoff[failCount > 3 ? 3 : failCount] : OTA_CHECK_MS);
      ota.state = OTA_CHECKING;
      xTaskCreatePinnedToCore(checkTask, "ota_chk", 12288, NULL, 1, NULL, 0);
    }
  }
}

bool otaUpdateReady() { return ota.state == OTA_AVAILABLE; }

void otaInstall() {
  if (ota.state != OTA_AVAILABLE) return;
  ota.msg[0] = 0;
  ota.state = OTA_DOWNLOADING;
  ota.progress = 0;
  xTaskCreatePinnedToCore(installTask, "ota_dl", 12288, NULL, 1, NULL, 0);
}

void otaAck() {
  if (ota.state == OTA_ERROR) ota.state = OTA_IDLE;
}

bool otaLastUpdate(uint32_t *epoch, char *ver, size_t n) {
  Preferences p;
  if (!p.begin("ota", true)) return false;
  if (!p.isKey("lastupd")) { p.end(); return false; }              // checking first: a missing key is logged by NVS on every read (the Info page asks once a second)
  uint32_t e = p.getUInt("lastupd", 0);
  String v = p.isKey("lastver") ? p.getString("lastver", "") : String();
  p.end();
  if (e < 1700000000UL) return false;
  *epoch = e;
  strlcpy(ver, v.c_str(), n);
  return true;
}

void otaStatusText(char *out, size_t n) {
  switch (ota.state) {
    case OTA_DISABLED:    snprintf(out, n, "%s", tr("OTA belum diatur")); break;
    case OTA_CHECKING:    snprintf(out, n, "%s", tr("memeriksa pembaruan...")); break;
    case OTA_AVAILABLE:   snprintf(out, n, tr(ota.msg[0] ? "tersedia v%s, menunggu memori" : "tersedia v%s"), ota.latest); break;
    case OTA_DOWNLOADING: snprintf(out, n, tr("mengunduh %u%%"), (unsigned)ota.progress); break;
    case OTA_VERIFYING:   snprintf(out, n, "%s", tr("memverifikasi...")); break;
    case OTA_ERROR:       snprintf(out, n, tr("gagal: %s"), tr(ota.msg)); break;
    default:              snprintf(out, n, "%s", tr(ota.msg[0] ? ota.msg : (ota.lastCheckMs ? "terbaru" : "belum dicek"))); break;
  }
}
