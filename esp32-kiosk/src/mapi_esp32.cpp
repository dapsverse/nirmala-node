// The kiosk's side of the Machine API client: what machine_api.cpp needs from the ESP32 (mapi_platform.h) and the task that runs it.
#include "variant.h"
#if !KIOSK_DEMO
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <esp_system.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>
#include <stdarg.h>
#include <time.h>
#include "mapi_platform.h"
#include "mapi_sign.h"
#include "machine_api.h"
#include "mapi_policy.h"
#include <esp_heap_caps.h>

#ifndef MAPI_ALLOW_HTTP
#define MAPI_ALLOW_HTTP 0
#endif
#define MAPI_TASK_STACK     12288

// Mozilla CA bundle embedded via board_build.embed_files (data/cert/x509_crt_bundle.bin), the same one the update check uses
extern const uint8_t rootca_crt_bundle_start[] asm("_binary_data_cert_x509_crt_bundle_bin_start");

// ---------------------------------------------------------------- hashes (mbedtls)
namespace ms {
bool sha256(const uint8_t *d, size_t n, uint8_t out[32]) {
  mbedtls_sha256_context c;
  mbedtls_sha256_init(&c);
  mbedtls_sha256_starts(&c, 0);
  mbedtls_sha256_update(&c, d, n);
  mbedtls_sha256_finish(&c, out);
  mbedtls_sha256_free(&c);
  return true;
}
bool hmacSha256(const uint8_t *key, size_t kn, const uint8_t *msg, size_t mn, uint8_t out[32]) {
  const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  return info && mbedtls_md_hmac(info, key, kn, msg, mn, out) == 0;
}
}  // namespace ms

// ---------------------------------------------------------------- the connection
namespace {

// What the worker is waiting on right now (for the stall guard in main.cpp): one network call. A step is made of many calls and may take
// minutes when the network is down (every call runs into its own timeout), which is slow, not hung; only ONE call that never returns is a hang.
volatile uint32_t gOpStart = 0;                     // when the current network call began (0 = none)
volatile uint8_t gOpKind = 0;                       // 1 connect, 2 send, 3 receive
struct OpMark {
  OpMark(uint8_t kind) { gOpKind = kind; uint32_t m = millis(); gOpStart = m ? m : 1; }
  ~OpMark() { gOpStart = 0; }
};
TaskHandle_t gTask = NULL;
volatile uint8_t gRestartsInARow = 0;
uint32_t gGoodSeen = 0;

class EspConn : public mh::Transport {
  WiFiClientSecure sc;
  WiFiClient pc;
  WiFiClient *cur = NULL;
 public:
  bool open(const char *host, uint16_t port, bool tls, uint32_t timeoutMs) override {
    OpMark mark(1);
    close();
    if (tls) {
      sc.setCACertBundle(rootca_crt_bundle_start);
      sc.setTimeout((timeoutMs + 999) / 1000);                     // seconds
      sc.setHandshakeTimeout((timeoutMs + 999) / 1000);
      if (!sc.connect(host, port, (int32_t)timeoutMs)) {
        char why[80] = "";
        sc.lastError(why, sizeof why);
        Serial.printf("API: TLS to %s failed: %s (free heap %u, largest block %u)\n", host, why, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
        sc.stop();
        return false;
      }
      cur = &sc;
    } else {
#if MAPI_ALLOW_HTTP
      pc.setTimeout((timeoutMs + 999) / 1000);
      if (!pc.connect(host, port, (int32_t)timeoutMs)) return false;
      cur = &pc;
#else
      return false;
#endif
    }
    return true;
  }
  bool isOpen() override { return cur && cur->connected(); }
  int send(const uint8_t *b, size_t n) override {
    OpMark mark(2);
    if (!cur) return -1;
    size_t w = cur->write(b, n);
    return w == n ? (int)n : -1;
  }
  int recv(uint8_t *b, size_t max, uint32_t waitMs) override {
    OpMark mark(3);
    if (!cur) return -1;
    uint32_t t0 = millis();
    for (;;) {
      int a = cur->available();
      if (a > 0) {
        int r = cur->read(b, (size_t)a < max ? (size_t)a : max);
        return r > 0 ? r : -1;
      }
      if (!cur->connected()) { cur->stop(); cur = NULL; return -1; }
      if (millis() - t0 >= waitMs) return 0;
      delay(2);
    }
  }
  void close() override {
    if (cur) cur->stop();
    cur = NULL;
  }
  void abandon() { sc.stop(); pc.stop(); cur = NULL; }          // after the task that used it was deleted
  uint32_t now() override { return millis(); }
};

EspConn gConn;
SemaphoreHandle_t gMutex = NULL;

void workerTask(void *) {
  for (;;) {
    uint32_t t0 = millis();
    mapiStep(t0);
    uint32_t d = millis() - t0;
    if (d > 30000UL) Serial.printf("API: one step took %u s (the network is slow or down)\n", (unsigned)(d / 1000));
    uint32_t good = mapiGoodCount();
    if (good != gGoodSeen) { gGoodSeen = good; gRestartsInARow = 0; }
    vTaskDelay(pdMS_TO_TICKS(25));
  }
}

}  // namespace

// ---------------------------------------------------------------- mapi_platform.h
namespace mp {
uint32_t millis() { return ::millis(); }
uint32_t epoch() {
  time_t t = time(nullptr);
  return t < 1700000000 ? 0 : (uint32_t)t;                         // the clock is set by the time service once Wi-Fi is up; before that it counts from 1970
}
uint32_t random32() { return esp_random(); }
bool linkUp() { return WiFi.status() == WL_CONNECTED; }
bool memoryOk() { return mapiHeapOk(ESP.getFreeHeap(), ESP.getMaxAllocHeap()); }
void heap(uint32_t *f, uint32_t *b) { *f = ESP.getFreeHeap(); *b = ESP.getMaxAllocHeap(); }
bool loadStr(const char *key, char *out, size_t n) {
  out[0] = 0;
  Preferences p;
  if (!p.begin("mapi", true)) return false;
  if (p.isKey(key)) p.getString(key, out, n);
  p.end();
  return out[0] != 0;
}
void saveStr(const char *key, const char *v) {
  Preferences p;
  if (!p.begin("mapi", false)) return;
  if (v && *v) p.putString(key, v); else if (p.isKey(key)) p.remove(key);
  p.end();
}
mh::Transport &transport() { return gConn; }
void log(const char *fmt, ...) {
  char b[160];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  Serial.println(b);
}
uint32_t load(const char *key, uint32_t def) {
  Preferences p;
  if (!p.begin("mapi", true)) return def;
  uint32_t v = p.getUInt(key, def);
  p.end();
  return v;
}
void save(const char *key, uint32_t v) {
  Preferences p;
  if (!p.begin("mapi", false)) return;
  p.putUInt(key, v);
  p.end();
}
void lock() {
  if (!gMutex) {                                                    // first use is in setup(), before any other task exists
    gMutex = xSemaphoreCreateRecursiveMutex();
    if (!gMutex) return;
  }
  xSemaphoreTakeRecursive(gMutex, portMAX_DELAY);
}
void unlock() { if (gMutex) xSemaphoreGiveRecursive(gMutex); }
}  // namespace mp

uint32_t mapiStalledMs() { return mapiStallMs(millis(), gOpStart); }      // signed: the other core's stamp may be 1 ms ahead of this core's clock
uint8_t mapiRestartsInARow() { return gRestartsInARow; }

// Replace the network task when ONE call has hung inside the library: delete it, close the socket it was using, start a new one. The screens, the
// cycle engine and the rest of the kiosk go on. Not done when the task holds the shared lock (then it is not a network hang, and deleting it
// would leave the lock taken for ever).
bool mapiRestartWorker() {
  if (!gTask) return false;
  if (gMutex && xSemaphoreGetMutexHolder(gMutex) == gTask) { Serial.println("API: network task holds the shared lock, not replacing it"); return false; }
  vTaskDelete(gTask);
  gTask = NULL;
  gOpStart = 0; gOpKind = 0;
  gConn.abandon();
  if (gRestartsInARow < 255) gRestartsInARow++;
  mapiWorkerRestarted();
  xTaskCreatePinnedToCore(workerTask, "mapi", MAPI_TASK_STACK, NULL, 1, &gTask, 0);
  Serial.printf("API: network task replaced (%u in a row); heap free %u, blk %u\n", (unsigned)gRestartsInARow, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  return gTask != NULL;
}
uint8_t mapiStalledOp() { return gOpKind; }

void mapiBegin() {
  static bool started = false;
  if (started) return;
  started = true;
  xTaskCreatePinnedToCore(workerTask, "mapi", MAPI_TASK_STACK, NULL, 1, &gTask, 0);
}
#endif
