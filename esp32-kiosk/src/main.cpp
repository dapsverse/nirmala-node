/*
 * Nirmala - self-service laundry kiosk UI (ESP32-3248S035, 320x480 portrait, ST7796 + GT911 touch)
 *
 * Flow:
 *   Idle -> Choose service (Cuci / Keringkan) -> Choose cycle -> Pay with QRIS
 *   -> Payment success -> Washing / Drying in progress -> Cycle done
 * Every customer is a guest, there is nothing to sign in to. The programs, the prices and the payments come from the Nirmala backend through the
 * Machine API client (machine_api.h): without its answer no package can be bought, and a cycle begins only with a START command (from a paid
 * kiosk payment, or from the cashier's dashboard).
 *
 * The same file builds a presentation firmware (variant.h, compile flag KIOSK_DEMO=1): its parts are between #if KIOSK_DEMO and #endif, and
 * the production build compiles none of them. See esp32-kiosk/README.md.
 *
 * Look: the Nirmala design (nirmala_ui.h): an animated first page and an aqua "flood" between pages.
 * Performance notes: screens are built on entry and deleted on exit (only the visible screen
 * animates), the page transition only redraws the part of the screen that changes, and all motion
 * uses small moving objects instead of large rotating/transparent ones.
 */

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <SPIFFS.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include "variant.h"
#include "version.h"
#include "ota.h"
#include "ota_policy.h"
#include "mapi_policy.h"
#include "sys_reason.h"
#include "cycle_abort.h"
#if !KIOSK_DEMO
#include "machine_api.h"
#endif
#if KIOSK_DEMO
#define FW_LABEL FW_VERSION " demo"      // what the kiosk's screen shows; the update check and the heartbeat use FW_VERSION
#else
#define FW_LABEL FW_VERSION
#endif
#include "relay_link.h"
#include "info_mem.h"
#include "provision.h"
#include "brand.h"
#include <lvgl.h>
#include <TFT_eSPI.h>
#include "i18n.h"
// Every label text and every snprintf format goes through tr(): Indonesian source strings are shown in English when the language is EN.
#define lv_label_set_text(o, t) lv_label_set_text((o), tr(t))
#define snprintf(b, n, fmt, ...) snprintf((b), (n), tr(fmt), ##__VA_ARGS__)

extern "C" {
LV_FONT_DECLARE(f_fredoka_20)
LV_FONT_DECLARE(f_fredoka_28)
LV_FONT_DECLARE(f_fredoka_36)
LV_FONT_DECLARE(f_fredoka_48)
LV_FONT_DECLARE(f_fredoka_64)
LV_FONT_DECLARE(f_nunito_14)
LV_FONT_DECLARE(f_nunito_16)
LV_FONT_DECLARE(f_nunito_20)
}

// ============================== CONFIG ==============================
#ifndef DEBUG_KEYS
#define DEBUG_KEYS          0        // serial "#x" debug commands: off in production; enable locally with -DDEBUG_KEYS=1
#endif
#define WDT_SECONDS         20       // task watchdog on the main loop: a hung UI/loop restarts the kiosk
#define PAY_SEC             300
#define SUCCESS_AUTO_MS     5000UL
#define DONE_AUTO_MS        30000UL
#define IDLE_TIMEOUT_MS     60000UL
#define ADMIN_TIMEOUT_MS    180000UL

#define RELAY_WASH_PIN      -1       // optional relays (GPIO 21/25/32/33 belong to touch)
#define RELAY_DRY_PIN       -1
#define RELAY_ON            HIGH
#define RELAY_OFF           LOW

// GT911 capacitive touch
#define GT_SDA              33
#define GT_SCL              32
#define GT_INT              21
#define GT_RST              25
#define GT_ADDR             0x5D
#define TOUCH_SWAP_XY       0
#define TOUCH_INVERT_X      0
#define TOUCH_INVERT_Y      0

#define SCREEN_W            320
#define SCREEN_H            480
#define BL_PIN              27
#define BL_CH               0

#if KIOSK_DEMO
// Demo QRIS payload, drawn as a crisp vector QR. It is deliberately FAKE (valid QRIS framing and CRC, merchant "WASHABLE DEMO - FAKE QR",
// all-zero account number): no payment app can pay it. Put the machine owner's real static QRIS here before production use.
static const char QRIS_PAYLOAD[] =
  "00020101021126440014ID.CO.QRIS.WWW0215ID00000000000000303UMI5204721153033605802ID5923WASHABLE DEMO - FAKE QR6007JAKARTA61051011063047860";
#define QR_SIZE             183      // 61 modules x 3 px
#else
// The QRIS of the order that is being paid is made by the payment backend (POST /machine/v1/payments, field qr_string; an EMV QR payload is at most
// 512 characters) and drawn as a crisp vector QR. Nothing is built in on purpose: a fixed code would send a customer's money to the wrong account,
// or nowhere. payReady(role) is whether that machine can be paid for now: the Machine API client is connected and holds its programs and prices.
// Until then no package can be chosen (see cycBlock()).
static bool payReady(int role) { return mapiRoleReady(role); }
#define QR_SIZE             183      // the QR is drawn in a square of this size: a payload of up to 512 characters has at most 89 modules, so 2 px or more each
#endif

// ============================== PALETTE ==============================
#define C_NAVY    lv_color_hex(0x0A2E3E)                                                  // Nirmala "navy": page background
static bool g_noStroke = false;                                // set while drawing the logo
static bool g_light = false;                                  // light theme (cfg.theme)
#define C_NAVY2   (g_light ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x0F4659))   // card ("deep")
#define C_NAVY3   (g_light ? lv_color_hex(0xCDE7E6) : lv_color_hex(0x17697A))   // field / inactive ("mid")
#define C_TXT     (g_light ? lv_color_hex(0x0A2E3E) : lv_color_white())          // main text
#define C_TEAL    lv_color_hex(0x5CE0D4)                                                  // aqua: the Nirmala accent, also "wash"
#define C_BLUE    lv_color_hex(0x5CE0D4)
#define C_ORANGE  lv_color_hex(0xFFC857)                                                  // warm: "dry"
#define C_MINT    lv_color_hex(0x3BDB7F)                                                  // ok
#define C_RING    lv_color_hex(0x2A6272)                                                  // outline of circles and cards
#define C_LIGHT   (g_light ? lv_color_hex(0x2F6A75) : lv_color_hex(0xB5D3DA))
#define C_MUTED   (g_light ? lv_color_hex(0x5A8089) : lv_color_hex(0x8FB4BD))
#define C_WHITE   lv_color_white()

// ============================== DATA ==============================
// A service (program) of one machine: what the customer sees is the name, the duration and the price.
// The lists are replaced by `optsSet` whenever the backend config (GET /config, `programs`) arrives. The production kiosk starts with empty lists.
#define MAX_OPTS 5
struct Opt { char name[24]; uint32_t amount; uint16_t minutes; char id[40]; };       // amount in rupiah; id: the program id of the backend
static Opt svcOpts[2][MAX_OPTS];                                              // [0] wash programs, [1] dry programs
static uint8_t svcN[2];
static void optsSet(int role, const Opt *list, int n) {
  if (n > MAX_OPTS) n = MAX_OPTS;
  for (int i = 0; i < n; i++) svcOpts[role][i] = list[i];
  svcN[role] = (uint8_t)n;
}
static void optsDefaults() {
#if KIOSK_DEMO
  static const Opt W[3] = { { "Hemat", 12000, 35 }, { "Reguler", 15000, 45 }, { "Intensif", 20000, 60 } };
  static const Opt D[3] = { { "Hangat", 10000, 30 }, { "Standar", 14000, 45 }, { "Kering total", 18000, 60 } };
  optsSet(0, W, 3);
  optsSet(1, D, 3);
#else
  svcN[0] = svcN[1] = 0;                                  // nothing is offered before the backend has sent the programs
#endif
}
static const char *rpText(char *buf, size_t n, uint32_t amount) {            // "Rp 12.000" (Indonesian) / "Rp 12,000" (English)
  char sep = g_lang == LANG_EN ? ',' : '.';
  if (amount >= 1000000) snprintf(buf, n, "Rp %lu%c%03lu%c%03lu", (unsigned long)(amount / 1000000), sep, (unsigned long)(amount / 1000 % 1000), sep, (unsigned long)(amount % 1000));
  else if (amount >= 1000) snprintf(buf, n, "Rp %lu%c%03lu", (unsigned long)(amount / 1000), sep, (unsigned long)(amount % 1000));
  else snprintf(buf, n, "Rp %lu", (unsigned long)amount);
  return buf;
}
static const char *minText(char *buf, size_t n, unsigned minutes) { snprintf(buf, n, tr("%u menit"), minutes); return buf; }

#if KIOSK_DEMO
enum Scr { SC_IDLE, SC_SERVICE, SC_CYCLE, SC_PAY, SC_SUCCESS, SC_RUN, SC_DONE, SC_PIN, SC_SETTINGS, SC_WIFI, SC_EDIT, SC_OTA, SC_MASK, SC_PHONE, SC_CHECK, SC_OTP, SC_MHOME, SC_RTEST, SC_INFO, SC_WEB, SC_HEALTH, SC_ABOUT, SC_COUNT };
#else
enum Scr { SC_IDLE, SC_SERVICE, SC_CYCLE, SC_PAY, SC_SUCCESS, SC_RUN, SC_DONE, SC_PIN, SC_SETTINGS, SC_WIFI, SC_EDIT, SC_OTA, SC_RTEST, SC_INFO, SC_WEB, SC_HEALTH, SC_ABOUT, SC_COUNT };
// The number of a screen in the heartbeat to the fleet server (SCREENS in ota-server/src/nodes.ts). It keeps the numbers that firmware before
// 1.5.0 sent, when five pages that are gone now sat between the update page and the relay test, so the server reads kiosks of every version.
static uint8_t screenWireId(Scr s) { return s >= SC_RTEST ? (uint8_t)(s + 5) : (uint8_t)s; }
#endif

static int svc = 0;          // 0 = wash, 1 = dry
static int pick = 1;         // selected option
static Scr curScr = SC_IDLE;
static uint32_t lastActMs = 0;
static bool cfgRebuild = false;   // new settings arrived over USB: rebuild the first page
static Scr pendingScr = SC_IDLE;                     // the page that showScreen() asked for; loop() builds it right after the touch/timer callbacks have returned
static bool swapPending = false;

static const Opt *curOpt() { return &svcOpts[svc][pick < svcN[svc] ? pick : 0]; }
static lv_color_t accentCol() { return svc ? C_ORANGE : C_BLUE; }

// ---- background jobs: one wash machine + one dry machine run independently of whatever screen is showing
enum JobState : uint8_t { JS_FREE, JS_RUN, JS_DONE };      // JS_DONE = finished, clothes not collected yet
enum JobStep : uint8_t { ST_POWER, ST_GAP, ST_PLAY, ST_RUN };   // the machine's buttons: power on, wait, play, (the cycle runs), power off
struct Job { JobState st; JobStep step; uint8_t opt; uint32_t stepAt, startMs, durMs, doneMs; char name[24]; char cmdId[40]; };   // name: kept so a new backend config never renames a running cycle; cmdId: the START command that began it
static Job jobs[2];                                         // [0] wash, [1] dry
#include "pzem_cycle.h"
#include "cycle_lock.h"
#include "job_pause.h"
static jpause::State jobPause[2];                           // [0] wash, [1] dry
static bool jobPausable(int k) { return jobs[k].st == JS_RUN && jobs[k].step == ST_RUN; }
static bool anyJobRunning() { return jobs[0].st == JS_RUN || jobs[1].st == JS_RUN; }

// ============================== SETTINGS (persisted in NVS) ==============================
struct Cfg {
  char owner[32], ownerId[32], machineId[8], ssid[33], pass[65], apiUrl[96], apiKey[64], pin[8], otaUrl[160];
  char outletId[37], setCode[16], secretW[65], secretD[65];   // from the Nirmala dashboard: who this kiosk is, and one device secret per machine (washer, dryer)
  char label[24];     // the kiosk's name shown at the top right of the pages (the backend's, e.g. "Kiosk1"); empty = "Mesin <id>"
  uint8_t bright;     // 20..100 %
  uint8_t lang;       // 0 = Indonesian, 1 = English
  uint8_t theme;      // 0 = dark, 1 = light
#if KIOSK_DEMO
  bool demo;          // true = 1 second per "minute"
#endif
};
static Cfg cfg;
static Preferences prefs;
static char machineName[24] = "Mesin 03";
static int blMax = 255;
static bool spiffsOk = false;

// All text settings in one table: used by NVS load/save and by the flash mirror (/cfg.bak).
struct CfgStr { const char *key; char *p; size_t cap; const char *def; };
static const CfgStr CFG_STR[] = {
  { "owner",   cfg.owner,     sizeof cfg.owner,     ""     },
  { "ownerid", cfg.ownerId,   sizeof cfg.ownerId,   ""     },
  { "mid",     cfg.machineId, sizeof cfg.machineId, "03"   },
  { "ssid",    cfg.ssid,      sizeof cfg.ssid,      ""     },
  { "pass",    cfg.pass,      sizeof cfg.pass,      ""     },
  { "apiurl",  cfg.apiUrl,    sizeof cfg.apiUrl,    ""     },
  { "apikey",  cfg.apiKey,    sizeof cfg.apiKey,    ""     },
  { "pin",     cfg.pin,       sizeof cfg.pin,       "123456" },
  { "otaurl",  cfg.otaUrl,    sizeof cfg.otaUrl,    ""     },
  { "outlet",  cfg.outletId,  sizeof cfg.outletId,  ""     },
  { "setcode", cfg.setCode,   sizeof cfg.setCode,   ""     },
  { "secw",    cfg.secretW,   sizeof cfg.secretW,   ""     },      // the secrets are only ever written here, never shown or printed
  { "secd",    cfg.secretD,   sizeof cfg.secretD,   ""     },
  { "label",   cfg.label,     sizeof cfg.label,     ""     },
};

static void updateMachineName() {
  if (cfg.label[0]) strlcpy(machineName, cfg.label, sizeof machineName);
  else snprintf(machineName, sizeof machineName, "Mesin %s", cfg.machineId);
}
static void applyBright() {
  if (cfg.bright < 20) cfg.bright = 20;
  if (cfg.bright > 100) cfg.bright = 100;
  blMax = 51 + ((int)cfg.bright - 20) * (255 - 51) / 80;
}
#if KIOSK_DEMO
// An update would turn the presentation kiosk into a production one, and its heartbeat would appear in the fleet: it never checks.
static const char *otaUrlEff() { return ""; }
#else
static const char *otaUrlEff() { return cfg.otaUrl[0] ? cfg.otaUrl : OTA_DEFAULT_URL; }
#endif

static uint32_t crc32buf(const uint8_t *d, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= d[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(c & 1)));
  }
  return ~c;
}

// Flash mirror of the settings (text "key=value" lines + CRC) in the SPIFFS partition. It survives OTA like NVS does
// and restores the settings if NVS is ever empty/corrupt. Layout-independent, so later firmware versions can read it.
static void backupWrite() {
  if (!spiffsOk) return;
  String s;
  for (const CfgStr &e : CFG_STR) {
    String v = e.p;
    v.replace('\n', ' ');
    v.replace('\r', ' ');
    s += e.key; s += '='; s += v; s += '\n';
  }
  s += "bright=" + String(cfg.bright) + "\n";
#if KIOSK_DEMO
  s += "demo=" + String(cfg.demo ? 1 : 0) + "\n";
#endif
  s += "lang=" + String((int)cfg.lang) + "\n";
  s += "theme=" + String((int)cfg.theme) + "\n";
  char crc[24];
  snprintf(crc, sizeof crc, "crc=%08x\n", (unsigned)crc32buf((const uint8_t *)s.c_str(), s.length()));
  File f = SPIFFS.open("/cfg.tmp", FILE_WRITE);
  if (!f) return;
  f.print(s);
  f.print(crc);
  f.close();
  SPIFFS.remove("/cfg.bak");
  SPIFFS.rename("/cfg.tmp", "/cfg.bak");
}
static bool backupRestore() {
  if (!spiffsOk || !SPIFFS.exists("/cfg.bak")) return false;
  File f = SPIFFS.open("/cfg.bak", FILE_READ);
  if (!f) return false;
  String all = f.readString();
  f.close();
  int ci = all.lastIndexOf("crc=");
  if (ci < 0) return false;
  String body = all.substring(0, ci);
  if (crc32buf((const uint8_t *)body.c_str(), body.length()) != (uint32_t)strtoul(all.c_str() + ci + 4, NULL, 16)) return false;
  int pos = 0;
  while (pos < (int)body.length()) {
    int e = body.indexOf('\n', pos);
    if (e < 0) break;
    String line = body.substring(pos, e);
    pos = e + 1;
    int eq = line.indexOf('=');
    if (eq < 0) continue;
    String k = line.substring(0, eq), v = line.substring(eq + 1);
    for (const CfgStr &c : CFG_STR) if (k == c.key) strlcpy(c.p, v.c_str(), c.cap);
    if (k == "bright") cfg.bright = (uint8_t)v.toInt();
#if KIOSK_DEMO
    if (k == "demo") cfg.demo = v.toInt() != 0;
#endif
    if (k == "lang") cfg.lang = v.toInt() == 1 ? 1 : 0;
    if (k == "theme") cfg.theme = v.toInt() == 1 ? 1 : 0;
  }
  return true;
}

static void saveCfg() {
  prefs.begin("washable", false);
  for (const CfgStr &c : CFG_STR) prefs.putString(c.key, c.p);
  prefs.putUChar("bright", cfg.bright);
#if KIOSK_DEMO
  prefs.putBool("demo", cfg.demo);
#endif
  prefs.putUChar("lang", cfg.lang);
  prefs.putUChar("theme", cfg.theme);
  prefs.putUChar("cfgv", 1);
  prefs.end();
  backupWrite();
}
static void loadCfg() {
  for (const CfgStr &c : CFG_STR) strlcpy(c.p, c.def, c.cap);
  cfg.bright = 100;
#if KIOSK_DEMO
  cfg.demo = true;
#endif
  cfg.lang = 0;
  cfg.theme = 0;
  bool have = false, restored = false;
  if (prefs.begin("washable", true)) {
    have = prefs.isKey("mid") || prefs.isKey("ssid") || prefs.isKey("pin") || prefs.isKey("cfgv") || prefs.isKey("owner");
    if (have) {
      for (const CfgStr &c : CFG_STR) strlcpy(c.p, prefs.getString(c.key, c.def).c_str(), c.cap);
      cfg.bright = prefs.getUChar("bright", 100);
#if KIOSK_DEMO
      cfg.demo = prefs.getBool("demo", true);
#endif
      cfg.lang = prefs.getUChar("lang", 0) == 1 ? 1 : 0;
      cfg.theme = prefs.getUChar("theme", 0) == 1 ? 1 : 0;
    }
    prefs.end();
  }
  if (!have) restored = backupRestore();            // NVS empty: try the flash mirror
  if (strlen(cfg.pin) != 6) strlcpy(cfg.pin, "123456", sizeof cfg.pin);     // PIN is exactly 6 digits (older 4-digit PINs reset to the default)
  if (!cfg.machineId[0]) strlcpy(cfg.machineId, "03", sizeof cfg.machineId);
  if (restored) { saveCfg(); Serial.println("CFG: restored from flash backup"); }
  else if (have && spiffsOk && !SPIFFS.exists("/cfg.bak")) backupWrite();   // first boot after the OTA-capable update
  g_lang = cfg.lang;
  g_light = cfg.theme == 1;
  updateMachineName();
  applyBright();
}
// Before an OTA: write everything, read it back, and refuse to update if anything differs.
static bool cfgFlushVerify() {
  saveCfg();
  if (!prefs.begin("washable", true)) return false;
#if KIOSK_DEMO
  bool ok = prefs.getUChar("bright", 0) == cfg.bright && prefs.getBool("demo", !cfg.demo) == cfg.demo;
#else
  bool ok = prefs.getUChar("bright", 0) == cfg.bright;
#endif
  for (const CfgStr &c : CFG_STR) if (strcmp(prefs.getString(c.key, "\x01").c_str(), c.p) != 0) ok = false;
  prefs.end();
  return ok;
}
#if KIOSK_DEMO
static uint32_t secPerMin() { return cfg.demo ? 1 : 60; }
#endif
static uint32_t wifiAttemptMs = 0;
static void wifiConnect() {
  if (!cfg.ssid[0]) return;
  wifiAttemptMs = millis();
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  WiFi.begin(cfg.ssid, cfg.pass);
}
// A kiosk that lost its network keeps trying: after a minute without it, and every minute after, the connection is begun again
// (the radio can be stuck after a router restart). Not while the settings pages run their own access point.
static void wifiWatch(uint32_t now);

// ============================== RGB STATUS LED ==============================
// Colour code (priority top to bottom):
//   blue pulse ........ firmware update downloading
#if KIOSK_DEMO
//   red x3 / x2 flash . error (payment timeout, wrong PIN / member code, update failed)
#else
//   red x3 / x2 flash . error (payment timeout, wrong PIN, update failed)
#endif
//   green x3 / x5 ..... payment received / cycle finished
//   yellow solid ...... wash / dry running, Wi-Fi OK      yellow<->red alternate: running but Wi-Fi lost
#if KIOSK_DEMO
//   yellow slow blink . waiting for payment               yellow fast blink: checking member / entering code
#else
//   yellow slow blink . waiting for payment
#endif
//   purple solid ...... admin pages (PIN, settings, Wi-Fi, editor)
//   blue blink ........ Wi-Fi connecting (first 20 s)
//   green solid ....... Wi-Fi connected and ready         red solid: Wi-Fi lost and nothing running
#define LED_R_PIN       4
#define LED_G_PIN       16
#define LED_B_PIN       17
#define LED_ACTIVE_LOW  1        // the on-board RGB LED is common-anode
#define LED_LEVEL       0        // the RGB LED stays off (owner's choice); 90 brings the status colours back
#define LED_SELFTEST    0        // red -> green -> blue at boot
static const uint8_t LED_CH[3] = { 1, 2, 3 };

struct Rgb { uint8_t r, g, b; };
static const Rgb LC_OFF = { 0, 0, 0 }, LC_RED = { 255, 0, 0 }, LC_GREEN = { 0, 255, 0 }, LC_YELLOW = { 255, 110, 0 },
                 LC_BLUE = { 0, 70, 255 }, LC_PURPLE = { 170, 0, 255 };
enum LedKind : uint8_t { LK_SOLID, LK_BLINK, LK_PULSE, LK_ALT };
struct LedPat { LedKind kind; Rgb a, b; uint16_t period; const char *name; };

static uint32_t ledFlashUntil = 0;
static Rgb ledFlashCol = LC_OFF;

static void ledWrite(Rgb c) {
  static int last[3] = { -1, -1, -1 };
  const uint8_t v[3] = { c.r, c.g, c.b };
  for (int i = 0; i < 3; i++) {
    int d = (int)v[i] * LED_LEVEL / 255;
    if (LED_ACTIVE_LOW) d = 255 - d;
    if (d != last[i]) { last[i] = d; ledcWrite(LED_CH[i], d); }
  }
}
static void ledFlash(Rgb c, int times) { ledFlashCol = c; ledFlashUntil = millis() + (uint32_t)times * 240; }

static LedPat ledDecide(uint32_t now) {
  bool wifi = WiFi.status() == WL_CONNECTED;
  if (ota.state == OTA_DOWNLOADING || ota.state == OTA_VERIFYING || curScr == SC_OTA) return { LK_PULSE, LC_BLUE, LC_OFF, 1600, "update" };
  switch (curScr) {
    case SC_PAY:
    case SC_SUCCESS:
      return wifi ? LedPat{ LK_BLINK, LC_YELLOW, LC_OFF, 1200, "payment" } : LedPat{ LK_ALT, LC_YELLOW, LC_RED, 1200, "payment-offline" };
#if KIOSK_DEMO
    case SC_CHECK:
    case SC_OTP:
      return { LK_BLINK, LC_YELLOW, LC_OFF, 500, "member-check" };
#endif
    case SC_PIN:
    case SC_SETTINGS:
    case SC_WIFI:
    case SC_EDIT:
    case SC_RTEST:
    case SC_INFO:
    case SC_WEB:
    case SC_HEALTH:
      return { LK_SOLID, LC_PURPLE, LC_OFF, 0, "admin" };
    default:
      break;
  }
  if (anyJobRunning())
    return wifi ? LedPat{ LK_SOLID, LC_YELLOW, LC_OFF, 0, "running" } : LedPat{ LK_ALT, LC_YELLOW, LC_RED, 1200, "running-offline" };
  if (!wifi && cfg.ssid[0] && now - wifiAttemptMs < 20000) return { LK_BLINK, LC_BLUE, LC_OFF, 900, "wifi-connecting" };
  return wifi ? LedPat{ LK_SOLID, LC_GREEN, LC_OFF, 0, "ready" } : LedPat{ LK_SOLID, LC_RED, LC_OFF, 0, "wifi-lost" };
}

static void ledTick(uint32_t now) {
  if (now < ledFlashUntil) { ledWrite(((ledFlashUntil - now) / 120) % 2 ? ledFlashCol : LC_OFF); return; }
  LedPat p = ledDecide(now);
  static const char *lastName = NULL;
  if (p.name != lastName && strcmp(p.name, lastName ? lastName : "")) { lastName = p.name; Serial.printf("LED: %s\n", p.name); }
  switch (p.kind) {
    case LK_SOLID: ledWrite(p.a); break;
    case LK_BLINK: ledWrite((now % p.period) < p.period / 2 ? p.a : LC_OFF); break;
    case LK_ALT:   ledWrite((now % p.period) < p.period / 2 ? p.a : p.b); break;
    case LK_PULSE: {
      uint32_t ph = now % p.period, half = p.period / 2;
      uint32_t lv = ph < half ? ph * 255 / half : (p.period - ph) * 255 / half;
      ledWrite({ (uint8_t)(p.a.r * lv / 255), (uint8_t)(p.a.g * lv / 255), (uint8_t)(p.a.b * lv / 255) });
      break;
    }
  }
}
static void ledInit() {
  const uint8_t pins[3] = { LED_R_PIN, LED_G_PIN, LED_B_PIN };
  for (int i = 0; i < 3; i++) { ledcSetup(LED_CH[i], 5000, 8); ledcAttachPin(pins[i], LED_CH[i]); }
  ledWrite(LC_OFF);
#if LED_SELFTEST
  const Rgb seq[3] = { LC_RED, LC_GREEN, LC_BLUE };
  for (int i = 0; i < 3; i++) { ledWrite(seq[i]); delay(220); }
  ledWrite(LC_OFF);
#endif
}

// ============================== HARDWARE ==============================
TFT_eSPI tft = TFT_eSPI();

static lv_disp_draw_buf_t drawBuf;
#define DRAW_LINES 24                      // lines per render strip: fewer, taller strips = less per-strip overhead (buffers live in the DMA heap)
static lv_color_t *buf1, *buf2;
static lv_disp_drv_t dispDrv;
static lv_indev_drv_t indevDrv;

static void setRelays(bool wash, bool dry) {
#if RELAY_WASH_PIN >= 0
  digitalWrite(RELAY_WASH_PIN, wash ? RELAY_ON : RELAY_OFF);
#endif
#if RELAY_DRY_PIN >= 0
  digitalWrite(RELAY_DRY_PIN, dry ? RELAY_ON : RELAY_OFF);
#endif
  (void)wash; (void)dry;
}

static uint32_t jobElapsed(int k, uint32_t now) {
  int32_t d = (int32_t)(now - jobs[k].startMs);          // signed: a start time slightly in the future counts as 0, never as a huge wrap-around
  if (d < 0) return 0;
  return (uint32_t)d > jobs[k].durMs ? jobs[k].durMs : (uint32_t)d;
}
// The washer has no duration: no countdown, progress or minutes are shown for it (it ends on its sensor).
static bool timed(int k) { return KIOSK_DEMO || k != 0; }
static int jobRemainSec(int k, uint32_t now) { return (jobs[k].durMs - jobElapsed(k, now) + 999) / 1000; }
static void jobsApplyRelays() { setRelays(jobs[0].st == JS_RUN, jobs[1].st == JS_RUN); }

// ============================== power figures of a running cycle (pzem_cycle.h, pzem_config.h) ==============================
static pzem::Agg pwrAgg[2];                // [0] wash, [1] dry: aggregates of the running cycle (a few bytes, no per-sample arrays)
static pzem::Idle pwrIdle[2];
static bool pwrEnd[2];                     // the machine stopped by itself (washer door lock sensor, or PZEM_END_DETECT)
static cyclock::State washLock;
static uint32_t pwrLogAt[2], pwrPollAt;
static uint8_t pwrPollNext;

// A fresh, valid reading of machine k's meter, or false (link down, meter silent, old or absurd value).
static bool pwrRead(int k, uint32_t now, uint32_t maxAgeMs, pzem::Sample *s) {
  if (!(rl.up && rl.helloOk)) return false;
  const RlMeter &m = rlMeters[k];
  if (!pzem::fresh(m.live, m.atMs, m.deciwatts, now, maxAgeMs)) return false;
  s->dw = m.deciwatts; s->ma = m.milliamps; s->wh = m.wattHours;
  return true;
}
static void pwrAddStart(int k, char *d, size_t cap, uint32_t now) {   // cycle_started: {w, ma, wh} added to the event's data
  pzem::Sample s;
  char f[64];
  if (pwrRead(k, now, PZEM_START_STALE_MS, &s) && pzem::startFrag(f, sizeof f, s)) pzem::appendFrag(d, cap, f);
}
static void pwrAddEnd(int k, char *d, size_t cap) {                   // cycle_done / cycle_aborted: {avg_w, peak_w, end_w, wh_used, samples, run_s}
  char f[112];
  uint32_t runS = (uint32_t)((millis() - pwrAgg[k].startMs) / 1000UL);
  if (pzem::endFrag(f, sizeof f, pwrAgg[k], runS)) pzem::appendFrag(d, cap, f);
}
// Ask the meters: one question per PZEM_POLL_MS (the relay test page does the same every 600 ms), only for machines in use; slowly for idle ones.
// rlMeterAsk() is one short serial write; the answer arrives in rlTick().
static void pwrPoll(uint32_t now) {
  if (!rl.helloOk || curScr == SC_RTEST || rlHealthBusy()) return;    // the installer pages do their own asking
  bool run[2] = { jobs[0].st == JS_RUN, jobs[1].st == JS_RUN };
  uint32_t every = (run[0] || run[1]) ? PZEM_POLL_MS : PZEM_IDLE_POLL_MS;
  if (!every || (int32_t)(now - pwrPollAt) < 0) return;
  pwrPollAt = now + every;
  for (int i = 0; i < 2; i++) {
    int k = (pwrPollNext + i) & 1;
    if ((run[0] || run[1]) && !run[k]) continue;
    pwrPollNext = (uint8_t)((k + 1) & 1);
    rlMeterAsk((uint8_t)(k + 1));
    return;
  }
}
static void pwrTick(uint32_t now) {
  pwrPoll(now);
  for (int k = 0; k < 2; k++) {
    bool running = jobs[k].st == JS_RUN && jobs[k].step == ST_RUN;
    if (!running) { pwrAgg[k].active = false; pwrEnd[k] = false; pzem::idleReset(pwrIdle[k]); if (k == 0) washLock = cyclock::State(); continue; }
    if (jobPause[k].paused) { if (k == 0) washLock = cyclock::State(); pzem::idleReset(pwrIdle[k]); continue; }
    if (k == 0 && !pwrEnd[0] && cyclock::stopped(washLock, rl.up ? rl.lock : -1, now)) { pwrEnd[0] = true; Serial.println("LOCK wash stopped"); }
    if (!pwrAgg[k].active) { pzem::reset(pwrAgg[k], now); pzem::idleReset(pwrIdle[k]); pwrLogAt[k] = now + PZEM_LOG_MS; }
    pzem::Sample s = {};
    bool ok = pwrRead(k, now, PZEM_STALE_MS, &s);
    if (ok) pzem::add(pwrAgg[k], s, rlMeters[k].atMs);
#if PZEM_END_DETECT
    bool allowed = k == 0 || PZEM_END_DETECT_DRYER;
    if (allowed && !pwrEnd[k] && pzem::endDecision(pwrIdle[k], ok, s.dw, (uint32_t)jobElapsed(k, now), now, pzem::idleDwDefault(), PZEM_IDLE_MIN * 60000UL, PZEM_MIN_RUN_MIN * 60000UL)) {
      pwrEnd[k] = true;
      Serial.printf("PWR %s idle-end\n", k ? "dry" : "wash");
    }
#endif
    if ((int32_t)(now - pwrLogAt[k]) >= 0) {
      pwrLogAt[k] = now + PZEM_LOG_MS;
      const pzem::Agg &a = pwrAgg[k];
      if (ok && a.n) {
        char w[16], avg[16], pk[16];
        pzem::fmtDw(w, sizeof w, s.dw); pzem::fmtDw(avg, sizeof avg, pzem::avgDw(a)); pzem::fmtDw(pk, sizeof pk, a.peakDw);
        Serial.printf("PWR %s w=%s ma=%lu avg=%s peak=%s wh=%lu\n", k ? "dry" : "wash", w, (unsigned long)s.ma, avg, pk, (unsigned long)a.whAcc);
      } else Serial.printf("PWR %s no-data\n", k ? "dry" : "wash");
    }
  }
}


// ---- the machines' buttons ------------------------------------------------------------------------------------------
// Each machine has two buttons, wired to two relays that are only ever PRESSED for one second (the channels are named just below). A cycle is: press power, wait, press play,
// (the machine runs for the program's minutes), then press play/pause (it pauses), wait, press power. The machine's own program is 45 minutes, so a shorter one
// is cut off by the kiosk: a person would pause it before switching it off, and so does the kiosk. A program of PAUSE_BELOW_MS or more may already have been
// finished by the machine itself, and a play/pause press then could start it again, so it ends with the power press only. The controller switches each
// relay off by itself after its 1 s ttl, so a hung kiosk can never leave a button held down.
#define PULSE_S             1          // how long a button is held (the controller's ttl, in seconds)
#define PULSE_GUARD_MS      1400UL     // the next press starts this long after the last one began
#define POWER_TO_PLAY_MS    5000UL     // from the power press to the play press: the machine wakes up
#define PAUSE_TO_POWER_MS   3000UL     // from the pause press to the power press at the end
#define PAUSE_BELOW_MS      (43UL * 60000UL)   // shorter programs end with a pause press first (the machine's own program is 45 minutes)
// Which relay channel (1-4) of the controller is wired to which button, per machine (0 = washer, 1 = dryer). The controller knows nothing of
// this: it only closes the channels the kiosk names for the seconds the kiosk names. Change the wiring here, not in the controller.
static const uint8_t BTN_POWER_CH[2] = { 1, 4 };
static const uint8_t BTN_PLAY_CH[2]  = { 3, 2 };
static inline uint8_t btnPower(int k) { return (uint8_t)(1u << (BTN_POWER_CH[k] - 1)); }
static inline uint8_t btnPlay(int k)  { return (uint8_t)(1u << (BTN_PLAY_CH[k] - 1)); }
enum : uint8_t { OFF_NONE = 0, OFF_POWER = 1, OFF_PAUSE = 2 };   // OFF_POWER = 1 is what older firmware saved as "true"
static uint8_t offStage[2];            // the machine ran its time: OFF_PAUSE = its play/pause button, then its power button, still have to be pressed; OFF_POWER = only the power button
static uint32_t offGapAt[2];           // the power press waits for this time after the pause press (0 = no wait)
static uint32_t pulseBusyUntil = 0;    // one press at a time on the serial line

#if KIOSK_DEMO
static bool pulseLink() { return rl.up && rl.helloOk; }
static bool pulseNeeded() { return rl.helloOk || !cfg.demo; }   // demo without a controller: nothing to press, the cycle runs on the timer
#else
static bool pulseLink() { return rl.up && rl.helloOk; }
static bool pulseNeeded() { return true; }
#endif

// Press one button for a second. false = not now (link down or another press in progress): the caller asks again.
static bool pulseTry(uint8_t bit, uint32_t now) {
  if (!pulseNeeded()) return true;
  if ((int32_t)(now - pulseBusyUntil) < 0 || !pulseLink()) return false;
  if (!rlRelay(bit, 0, PULSE_S)) return false;
  pulseBusyUntil = now + PULSE_GUARD_MS;
  Serial.printf("RELAY press %u\n", (unsigned)bit);
  return true;
}
static void offFlagSave(int k) {
  Preferences p;
  if (!p.begin("jobs", false)) return;
  char key[3] = { 'o', (char)('0' + k), 0 };
  if (p.getUChar(key, 0) != offStage[k]) p.putUChar(key, offStage[k]);
  p.end();
}
static void pauseSave(int k) {
  Preferences p;
  if (!p.begin("jobs", false)) return;
  char key[3] = { 'p', (char)('0' + k), 0 };
  if (p.getBool(key, false) != jobPause[k].paused) p.putBool(key, jobPause[k].paused);
  p.end();
}
static void pauseLoad() {                                    // a paused cycle stays paused over a restart
  Preferences p;
  if (!p.begin("jobs", true)) return;
  for (int k = 0; k < 2; k++) { char key[3] = { 'p', (char)('0' + k), 0 }; jobPause[k].want = jobPause[k].paused = p.getBool(key, false); }
  p.end();
}
static void offFlagLoad() {
  Preferences p;
  if (!p.begin("jobs", true)) return;
  for (int k = 0; k < 2; k++) { char key[3] = { 'o', (char)('0' + k), 0 }; uint8_t v = p.getUChar(key, 0); offStage[k] = v <= OFF_PAUSE ? v : OFF_NONE; }
  p.end();
}

#if KIOSK_DEMO
// The controller drives the relays when it answers; in demo mode without a controller the cycle just runs on the timer.
static bool relayControl() { return rl.helloOk || !cfg.demo; }
static bool controllerReady() { return cfg.demo || (rl.up && rl.helloOk); }
#else
// The relay controller drives the machines: without its answer nothing may be sold (controllerReady) and a running cycle's clock waits (jobsTick).
static bool controllerReady() { return rl.up && rl.helloOk; }
#endif

// A running cycle survives a power cut: remaining time is stored (NVS, once a minute) and resumed at boot.
#if KIOSK_DEMO
static void jobSave(int k, uint32_t now) {
  Preferences p;
  if (!p.begin("jobs", false)) return;
  char key[3] = { 'j', (char)('0' + k), 0 }, v[24];
  if (jobs[k].st == JS_RUN) snprintf(v, sizeof v, "%u,%lu", jobs[k].opt, (unsigned long)((jobs[k].durMs - jobElapsed(k, now)) / 1000));
  else v[0] = 0;
  if (p.getString(key, "") != String(v)) p.putString(key, v);
  p.end();
}
static void jobsRestore() {
  Preferences p;
  if (!p.begin("jobs", true)) return;
  for (int k = 0; k < 2; k++) {
    char key[3] = { 'j', (char)('0' + k), 0 };
    String v = p.getString(key, "");
    unsigned opt = 0; unsigned long rem = 0;
    if (sscanf(v.c_str(), "%u,%lu", &opt, &rem) == 2 && opt < svcN[k] && rem > 0 && rem < 8UL * 3600) {
      const Opt *o = &svcOpts[k][opt];
      jobs[k].opt = (uint8_t)opt;
      strlcpy(jobs[k].name, o->name, sizeof jobs[k].name);
      jobs[k].durMs = o->minutes * secPerMin() * 1000UL;
      if ((uint32_t)rem * 1000UL > jobs[k].durMs) rem = jobs[k].durMs / 1000;       // demo mode toggled meanwhile
      jobs[k].startMs = millis() - (jobs[k].durMs - (uint32_t)rem * 1000UL);
      jobs[k].st = JS_RUN;
      jobs[k].step = ST_RUN;                               // the machine was started before the restart: no button is pressed again
      Serial.printf("JOB %s resumed after restart, %lu s left\n", k ? "dry" : "wash", rem);
    }
  }
  p.end();
}

static void jobStart(int k, int opt) {
  if (jobs[k].st == JS_RUN) return;                        // already running: never restart a paid cycle
  if (opt < 0 || opt >= svcN[k]) opt = 0;
  jobs[k].opt = (uint8_t)opt;
  strlcpy(jobs[k].name, svcOpts[k][opt].name, sizeof jobs[k].name);
  jobs[k].startMs = millis();
  jobs[k].durMs = svcOpts[k][opt].minutes * secPerMin() * 1000UL;
  jobs[k].st = JS_RUN;
  jobs[k].step = ST_POWER;
  jobSave(k, millis());
  jobsApplyRelays();
  Serial.printf("JOB %s start: %s, %lu s\n", k ? "dry" : "wash", jobs[k].name, (unsigned long)(jobs[k].durMs / 1000));
}
#else
// What is stored of a running cycle: "2|seconds left|seconds in all|id of the START command|program name" (the name comes last).
static void jobSave(int k, uint32_t now) {
  Preferences p;
  if (!p.begin("jobs", false)) return;
  char key[3] = { 'j', (char)('0' + k), 0 }, v[96];
  cabort::jobEncode(v, sizeof v, jobs[k].st == JS_RUN, (unsigned long)((jobs[k].durMs - jobElapsed(k, now)) / 1000), (unsigned long)(jobs[k].durMs / 1000), jobs[k].cmdId, jobs[k].name);
  if (p.getString(key, "") != String(v)) p.putString(key, v);
  p.end();
}
static void jobsRestore() {
  Preferences p;
  if (!p.begin("jobs", true)) return;
  for (int k = 0; k < 2; k++) {
    char key[3] = { 'j', (char)('0' + k), 0 };
    String v = p.getString(key, "");
    unsigned long left = 0, total = 0;
    char id[40], name[24];
    if (!cabort::jobRestorable(v.c_str(), &left, &total, id, sizeof id, name, sizeof name)) continue;
    jobs[k].opt = 0;
    strlcpy(jobs[k].name, name, sizeof jobs[k].name);
    strlcpy(jobs[k].cmdId, id, sizeof jobs[k].cmdId);
    jobs[k].durMs = total * 1000UL;
    jobs[k].startMs = millis() - (jobs[k].durMs - left * 1000UL);
    jobs[k].st = JS_RUN;
    jobs[k].step = ST_RUN;                                 // the machine was started before the restart: no button is pressed again
    Serial.printf("JOB %s resumed after restart, %lu s left\n", k ? "dry" : "wash", left);
  }
  p.end();
}

// Begin a cycle: `minutes` of this program on machine k, started by the command `cmdId` ("" when no command did, e.g. the serial test keys).
static void jobBegin(int k, const char *name, uint32_t minutes, const char *cmdId) {
  if (jobs[k].st == JS_RUN) return;                        // already running: never restart a paid cycle
  jobPause[k] = jpause::State();
  pauseSave(k);
  jobs[k].opt = 0;
  strlcpy(jobs[k].name, name, sizeof jobs[k].name);
  strlcpy(jobs[k].cmdId, cmdId ? cmdId : "", sizeof jobs[k].cmdId);
  jobs[k].startMs = millis();
  jobs[k].durMs = minutes * 60UL * 1000UL;
  jobs[k].st = JS_RUN;
  jobs[k].step = ST_POWER;
  jobSave(k, millis());
  jobsApplyRelays();
  Serial.printf("JOB %s start: %s, %lu s\n", k ? "dry" : "wash", jobs[k].name, (unsigned long)(jobs[k].durMs / 1000));
}
static void jobStart(int k, int opt) {                      // a program of the list, without a command (the simulator and the serial test keys)
  if (opt < 0 || opt >= svcN[k]) opt = 0;
  if (svcN[k]) jobBegin(k, svcOpts[k][opt].name, svcOpts[k][opt].minutes, "");
}

// ---- the Nirmala backend: programs in, START commands in, answers out
static bool progsDirty = false;                              // the program lists changed: the service and program pages are drawn again
static void optsFromBackend() {
  for (int r = 0; r < 2; r++) {
    MapiProgram pr[MAPI_MAX_PROGRAMS];
    int n = 0;
    if (!mapiTakePrograms(r, pr, &n)) continue;
    Opt list[MAX_OPTS];
    memset(list, 0, sizeof list);
    if (n > MAX_OPTS) n = MAX_OPTS;
    for (int i = 0; i < n; i++) {
      strlcpy(list[i].name, pr[i].name, sizeof list[i].name);
      strlcpy(list[i].id, pr[i].id, sizeof list[i].id);
      list[i].amount = pr[i].price;
      list[i].minutes = pr[i].minutes;
    }
    optsSet(r, list, n);
    progsDirty = true;
    Serial.printf("PROGRAMS %s: %d from the backend\n", r ? "dry" : "wash", n);
  }
}

static void backendConfigure() {                             // the credentials come from the dashboard (web flasher); an empty server address means the production server
  const char *url = !strncmp(cfg.apiUrl, "https://", 8) ? cfg.apiUrl : "";
  MapiSettings s = { url, cfg.outletId, cfg.setCode, cfg.secretW, cfg.secretD, FW_VERSION };
  mapiConfigure(s);
}

// The START commands the kiosk has begun, newest last (kept over a restart): the server may deliver a command again when an answer was lost.
static char seenIds[8][40];
static uint8_t seenNext = 0;
static void seenSave() {
  char v[8 * 41 + 1];
  size_t o = 0;
  v[0] = 0;
  for (int i = 0; i < 8; i++) {
    const char *s = seenIds[(seenNext + i) % 8];
    if (!s[0]) continue;
    o += (size_t)snprintf(v + o, sizeof v - o, "%s%s", o ? "," : "", s);
  }
  Preferences p;
  if (!p.begin("jobs", false)) return;
  p.putString("ids", v);
  p.end();
}
static void seenLoad() {
  Preferences p;
  if (!p.begin("jobs", true)) return;
  String v = p.getString("ids", "");
  p.end();
  const char *s = v.c_str();
  memset(seenIds, 0, sizeof seenIds);
  uint8_t n = 0;
  while (*s && n < 8) {
    const char *c = strchr(s, ',');
    size_t len = c ? (size_t)(c - s) : strlen(s);
    if (len > 0 && len < sizeof seenIds[0]) { memcpy(seenIds[n], s, len); seenIds[n][len] = 0; n++; }
    s += len + (c ? 1 : 0);
  }
  seenNext = n % 8;
}
static bool seenHas(const char *id) {
  for (int i = 0; i < 8; i++) if (seenIds[i][0] && !strcmp(seenIds[i], id)) return true;
  return false;
}
static void seenAdd(const char *id) {
  strlcpy(seenIds[seenNext], id, sizeof seenIds[0]);
  seenNext = (uint8_t)((seenNext + 1) % 8);
  seenSave();
}

static uint32_t startHoldUntilMs = 0;                        // a paid cycle waits until the success page has shown its countdown
static char waitId[40];
static uint32_t waitSince = 0;
static bool waitMore(const char *id, uint32_t now, uint32_t limitMs) {      // true while a command that cannot run yet may go on waiting
  if (strcmp(waitId, id)) { strlcpy(waitId, id, sizeof waitId); waitSince = now; }
  return now - waitSince < limitMs;
}
static bool safeToken(const char *s) {
  if (!*s) return false;
  for (; *s; s++) if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '-' || *s == '_')) return false;
  return true;
}
static void backendReject(const MapiCmd &c, const char *why) {
  mapiAck(c.role, c.id, "rejected", why);
  Serial.printf("CMD %s for the %s refused: %s\n", c.type, c.role ? "dryer" : "washer", why);
}

static bool jobAbort(int k, cabort::Reason why);

// One command from the backend. true = dealt with (it is answered and leaves the queue); false = cannot run yet, ask again at the next tick.
// A START the customer has paid for is never refused for a reason that passes (the money is not refunded when the machine refuses): it waits.
static bool backendCommand(const MapiCmd &c, uint32_t now) {
  int k = c.role;
  bool paid = !strcmp(c.source, "kiosk_payment");
  if (!strcmp(c.type, "STOP")) {                             // end the cycle of this machine; idle machine or a STOP seen before: answer done, change nothing
    uint32_t epS = mapiEpoch();
    switch (cabort::stopPlan(jobs[k].st == JS_RUN, seenHas(c.id), c.expiresAt && epS && epS >= c.expiresAt)) {
      case cabort::SP_REJECT_EXPIRED: backendReject(c, "expired"); return true;
      case cabort::SP_ABORT: jobAbort(k, cabort::R_BACKEND_STOP); seenAdd(c.id); break;
      default: break;
    }
    mapiAck(k, c.id, "done", NULL);
    return true;
  }
  if (!strcmp(c.type, "PAUSE") || !strcmp(c.type, "RESUME")) {   // from the owner's / admin's dashboard
    if (!seenHas(c.id)) {                                        // delivered again: answer again, change nothing
      uint32_t epP = mapiEpoch();
      if (c.expiresAt && epP && epP >= c.expiresAt) { backendReject(c, "expired"); return true; }
      if (!jobPausable(k)) { backendReject(c, "not_running"); return true; }
      jobPause[k].want = c.type[0] == 'P';
      seenAdd(c.id);
    }
    mapiAck(k, c.id, "done", NULL);
    return true;
  }
  if (strcmp(c.type, "START")) { backendReject(c, "unsupported"); return true; }
  if (seenHas(c.id)) {                                       // delivered again: answer again, run nothing
    mapiAck(k, c.id, "started", NULL);
    if (!(jobs[k].st == JS_RUN && !strcmp(jobs[k].cmdId, c.id))) mapiAck(k, c.id, "done", NULL);
    return true;
  }
  uint32_t ep = mapiEpoch();
  if (c.expiresAt && ep && ep >= c.expiresAt) { backendReject(c, "expired"); return true; }
  uint32_t minutes = c.minutes;
  char name[24] = "";
  for (int i = 0; i < svcN[k]; i++)
    if (c.programId[0] && !strcmp(svcOpts[k][i].id, c.programId)) {
      strlcpy(name, svcOpts[k][i].name, sizeof name);
      if (!minutes) minutes = svcOpts[k][i].minutes;
    }
  if (!minutes) { if (waitMore(c.id, now, 60000UL)) return false; backendReject(c, "unknown_program"); return true; }     // the list may not be loaded yet
  if (minutes > 480) { backendReject(c, "invalid_minutes"); return true; }
  if (!name[0]) strlcpy(name, "Program", sizeof name);
  if (jobs[k].st == JS_RUN) { backendReject(c, "busy"); return true; }
  if (!controllerReady()) {
    if (waitMore(c.id, now, paid ? 1200000UL : 20000UL)) return false;
    backendReject(c, "machine_not_ready");
    return true;
  }
  if (paid && svc == k && (curScr == SC_PAY || (curScr == SC_SUCCESS && (int32_t)(startHoldUntilMs - now) > 0))) return false;      // the customer is at the page: the success page counts down first
  jobBegin(k, name, minutes, c.id);
  seenAdd(c.id);
  mapiAck(k, c.id, "started", NULL);
  char d[112];
  if (safeToken(c.programId)) snprintf(d, sizeof d, "{\"program_id\":\"%s\",\"minutes\":%lu}", c.programId, (unsigned long)minutes);
  else snprintf(d, sizeof d, "{\"minutes\":%lu}", (unsigned long)minutes);
  pwrAddStart(k, d, sizeof d, now);                       // the meter's instant reading, when there is a recent one
  mapiEvent(k, "cycle_started", c.id, d);
  return true;
}
static void backendPump(uint32_t now) {
  MapiCmd c;
  for (int guard = 0; guard < 4 && mapiNextCommand(&c); guard++) {
    if (!backendCommand(c, now)) break;
    mapiCommandDone(c.id);
  }
}
static void backendJobDone(int k) {                          // the cycle ran its time: tell the backend (the commands's answer, then the event)
  if (jobs[k].cmdId[0]) mapiAck(k, jobs[k].cmdId, "done", NULL);
  char d[112];
  snprintf(d, sizeof d, "{\"minutes\":%lu}", (unsigned long)(jobs[k].durMs / 60000UL));
  pwrAddEnd(k, d, sizeof d);
  mapiEvent(k, "cycle_done", jobs[k].cmdId, d);
}
// A cycle that ends without finishing (the "Akhiri siklus" button, the STOP command), with the power figures. The START command is not answered "done": the machine did not finish it.
static void backendJobAborted(int k, cabort::Reason why) {
  char d[112];
  snprintf(d, sizeof d, "{\"minutes\":%lu,\"reason\":\"%s\"}", (unsigned long)(jobs[k].durMs / 60000UL), cabort::reasonText(why));
  pwrAddEnd(k, d, sizeof d);
  mapiEvent(k, "cycle_aborted", jobs[k].cmdId, d);
}
static void backendBoot() {                                  // cycles that go on after a restart
  for (int k = 0; k < 2; k++) if (jobs[k].st == JS_RUN) mapiEvent(k, "power_restored", jobs[k].cmdId, NULL);
}
#endif

// End the running cycle of machine k now (the "Akhiri siklus" button, the STOP command). false = nothing was running.
// Reuses the end of a normal cycle on the kiosk side: the stored cycle goes (a restart must not bring it back), the direct relay pins are released, the screens go idle.
// It does NOT press the machine's power or play button and does not talk to the relay controller (offStage stays as it is): the kiosk cannot tell what state the machine is in,
// and a press on the power button of a machine that is already off would switch it ON. The admin is told to look at the machine.
static void showScreen(Scr id);
static bool jobAbort(int k, cabort::Reason why) {
  if (jobs[k].st != JS_RUN) return false;
  uint32_t now = millis();
  Serial.printf("CYCLE: abort %s reason=%s\n", k ? "dry" : "wash", cabort::reasonText(why));
#if !KIOSK_DEMO
  backendJobAborted(k, why);                                // before the job is cleared: it needs the id of the START command and the length
#endif
  jobs[k].st = JS_FREE;
  jobs[k].step = ST_POWER;
  jobs[k].cmdId[0] = 0;
  pwrEnd[k] = false;
  jobSave(k, now);                                          // not running: stores "", so the cycle is not resumed after a restart
  {
    Preferences p;                                          // make sure: read it back, remove the key if anything is left
    if (p.begin("jobs", false)) {
      char key[3] = { 'j', (char)('0' + k), 0 };
      if (p.getString(key, "").length()) { p.remove(key); Serial.println("CYCLE: stored cycle removed"); }
      p.end();
    }
  }
  jobsApplyRelays();
  if (k == 1) {                                             // the dryer does not stop by itself: press pause, then power
    offStage[k] = OFF_PAUSE;
    offGapAt[k] = 0;
    offFlagSave(k);
  }
  if (curScr == SC_RUN && svc == k) showScreen(SC_IDLE);
  return true;
}

// Runs from the 100 ms app timer, before any screen logic, so cycle timing never depends on the UI.
static void jobsTick(uint32_t now) {
  static uint32_t lastSave = 0;
  pwrTick(now);                                             // power figures and end-of-machine detection of the running cycles (never blocks)
  for (int k = 0; k < 2; k++) {
    if (jobs[k].st == JS_RUN && jobs[k].step != ST_RUN) {   // starting: the clock waits until the play button is pressed
      jobs[k].startMs = now;
      if (jobs[k].step == ST_POWER) {
        if (pulseTry(btnPower(k), now)) { jobs[k].step = ST_GAP; jobs[k].stepAt = now + POWER_TO_PLAY_MS; }
      } else if (jobs[k].step == ST_GAP) {
        if ((int32_t)(now - jobs[k].stepAt) >= 0) jobs[k].step = ST_PLAY;
      } else if (jobs[k].step == ST_PLAY) {
        if (pulseTry(btnPlay(k), now)) { jobs[k].step = ST_RUN; jobs[k].startMs = now; jobSave(k, now); Serial.printf("JOB %s running\n", k ? "dry" : "wash"); }
      }
    }
    if (jobPausable(k)) {
      if (jpause::tick(jobPause[k], now, jobs[k].startMs, [&] { return pulseTry(btnPlay(k), now); })) {
        pauseSave(k);
        jobSave(k, now);
        Serial.printf("JOB %s %s\n", k ? "dry" : "wash", jobPause[k].paused ? "paused by user" : "resumed");
      }
    } else if (jobs[k].st != JS_RUN && (jobPause[k].want || jobPause[k].paused)) {
      jobPause[k] = jpause::State();
      pauseSave(k);
    }
    // The washer ends only when its sensor on A2 says it stopped (owner's choice: its program time is not a limit). The dryer has no sensor.
    bool timeUp = (KIOSK_DEMO || k != 0) && jobElapsed(k, now) >= jobs[k].durMs;
    if (jobPausable(k) && !jobPause[k].paused && (timeUp || pwrEnd[k])) {
      jobs[k].st = JS_DONE;
      jobs[k].doneMs = now;
      // a machine that stopped by itself (pwrEnd) is only powered off: a press on play/pause could start it again.
      // The washer that its sensor saw stop is already off: the power button toggles, so a press would switch it on again.
      offStage[k] = (k == 0 && pwrEnd[0]) ? OFF_NONE : (jobs[k].durMs < PAUSE_BELOW_MS && !pwrEnd[k]) ? OFF_PAUSE : OFF_POWER;   // saved first: after a restart the buttons are still pressed, never forgotten
      offGapAt[k] = 0;
      offFlagSave(k);
#if !KIOSK_DEMO
      backendJobDone(k);
#endif
      jobSave(k, now);
      jobsApplyRelays();
      ledFlash(LC_GREEN, 5);
      Serial.printf("JOB %s finished\n", k ? "dry" : "wash");
      pwrEnd[k] = false;
    } else if (jobs[k].st == JS_DONE && now - jobs[k].doneMs > 1800000UL) {
      jobs[k].st = JS_FREE;                                 // nobody collected: free the slot after 30 min
    }
    if (offStage[k] != OFF_NONE && jobs[k].st != JS_RUN) {
      if (offStage[k] == OFF_PAUSE) {
        if (pulseTry(btnPlay(k), now)) { offStage[k] = OFF_POWER; offGapAt[k] = (now + PAUSE_TO_POWER_MS) | 1; offFlagSave(k); Serial.printf("JOB %s paused\n", k ? "dry" : "wash"); }
      } else if ((!offGapAt[k] || (int32_t)(now - offGapAt[k]) >= 0) && pulseTry(btnPower(k), now)) {
        offStage[k] = OFF_NONE; offFlagSave(k); Serial.printf("JOB %s powered off\n", k ? "dry" : "wash");
      }
    }
  }
  if (now - lastSave > 60000UL) { lastSave = now; for (int k = 0; k < 2; k++) if (jobs[k].st == JS_RUN && jobs[k].step == ST_RUN) jobSave(k, now); }
}

static uint32_t perfFlushUs = 0, perfWaitUs = 0, perfFlushPx = 0, perfHandlerUs = 0, perfHandlerMax = 0, perfLoops = 0;
static void dispFlush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p) {
  uint32_t w = area->x2 - area->x1 + 1;
  uint32_t h = area->y2 - area->y1 + 1;
  uint32_t t0 = micros();
  tft.dmaWait();                                    // previous strip finished
  perfWaitUs += micros() - t0;
  perfFlushPx += w * h;
  tft.setAddrWindow(area->x1, area->y1, w, h);       // the SPI transaction stays open (startWrite() once in setup): no per-strip begin/end
  tft.pushPixelsDMA((uint16_t *)&color_p->full, w * h);
  perfFlushUs += micros() - t0;
  lv_disp_flush_ready(drv);
}

// ---- performance counters (printed on Serial)
static uint32_t perfN = 0, perfT = 0, perfPx = 0;
static uint32_t monLast = 0;
static void monCb(lv_disp_drv_t *, uint32_t t, uint32_t px) {
  perfN++; perfT += t; perfPx += px;
  uint32_t now = millis();
  monLast = now;
}

// ---- GT911 minimal driver
static bool gtRead(uint16_t reg, uint8_t *b, uint8_t n) {
  Wire.beginTransmission(GT_ADDR);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((int)GT_ADDR, (int)n) != n) return false;
  for (uint8_t i = 0; i < n; i++) b[i] = Wire.read();
  return true;
}
static void gtClear() {
  Wire.beginTransmission(GT_ADDR);
  Wire.write(0x81); Wire.write(0x4E); Wire.write(0);
  Wire.endTransmission();
}
static void gtInit() {
  pinMode(GT_RST, OUTPUT);
  pinMode(GT_INT, OUTPUT);
  digitalWrite(GT_INT, LOW);
  digitalWrite(GT_RST, LOW);
  delay(10);
  digitalWrite(GT_RST, HIGH);
  delay(10);
  pinMode(GT_INT, INPUT);
  delay(60);
  Wire.begin(GT_SDA, GT_SCL);
  Wire.setClock(400000);
}
static void touchRead(lv_indev_drv_t *drv, lv_indev_data_t *data) {
  static int16_t lx = 0, ly = 0;
  static bool pressed = false;
  uint8_t st;
  if (gtRead(0x814E, &st, 1) && (st & 0x80)) {
    uint8_t n = st & 0x0F;
    if (n > 0) {
      uint8_t p[5];
      if (gtRead(0x814F, p, 5)) {
        int x = p[1] | (p[2] << 8);
        int y = p[3] | (p[4] << 8);
#if TOUCH_SWAP_XY
        { int t = x; x = y; y = t; }
#endif
#if TOUCH_INVERT_X
        x = SCREEN_W - 1 - x;
#endif
#if TOUCH_INVERT_Y
        y = SCREEN_H - 1 - y;
#endif
        lx = constrain(x, 0, SCREEN_W - 1);
        ly = constrain(y, 0, SCREEN_H - 1);
        pressed = true;
        lastActMs = millis();
      }
    } else {
      pressed = false;
    }
    gtClear();
  }
  data->point.x = lx;
  data->point.y = ly;
  data->state = pressed ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
}

// ============================== WIDGET HELPERS ==============================
static void noClick(lv_obj_t *o) {
  lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t *mkBox(lv_obj_t *p, int x, int y, int w, int h, lv_color_t c, int r) {
  lv_obj_t *o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, c, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, r, 0);
  if (g_light && !g_noStroke && w >= 28 && h >= 28) {                         // light theme: a stroke so cards and buttons stand out from the pale background
    uint16_t f = c.full;
    if (f == C_NAVY2.full || f == C_NAVY3.full || f == lv_color_white().full) {
      lv_obj_set_style_outline_width(o, 2, 0);
      lv_obj_set_style_outline_color(o, lv_color_hex(0x6FA3A8), 0);
    } else if (f == C_TEAL.full || f == C_BLUE.full || f == C_ORANGE.full || f == C_MINT.full) {
      lv_obj_set_style_outline_width(o, 2, 0);
      lv_obj_set_style_outline_color(o, lv_color_hex(0x0A2E3E), 0);
      lv_obj_set_style_outline_opa(o, LV_OPA_40, 0);
    }
  }
  noClick(o);
  return o;
}

static lv_obj_t *mkClickBox(lv_obj_t *p, int x, int y, int w, int h, lv_color_t c, int r,
                            lv_event_cb_t cb, void *ud) {
  lv_obj_t *o = mkBox(p, x, y, w, h, c, r);
  lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, ud);
  return o;
}

static lv_obj_t *mkLbl(lv_obj_t *p, const char *txt, const lv_font_t *f, lv_color_t c) {
  lv_obj_t *l = lv_label_create(p);
  lv_label_set_text(l, txt);
  lv_obj_set_style_text_font(l, f, 0);
  if (g_light) {                                                  // light theme: white text becomes dark ink, aqua / warm text gets a darker, readable shade
    if (c.full == lv_color_white().full) c = C_TXT;
    else if (c.full == C_TEAL.full) c = lv_color_hex(0x0B7C86);
    else if (c.full == C_ORANGE.full) c = lv_color_hex(0xA86F00);
  }
  lv_obj_set_style_text_color(l, c, 0);
  return l;
}

// horizontally centred (multi-line) label, width w, top y
static lv_obj_t *mkLblC(lv_obj_t *p, const char *txt, const lv_font_t *f, lv_color_t c, int y, int w = 300) {
  lv_obj_t *l = mkLbl(p, txt, f, c);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(l, w);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
  return l;
}

static lv_obj_t *mkScreen(lv_color_t bg) {
  lv_obj_t *s = lv_obj_create(NULL);
  lv_obj_remove_style_all(s);
  lv_obj_set_size(s, SCREEN_W, SCREEN_H);
  if (g_light) bg = bg.full == lv_color_hex(0x0A2E3E).full ? lv_color_hex(0xE4F5F4) : lv_color_hex(0xD3EEEC);
  lv_obj_set_style_bg_color(s, bg, 0);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
  lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  return s;
}

static lv_obj_t *mkPill(lv_obj_t *p, const char *txt, int x, int y, int w, int h, lv_color_t bg,
                        lv_color_t fg, const lv_font_t *f, lv_event_cb_t cb, void *ud) {
  lv_obj_t *b = mkClickBox(p, x, y, w, h, bg, h / 2, cb, ud);
  lv_obj_set_style_bg_opa(b, LV_OPA_80, LV_STATE_PRESSED);
  lv_obj_t *l = mkLbl(b, txt, f, fg);
  lv_obj_center(l);
  return b;
}

static void animStart(void *var, lv_anim_exec_xcb_t cb, int32_t s, int32_t e, uint32_t time,
                      uint32_t delay = 0, bool infinite = false, uint32_t playback = 0) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, var);
  lv_anim_set_exec_cb(&a, cb);
  lv_anim_set_values(&a, s, e);
  lv_anim_set_time(&a, time);
  lv_anim_set_delay(&a, delay);
  if (playback) lv_anim_set_playback_time(&a, playback);
  if (infinite) lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  lv_anim_start(&a);
}

static void bgOpaCb(void *v, int32_t x)   { lv_obj_set_style_bg_opa((lv_obj_t *)v, (lv_opa_t)x, 0); }
#if KIOSK_DEMO
static void textOpaCb(void *v, int32_t x) { lv_obj_set_style_text_opa((lv_obj_t *)v, (lv_opa_t)x, 0); }
#endif
static void transXCb(void *v, int32_t x)  { lv_obj_set_style_translate_x((lv_obj_t *)v, x, 0); }
static void posYCb(void *v, int32_t x)    { lv_obj_set_y((lv_obj_t *)v, x); }

// ---- per-build pools (two sets so the outgoing screen keeps valid data during a swap)
static int pool = 0;

// ---------- bubbles (screen background)
struct Bub { int16_t x, amp, ybot, rise, sz, lx, ly; uint8_t lastOp; };
// move only when the integer position really changed: every set_pos invalidates the old and the new area, and each area costs a full object-tree walk
static inline void movePos(lv_obj_t *o, Bub *b, int x, int y) { if (x != b->lx || y != b->ly) { b->lx = (int16_t)x; b->ly = (int16_t)y; lv_obj_set_pos(o, x, y); } }
// The decorations that move by themselves (rising bubbles, foam, heat bars, sparks, confetti, the shaking bell) are gone: they redraw
// the screen all the time, slowing touch and the backend down. What is left moves slowly and in one place (the wave, the tumbling clothes, one ripple).
#define addBubbles(...) ((void)0)
#define addFoam(...) ((void)0)
#define addHeat(...) ((void)0)
static Bub bubs[2][40];
static int nBubs = 0;
static uint32_t rndState = 12345;
static uint32_t rnd() { rndState = rndState * 1664525UL + 1013904223UL; return rndState >> 8; }



// ---------- waves: only a thin crest band is redrawn every frame (a static body below it), the surface is a two-harmonic sine
struct Wave { lv_obj_t *crest; lv_color_t col; int16_t w, amp, wl, bandH; int32_t phase; };
static Wave waves[2][8];
static int nWaves = 0;

static void waveDraw(lv_event_t *e) {
  lv_obj_t *o = lv_event_get_target(e);
  Wave *w = (Wave *)lv_obj_get_user_data(o);
  lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = w->col;
  d.bg_opa = LV_OPA_COVER;
  d.radius = 0;
  d.border_width = 0;
  const int colW = w->w > 200 ? 6 : 4;
  const int mid = a.y1 + 1 + w->amp;
  for (int x = 0; x < w->w; x += colW) {
    lv_area_t r = { (lv_coord_t)(a.x1 + x), 0, (lv_coord_t)(a.x1 + x + colW - 1), a.y2 };
    if (r.x2 < ctx->clip_area->x1 || r.x1 > ctx->clip_area->x2) continue;
    int d1 = (x * 360 / w->wl + w->phase * 360 / 1000) % 360;
    int d2 = (x * 360 * 3 / (w->wl * 2) + 360 - (w->phase * 2 * 360 / 1000) % 360) % 360;      // a slower, shorter ripple against the main swell
    int s = ((int)lv_trigo_sin((int16_t)d1) * 7 + (int)lv_trigo_sin((int16_t)d2) * 3) / 10;
    r.y1 = (lv_coord_t)(mid + ((s * w->amp) >> 15));
    lv_draw_rect(ctx, &d, &r);
  }
}

static void waveCb(void *var, int32_t v) {
  lv_obj_t *c = (lv_obj_t *)var;
  Wave *w = (Wave *)lv_obj_get_user_data(c);
  w->phase = v;
  lv_obj_invalidate(c);
}

static lv_obj_t *mkWave(lv_obj_t *p, int x, int baseY, int w, int bottomY, lv_color_t col, int d, int amp,
                        uint32_t period) {
  Wave *wv = &waves[pool][nWaves++ % 8];
  wv->col = col; wv->w = (int16_t)w; wv->amp = (int16_t)amp; wv->wl = (int16_t)(d * 3); wv->phase = 0;
  int bandH = 2 * amp + 3;
  int top = baseY - amp - 1;
  lv_obj_t *crest = mkBox(p, x, top, w, bandH, col, 0);
  lv_obj_set_style_bg_opa(crest, LV_OPA_TRANSP, 0);                          // drawn by waveDraw
  lv_obj_set_user_data(crest, wv);
  lv_obj_add_event_cb(crest, waveDraw, LV_EVENT_DRAW_MAIN, NULL);
  wv->crest = crest;
  if (bottomY > top + bandH) mkBox(p, x, top + bandH, w, bottomY - (top + bandH), col, 0);   // static body under the crest
  animStart(crest, waveCb, 0, 1000, period, 0, true);
  return crest;
}

// ---------- Nirmala brand: the drop-with-bloom mark and the "nirmala" wordmark (8-bit alpha images from tools/brand/gen_brand.py, recoloured)
static lv_obj_t *mkImg(lv_obj_t *p, const lv_img_dsc_t *d, int x, int y, lv_color_t col) {
  lv_obj_t *o = lv_img_create(p);
  lv_img_set_src(o, d);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_style_img_recolor(o, col, 0);
  lv_obj_set_style_img_recolor_opa(o, LV_OPA_COVER, 0);
  noClick(o);
  return o;
}
// header logo: mark + wordmark, left edge x, vertically centred in a 44 px bar
static void mkBrand(lv_obj_t *p, int x, int y = 8) {
  mkImg(p, &brand_mark_s, x, y + 6, g_light ? lv_color_hex(0x17697A) : C_TEAL);
  mkImg(p, &brand_word_s, x + 29, y + 11, C_TXT);
}

// ---------- washing-machine drum (glass porthole with tumbling clothes)
struct Drum { lv_obj_t *cl[4]; int cx, cy, R, w[4], h[4]; };
static Drum drums[2][4];
static int nDrums = 0;

static void tumbleCb(void *var, int32_t v) {
  lv_obj_t *g = (lv_obj_t *)var;
  Drum *d = (Drum *)lv_obj_get_user_data(g);
  for (int i = 0; i < 4; i++) {
    int a = (v * 360 / 1000 + i * 90) % 360;
    int r = (i & 1) ? d->R * 9 / 10 : d->R * 6 / 10;
    int x = d->cx + ((lv_trigo_cos((int16_t)a) * r) >> 15) - d->w[i] / 2;
    int y = d->cy + ((lv_trigo_sin((int16_t)a) * r) >> 15) - d->h[i] / 2;
    lv_obj_set_pos(d->cl[i], x, y);
  }
}

// frame circle (size) -> glass circle (size - 2*fw). Returns the glass.
static lv_obj_t *mkDrum(lv_obj_t *p, int x, int y, int size, int fw, lv_color_t frameCol, lv_color_t glassCol,
                        const uint32_t cloth[4], uint32_t period) {
  lv_obj_t *frame = mkBox(p, x, y, size, size, frameCol, LV_RADIUS_CIRCLE);
  int g = size - 2 * fw;
  lv_obj_t *glass = mkBox(frame, fw, fw, g, g, glassCol, LV_RADIUS_CIRCLE);
  lv_obj_set_style_clip_corner(glass, true, 0);
  return glass;
}

// add clothes to a glass; call after the water so they draw on top
static void addClothes(lv_obj_t *glass, int g, const uint32_t cloth[4], uint32_t period) {
  Drum *d = &drums[pool][nDrums++ % 4];
  d->cx = g / 2; d->cy = g / 2; d->R = g * 3 / 10;
  const int W[4] = { g * 34 / 100, g * 24 / 100, g * 36 / 100, g * 14 / 100 };
  const int H[4] = { g * 22 / 100, g * 17 / 100, g * 22 / 100, g * 22 / 100 };
  const int R[4] = { LV_RADIUS_CIRCLE, 6, LV_RADIUS_CIRCLE, 5 };
  for (int i = 0; i < 4; i++) {
    d->w[i] = W[i]; d->h[i] = H[i];
    d->cl[i] = mkBox(glass, 0, 0, W[i], H[i], lv_color_hex(cloth[i]), R[i]);
  }
  lv_obj_set_user_data(glass, d);
  animStart(glass, tumbleCb, 0, 1000, period, 0, true);
}

static const uint32_t CLOTH_WASH[4] = { 0xFFC857, 0x0A2E3E, 0x5CE0D4, 0xFFFFFF };
static const uint32_t CLOTH_DRY[4]  = { 0x5CE0D4, 0x0A2E3E, 0xFFC857, 0x5CE0D4 };

// rising foam / heat / spark helpers (all small objects)

static lv_obj_t *mkArc(lv_obj_t *p, int x, int y, int size, int width, lv_color_t track, lv_color_t ind) {
  lv_obj_t *a = lv_arc_create(p);
  lv_obj_set_size(a, size, size);
  lv_obj_set_pos(a, x, y);
  lv_arc_set_rotation(a, 270);
  lv_arc_set_bg_angles(a, 0, 360);
  lv_arc_set_range(a, 0, 1000);
  lv_arc_set_value(a, 0);
  lv_obj_remove_style(a, NULL, LV_PART_KNOB);
  lv_obj_clear_flag(a, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_pad_all(a, 0, 0);
  lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, LV_PART_MAIN);
  lv_obj_set_style_border_width(a, 0, LV_PART_MAIN);
  lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
  lv_obj_set_style_arc_color(a, track, LV_PART_MAIN);
  lv_obj_set_style_arc_width(a, width, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(a, ind, LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(a, true, LV_PART_INDICATOR);
  return a;
}

// ============================== NAVIGATION ==============================
static void showScreen(Scr id);
static void swapNow(Scr id, bool first);
static void evtTheme(lv_event_t *e);

static void evtGo(lv_event_t *e) { showScreen((Scr)(intptr_t)lv_event_get_user_data(e)); }

// The Wi-Fi sign at the top right of every page: four bars, as many lit as the signal is strong (RSSI), dim bars with a red slash when there is no connection.
static int wifiLevel = -1;                       // -1 no connection, 1..4 bars
static lv_obj_t *wfBar[4], *wfSlash;             // the sign of the page that is showing (NULL when the page has none)
static int wifiLevelNow() {
  if (WiFi.status() != WL_CONNECTED) return -1;
  int r = WiFi.RSSI();
  return r >= -55 ? 4 : r >= -65 ? 3 : r >= -75 ? 2 : 1;
}
static void wifiBarsPaint() {
  if (!wfBar[0]) return;
  lv_color_t on = g_light ? lv_color_hex(0x0B7C86) : C_TEAL, off = g_light ? lv_color_hex(0x9FC6C8) : lv_color_hex(0x2A6272);
  for (int i = 0; i < 4; i++) lv_obj_set_style_bg_color(wfBar[i], wifiLevel > i ? on : off, 0);
  if (wifiLevel < 0) lv_obj_clear_flag(wfSlash, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(wfSlash, LV_OBJ_FLAG_HIDDEN);
}
static lv_obj_t *mkWifi(lv_obj_t *scr, int x, int y) {          // x, y: top left of the 29 x 18 sign
  static const int H[4] = { 6, 10, 14, 18 };
  for (int i = 0; i < 4; i++) wfBar[i] = mkBox(scr, x + i * 7, y + 18 - H[i], 4, H[i], C_TEAL, 1);
  static lv_point_t pts[2] = { { 0, 19 }, { 29, 0 } };
  wfSlash = lv_line_create(scr);
  lv_line_set_points(wfSlash, pts, 2);
  lv_obj_set_style_line_width(wfSlash, 2, 0);
  lv_obj_set_style_line_color(wfSlash, lv_color_hex(0xFF6B6B), 0);
  lv_obj_set_style_line_rounded(wfSlash, true, 0);
  lv_obj_set_pos(wfSlash, x - 1, y);
  wifiBarsPaint();
  return wfSlash;
}
// the top right of a page: the Wi-Fi sign, and under it the kiosk's name (text may be NULL)
static void mkTopRight(lv_obj_t *scr, const char *text, int dx = -12) {
  mkWifi(scr, SCREEN_W + dx - 29, text ? 8 : 16);
  if (!text) return;
  lv_obj_t *r = mkLbl(scr, text, &f_nunito_14, C_LIGHT);
  lv_obj_align(r, LV_ALIGN_TOP_RIGHT, dx, 29);
}

static lv_obj_t *mkHeader(lv_obj_t *scr, Scr backTo, const char *right) {
  int x = 16;
  if (backTo != SC_COUNT) {
    lv_obj_t *b = mkClickBox(scr, 10, 6, 44, 44, C_NAVY3, 22, evtGo, (void *)(intptr_t)backTo);
    lv_obj_set_style_bg_color(b, C_NAVY2, LV_STATE_PRESSED);
    lv_obj_t *l = mkLbl(b, LV_SYMBOL_LEFT, &lv_font_montserrat_16, C_WHITE);
    lv_obj_center(l);
    x = 64;
  }
  mkBrand(scr, x);
  mkTopRight(scr, right);
  return NULL;
}

#if KIOSK_DEMO
#include "demo_membership.inc"      // the member question, phone check, sample code and member home
#endif
// ============================== SCREEN: IDLE ==============================
#include "nirmala_ui.h"
static void wifiIconUpdate() {                  // called every second, whatever page shows
  int lv = wifiLevelNow();
  if (lv == wifiLevel) return;
  wifiLevel = homeWifi = lv;
  wifiBarsPaint();
  if (curScr == SC_IDLE) homeInvalidate(0, 60);
}

static lv_obj_t *idleJob[2], *idleJobL[2];
static lv_obj_t *menuBack = NULL, *menuCard = NULL;
static void evtMenu(lv_event_t *) {
  if (!menuCard) return;
  bool open = lv_obj_has_flag(menuCard, LV_OBJ_FLAG_HIDDEN);
  if (open) { lv_obj_clear_flag(menuCard, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(menuBack, LV_OBJ_FLAG_HIDDEN); }
  else { lv_obj_add_flag(menuCard, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(menuBack, LV_OBJ_FLAG_HIDDEN); }
}

// language toggle (ID | EN), top right of the first page
static void evtTheme(lv_event_t *e) {
  (void)e;
  cfg.theme ^= 1;
  g_light = cfg.theme == 1;
  saveCfg();
  showScreen(curScr);                        // rebuild the page with the new palette
}
static void evtLang(lv_event_t *e) {
  uint8_t l = (uint8_t)(intptr_t)lv_event_get_user_data(e);
  if (l == cfg.lang) return;
  cfg.lang = l;
  g_lang = l;
  updateMachineName();
  saveCfg();
  showScreen(SC_IDLE);                       // rebuild the page in the new language
}
static void idleJobsUpdate(uint32_t now) {
  homeChips = jobs[0].st != JS_FREE || jobs[1].st != JS_FREE;
  for (int k = 0; k < 2; k++) {
    if (jobs[k].st == JS_FREE) { lv_obj_add_flag(idleJob[k], LV_OBJ_FLAG_HIDDEN); continue; }
    char t[32];
    if (jobs[k].st == JS_RUN) {
      int r = jobRemainSec(k, now);
      if (timed(k)) snprintf(t, sizeof t, "%s %02d:%02d", tr(k ? "Kering" : "Cuci"), r / 60, r % 60);
      else snprintf(t, sizeof t, "%s", tr("Cuci"));
    }
    else snprintf(t, sizeof t, "%s selesai", tr(k ? "Kering" : "Cuci"));
    lv_label_set_text(idleJobL[k], t);
    lv_obj_center(idleJobL[k]);
    lv_obj_clear_flag(idleJob[k], LV_OBJ_FLAG_HIDDEN);
  }
}
static void evtIdleJob(lv_event_t *e) {
  int k = (int)(intptr_t)lv_event_get_user_data(e);
  svc = k;
  showScreen(jobs[k].st == JS_RUN ? SC_RUN : SC_DONE);
}

static lv_obj_t *buildIdle() {
  lv_obj_t *s = mkScreen(C_NAVY);
  mkHome(s);                                                                         // the whole opening is drawn by one object (nirmala_ui.h)
  wifiLevel = homeWifi = wifiLevelNow();
  lv_obj_t *gear = mkClickBox(s, 262, 0, 58, 56, C_NAVY, 0, evtMenu, NULL);             // opens the menu: theme, language, information, settings
  lv_obj_set_style_bg_opa(gear, LV_OPA_TRANSP, 0);
  for (int k = 0; k < 2; k++) {                                                        // running machines: 404..434
    idleJob[k] = mkClickBox(s, 12 + k * 150, 404, 146, 30, k ? C_ORANGE : C_BLUE, 15, evtIdleJob, (void *)(intptr_t)k);
    idleJobL[k] = mkLbl(idleJob[k], "", &f_nunito_14, C_NAVY);
  }
  idleJobsUpdate(millis());

  // dropdown menu (hidden): a transparent backdrop closes it, the card holds the four actions
  menuBack = mkClickBox(s, 0, 0, SCREEN_W, SCREEN_H, C_NAVY, 0, evtMenu, NULL);
  lv_obj_set_style_bg_opa(menuBack, LV_OPA_TRANSP, 0);
  lv_obj_add_flag(menuBack, LV_OBJ_FLAG_HIDDEN);
  menuCard = mkBox(s, 140, 50, 168, 172, C_NAVY2, 16);
  lv_obj_set_style_border_width(menuCard, g_light ? 0 : 1, 0);
  lv_obj_set_style_border_color(menuCard, C_NAVY3, 0);
  lv_obj_add_flag(menuCard, LV_OBJ_FLAG_HIDDEN);
  struct Row { const char *txt; lv_event_cb_t cb; void *ud; };
  Row rows[4] = {
    { g_light ? "Mode gelap" : "Mode terang", evtTheme, NULL },
    { cfg.lang ? "Indonesia" : "English", evtLang, (void *)(intptr_t)(1 - cfg.lang) },
    { "Informasi", evtGo, (void *)(intptr_t)SC_ABOUT },
    { "Pengaturan", evtGo, (void *)(intptr_t)SC_PIN },
  };
  for (int k = 0; k < 4; k++) {
    lv_obj_t *r = mkClickBox(menuCard, 6, 6 + k * 40, 156, 38, C_NAVY2, 12, rows[k].cb, rows[k].ud);
    lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(r, C_NAVY3, LV_STATE_PRESSED);
    lv_obj_set_style_outline_width(r, 0, 0);
    lv_obj_t *ic = mkBox(r, 8, 6, 26, 26, C_NAVY3, LV_RADIUS_CIRCLE);                  // icon disc
    lv_obj_set_style_outline_width(ic, 0, 0);
    if (k == 0) {
      if (g_light) { mkBox(ic, 5, 5, 16, 16, C_MUTED, LV_RADIUS_CIRCLE); mkBox(ic, 10, 2, 14, 14, C_NAVY3, LV_RADIUS_CIRCLE); }
      else { mkBox(ic, 8, 8, 10, 10, C_ORANGE, LV_RADIUS_CIRCLE);
             for (int j = 0; j < 8; j++) { float a = j * 0.7854f; mkBox(ic, 12 + (int)(9 * cosf(a)), 12 + (int)(9 * sinf(a)), 2, 2, C_ORANGE, LV_RADIUS_CIRCLE); } }
    } else {
      lv_obj_t *g = k == 1 ? mkLbl(ic, cfg.lang ? "ID" : "EN", &f_nunito_14, C_TEAL)
                  : k == 2 ? mkLbl(ic, "i", &f_fredoka_20, C_TEAL)
                           : mkLbl(ic, LV_SYMBOL_SETTINGS, &lv_font_montserrat_14, C_LIGHT);
      lv_obj_center(g);
    }
    lv_obj_t *tl = mkLbl(r, rows[k].txt, &f_nunito_14, C_WHITE);
    lv_obj_set_pos(tl, 42, 9);
    lv_label_set_long_mode(tl, LV_LABEL_LONG_CLIP);
    lv_obj_set_size(tl, 112, 20);
  }

  return s;
}

// ============================== SCREEN: SERVICE ==============================
// Two big cards (wash, dry). Each one that has a cycle running or finished carries a badge with the countdown, so the
// customer can see both machines at a glance and start the other one while the first is still running.
static lv_obj_t *svcBadge[2], *svcStat[2], *svcTime[2], *svcBar[2], *svcDot[2], *svcCta[2];

static void svcBadgeUpdate(uint32_t now) {
  for (int k = 0; k < 2; k++) {
    if (!svcBadge[k]) continue;
    if (jobs[k].st == JS_FREE) { lv_obj_add_flag(svcBadge[k], LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(svcCta[k], LV_OBJ_FLAG_HIDDEN); continue; }
    lv_obj_add_flag(svcCta[k], LV_OBJ_FLAG_HIDDEN);
    bool run = jobs[k].st == JS_RUN;
    lv_obj_set_style_bg_color(svcBadge[k], run ? C_NAVY : C_MINT, 0);
    lv_obj_set_style_text_color(svcStat[k], run ? C_WHITE : C_NAVY, 0);
    lv_obj_set_style_text_color(svcTime[k], C_WHITE, 0);                              // set directly: the badge stays dark in the light theme too
    if (run) {
      int r = jobRemainSec(k, now);
      char t[12];
      snprintf(t, sizeof t, "%02d:%02d", r / 60, r % 60);
      lv_label_set_text(svcTime[k], timed(k) ? t : "");
      lv_label_set_text(svcStat[k], "Berjalan");
      lv_bar_set_value(svcBar[k], (int32_t)(jobElapsed(k, now) * 1000ULL / (jobs[k].durMs ? jobs[k].durMs : 1)), LV_ANIM_OFF);
      if (timed(k)) lv_obj_clear_flag(svcBar[k], LV_OBJ_FLAG_HIDDEN);
      else lv_obj_add_flag(svcBar[k], LV_OBJ_FLAG_HIDDEN);
      lv_obj_clear_flag(svcDot[k], LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_label_set_text(svcTime[k], "");
      lv_label_set_text(svcStat[k], "Selesai · ambil");
      lv_obj_add_flag(svcBar[k], LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(svcDot[k], LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_clear_flag(svcBadge[k], LV_OBJ_FLAG_HIDDEN);
  }
}

static void evtService(lv_event_t *e) {
  int k = (int)(intptr_t)lv_event_get_user_data(e);
  svc = k;
  pick = 0;
  if (jobs[k].st != JS_FREE) { showScreen(jobs[k].st == JS_RUN ? SC_RUN : SC_DONE); return; }   // machine in use: show its progress
#if KIOSK_DEMO
  showScreen(memberActive ? SC_CYCLE : SC_MASK);
#else
  showScreen(SC_CYCLE);
#endif
}

static lv_obj_t *buildService() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 6, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 26);
  mkHeader(s, SC_IDLE, machineName);

  for (int i = 0; i < 2; i++) {
    lv_color_t col = i ? C_ORANGE : C_BLUE;
    int y = 62 + i * 208, ch = 196;                                                  // 62..258 and 270..466
    lv_obj_t *card = mkClickBox(s, 15, y, 290, ch, col, 28, evtService, (void *)(intptr_t)i);
    lv_obj_set_style_bg_opa(card, LV_OPA_80, LV_STATE_PRESSED);
    int g = 100;
    lv_obj_t *glass = mkDrum(card, 14, 20, g + 8, 4, C_NAVY, i ? lv_color_hex(0xFFF4D6) : lv_color_hex(0xE3FAF7), NULL, 0);
    if (!i) mkWave(glass, 0, g * 56 / 100, g, g, C_BLUE, 26, 5, 1800);
    addClothes(glass, g, i ? CLOTH_DRY : CLOTH_WASH, i ? 4200 : 5200);
    if (i) {
      static const int xs[3] = { 28, 52, 76 };
      addHeat(card, 3, xs, 18, 16, C_WHITE);
    }
    lv_obj_t *nm = mkLbl(card, i ? "Keringkan" : "Cuci", i ? &f_fredoka_28 : &f_fredoka_36, C_NAVY);
    lv_obj_set_pos(nm, 138, i ? 30 : 24);
    uint32_t low = 0;
    for (int j = 0; j < svcN[i]; j++) if (!low || svcOpts[i][j].amount < low) low = svcOpts[i][j].amount;
    char rp[24], sub[48];
    if (svcN[i]) snprintf(sub, sizeof sub, tr("Mulai dari\n%s"), rpText(rp, sizeof rp, low));
    else strlcpy(sub, "Belum ada paket", sizeof sub);
    lv_obj_t *sb = mkLbl(card, sub, &f_nunito_16, C_NAVY);
    lv_obj_set_pos(sb, 138, 76);

    // free machine: an invitation along the bottom of the card; busy machine: the countdown badge in the same place
    svcCta[i] = mkBox(card, 14, ch - 14 - 40, 262, 40, C_NAVY, 20);
    lv_obj_set_style_bg_opa(svcCta[i], LV_OPA_20, 0);
    lv_obj_t *cl = mkLbl(svcCta[i], "Pilih paket", &f_fredoka_20, C_NAVY);
    lv_obj_center(cl);
    lv_obj_t *b = mkBox(card, 14, ch - 14 - 40, 262, 40, C_NAVY, 20);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE);
    svcBadge[i] = b;
    svcDot[i] = mkBox(b, 14, 14, 10, 10, col, LV_RADIUS_CIRCLE);
    animStart(svcDot[i], bgOpaCb, 70, 255, 600, 0, true, 600);
    svcStat[i] = mkLbl(b, "", &f_nunito_16, C_WHITE);
    lv_obj_set_pos(svcStat[i], 32, 9);
    svcTime[i] = mkLbl(b, "", &f_fredoka_20, C_WHITE);
    lv_obj_align(svcTime[i], LV_ALIGN_TOP_RIGHT, -16, 6);
    svcBar[i] = lv_bar_create(b);
    lv_obj_set_size(svcBar[i], 232, 4);
    lv_obj_set_pos(svcBar[i], 14, 32);
    lv_bar_set_range(svcBar[i], 0, 1000);
    lv_obj_set_style_bg_color(svcBar[i], C_NAVY3, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(svcBar[i], LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(svcBar[i], col, LV_PART_INDICATOR);
    lv_obj_set_style_radius(svcBar[i], 2, LV_PART_MAIN);
    lv_obj_set_style_radius(svcBar[i], 2, LV_PART_INDICATOR);
    noClick(svcBar[i]);
  }
  svcBadgeUpdate(millis());
  return s;
}

// ============================== SCREEN: CYCLE (service selection) ==============================
// The programs of the chosen machine, with their price and duration. Tapping one goes straight to the QRIS payment.
static lv_obj_t *cycCard[MAX_OPTS], *cycCap, *cycWarn;
#if KIOSK_DEMO
static int cycReady = -1;
#else
static int cycBlockNow = -1;
#endif

#if KIOSK_DEMO
// "Mesin belum siap" while the relay controller does not answer (not in demo mode): never take money for a machine that cannot start
#else
// What stops a package from being bought right now: 0 nothing, 1 the relay controller does not answer ("Mesin belum siap": never take money for a
// machine that cannot start), 2 the kiosk cannot take payments ("Pembayaran belum tersedia": never offer a payment that cannot be made).
static int cycBlock() { return !controllerReady() ? 1 : (!payReady(svc) ? 2 : 0); }
#endif
static void cycReadyRefresh() {
#if KIOSK_DEMO
  int r = controllerReady() ? 1 : 0;
  if (r == cycReady) return;
  cycReady = r;
  if (r) { lv_obj_clear_flag(cycCap, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(cycWarn, LV_OBJ_FLAG_HIDDEN); }
  else   { lv_obj_add_flag(cycCap, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(cycWarn, LV_OBJ_FLAG_HIDDEN); }
  for (int i = 0; i < svcN[svc]; i++) lv_obj_set_style_opa(cycCard[i], r ? LV_OPA_COVER : LV_OPA_40, 0);
#else
  int b = cycBlock();
  if (b == cycBlockNow) return;
  cycBlockNow = b;
  if (!b) { lv_obj_clear_flag(cycCap, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(cycWarn, LV_OBJ_FLAG_HIDDEN); }
  else {
    lv_label_set_text(cycWarn, b == 1 ? "Mesin belum siap" : "Pembayaran belum tersedia");
    lv_obj_add_flag(cycCap, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(cycWarn, LV_OBJ_FLAG_HIDDEN);
  }
  for (int i = 0; i < svcN[svc]; i++) lv_obj_set_style_opa(cycCard[i], b ? LV_OPA_40 : LV_OPA_COVER, 0);
#endif
}

#if !KIOSK_DEMO
static Opt payOpt;                               // the program the customer chose: a new backend config never changes a payment in progress
#endif
static void evtPick(lv_event_t *e) {
#if KIOSK_DEMO
  if (!controllerReady()) return;
  pick = (int)(intptr_t)lv_event_get_user_data(e);
#else
  if (cycBlock()) return;
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i < 0 || i >= svcN[svc]) return;
  pick = i;
  payOpt = svcOpts[svc][i];
#endif
  showScreen(SC_PAY);
}

static lv_obj_t *buildCycle() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 5, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 24);
  mkHeader(s, SC_SERVICE, machineName);
  lv_color_t ac = accentCol();

  mkLblC(s, svc ? "Pilih paket kering" : "Pilih paket cuci", &f_fredoka_28, C_WHITE, 56);        // 56..92
  cycCap = mkLblC(s, "Ketuk paket untuk bayar dengan QRIS", &f_nunito_14, C_LIGHT, 94);            // 94..114
  cycWarn = mkLblC(s, "Mesin belum siap", &f_nunito_14, lv_color_hex(0xFF8A7A), 94);
  lv_obj_add_flag(cycWarn, LV_OBJ_FLAG_HIDDEN);

  int n = svcN[svc] ? svcN[svc] : 1, gap = 10, top = 124, area = 470 - top;
  int h = (area - (n - 1) * gap) / n;
  if (h > 104) h = 104;
  bool big = h >= 96;
  for (int i = 0; i < svcN[svc]; i++) {
    const Opt *o = &svcOpts[svc][i];
    lv_obj_t *c = mkClickBox(s, 15, top + i * (h + gap), 290, h, C_NAVY2, 22, evtPick, (void *)(intptr_t)i);
    lv_obj_set_style_bg_color(c, C_NAVY3, LV_STATE_PRESSED);
    lv_obj_set_style_clip_corner(c, true, 0);
    cycCard[i] = c;
    mkBox(c, 0, 0, 7, h, ac, 0);                                                                   // accent stripe
    int top2 = (h - (big ? 70 : 54)) / 2;
    lv_obj_t *nm = mkLbl(c, o->name, big ? &f_fredoka_28 : &f_fredoka_20, C_WHITE);
    lv_obj_set_pos(nm, 22, top2);
    char mt[24], rp[24];
    lv_obj_t *du = mkLbl(c, timed(svc) ? minText(mt, sizeof mt, o->minutes) : "", big ? &f_nunito_16 : &f_nunito_14, C_LIGHT);
    lv_obj_set_pos(du, 22, h - top2 - (big ? 22 : 18));
    lv_obj_t *pr = mkLbl(c, rpText(rp, sizeof rp, o->amount), big ? &f_fredoka_28 : &f_fredoka_20, ac);
    lv_obj_align(pr, LV_ALIGN_BOTTOM_RIGHT, -16, -(top2 - (big ? 2 : 0)));
  }
#if KIOSK_DEMO
  cycReady = -1;
#else
  cycBlockNow = -1;
#endif
  cycReadyRefresh();
  return s;
}

// ============================== SCREEN: PAY (QRIS) ==============================
static uint32_t payStartMs = 0;
static int payLastSec = -1;
static lv_obj_t *payArc, *payTime;
#if !KIOSK_DEMO
static uint32_t payAmount = 0;                   // what the backend asked to be paid (the success page shows it again)
static bool payStarted = false;                  // the client has taken the order
static uint32_t payRev = 0, payBeginMs = 0, payFailAt = 0, payTotalS = 0;
static lv_obj_t *payQrObj, *payMsg, *payAmtLbl, *paySpin, *payRetry;
static void evtPayRetry(lv_event_t *);
#endif
#if KIOSK_DEMO

static void evtDemoPaid(lv_event_t *) { showScreen(SC_SUCCESS); }
#endif

static void orbitCb(void *var, int32_t v) {
  int16_t cx = 22, cy = 22, r = 24;
  lv_obj_set_pos((lv_obj_t *)var, cx + ((lv_trigo_cos((int16_t)v) * r) >> 15) - 4, cy + ((lv_trigo_sin((int16_t)v) * r) >> 15) - 4);
}

static lv_obj_t *buildPay() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 5, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 24);
  mkHeader(s, SC_CYCLE, machineName);

  char line[80], mt[24], rp[24];
#if KIOSK_DEMO
  const Opt *o = curOpt();
#else
  const Opt *o = &payOpt;
#endif
  if (timed(svc)) snprintf(line, sizeof line, tr(svc ? "Keringkan · %s · %s" : "Cuci · %s · %s"), tr(o->name), minText(mt, sizeof mt, o->minutes));
  else snprintf(line, sizeof line, "%s · %s", tr("Cuci"), tr(o->name));
  mkLblC(s, line, &f_nunito_14, C_LIGHT, 54);
#if KIOSK_DEMO
  mkLblC(s, rpText(rp, sizeof rp, o->amount), &f_fredoka_48, C_WHITE, 76);
#else
  payAmtLbl = mkLblC(s, rpText(rp, sizeof rp, o->amount), &f_fredoka_48, C_WHITE, 76);
#endif

  // white QRIS card
  lv_obj_t *card = mkBox(s, 56, 144, 208, 208, C_WHITE, 18);
  lv_obj_t *qr = lv_qrcode_create(card, QR_SIZE, C_NAVY, C_WHITE);
  lv_obj_center(qr);
#if KIOSK_DEMO
  lv_qrcode_update(qr, QRIS_PAYLOAD, strlen(QRIS_PAYLOAD));
#else
  payQrObj = qr;                                                       // drawn when the backend has made the code
  lv_obj_add_flag(qr, LV_OBJ_FLAG_HIDDEN);
  payMsg = mkLbl(card, "Membuat kode QR...", &f_nunito_16, C_NAVY);
  lv_label_set_long_mode(payMsg, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(payMsg, 176);
  lv_obj_set_style_text_align(payMsg, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(payMsg, LV_ALIGN_CENTER, 0, 36);
  paySpin = lv_spinner_create(card, 1000, 70);                          // the page never looks frozen while the code is made
  lv_obj_set_size(paySpin, 60, 60);
  lv_obj_align(paySpin, LV_ALIGN_CENTER, 0, -30);
  lv_obj_set_style_arc_width(paySpin, 6, LV_PART_MAIN);
  lv_obj_set_style_arc_width(paySpin, 6, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(paySpin, lv_color_hex(0xDDE6EA), LV_PART_MAIN);
  lv_obj_set_style_arc_color(paySpin, C_BLUE, LV_PART_INDICATOR);
  payRetry = mkPill(card, "Coba lagi", 34, 148, 140, 42, C_NAVY, C_WHITE, &f_fredoka_20, evtPayRetry, NULL);
  lv_obj_add_flag(payRetry, LV_OBJ_FLAG_HIDDEN);
#endif
  lv_obj_t *scan = mkBox(card, 8, 12, 192, 5, C_TEAL, 2);
  animStart(scan, posYCb, 10, 190, 1500, 0, true, 1500);

  // corner brackets (pulsing)
  const int cx[2] = { 50, 264 - 24 + 6 }, cy[2] = { 138, 352 - 24 + 6 };
  for (int ix = 0; ix < 2; ix++)
    for (int iy = 0; iy < 2; iy++) {
      lv_obj_t *h = mkBox(s, cx[ix] + (ix ? -6 : 0), cy[iy] + (iy ? 18 : 0), 30, 6, C_TEAL, 3);
      lv_obj_t *v = mkBox(s, cx[ix] + (ix ? 18 : 0), cy[iy] + (iy ? -6 : 0), 6, 30, C_TEAL, 3);
      animStart(h, bgOpaCb, 255, 110, 800, 0, true, 800);
      animStart(v, bgOpaCb, 255, 110, 800, 0, true, 800);
    }

  // waiting row
  lv_obj_t *wl = mkLbl(s, "Menunggu pembayaran", &f_nunito_16, C_WHITE);
  lv_obj_set_pos(wl, 60, 362);
  for (int i = 0; i < 3; i++) {
    lv_obj_t *d = mkBox(s, 250 + i * 13, 369, 8, 8, C_TEAL, LV_RADIUS_CIRCLE);
    animStart(d, bgOpaCb, 60, 255, 500, i * 200, true, 500);
  }

  // timer ring + hint
  lv_obj_t *ringBox = mkBox(s, 20, 392, 44, 44, C_NAVY, 0);
  lv_obj_set_style_bg_opa(ringBox, LV_OPA_TRANSP, 0);
  payArc = mkArc(ringBox, 0, 0, 44, 5, C_NAVY3, C_ORANGE);
  lv_arc_set_value(payArc, 1000);
  lv_obj_t *dotO = mkBox(ringBox, 18, 18, 8, 8, C_WHITE, LV_RADIUS_CIRCLE);
  animStart(dotO, orbitCb, 270, 630, 4000, 0, true);
  payTime = mkLbl(s, "5:00", &f_fredoka_28, C_WHITE);
  lv_obj_set_pos(payTime, 74, 396);
  lv_obj_t *hint = mkLbl(s, "Scan pakai e-wallet\natau m-banking", &f_nunito_14, C_LIGHT);
  lv_obj_set_pos(hint, 150, 396);
#if KIOSK_DEMO

  lv_obj_t *demoB = mkPill(s, "Demo: anggap sudah dibayar", 40, 442, 240, 34, C_NAVY, C_LIGHT, &f_nunito_14, evtDemoPaid, NULL);
  lv_obj_set_style_border_width(demoB, 2, 0);
  lv_obj_set_style_border_color(demoB, C_BLUE, 0);
#endif

  payStartMs = millis();
  payLastSec = -1;
#if !KIOSK_DEMO
  payStarted = false;
  payRev = 0xFFFFFFFFu;
  payBeginMs = payStartMs;
  payFailAt = 0;
  payTotalS = 0;
  payAmount = o->amount;
#endif
  return s;
}

#if !KIOSK_DEMO
// What the payment page does with the order, every 100 ms: start it, show the QR code the backend made, count down to its expiry, and go on when it is paid.
static const char *payErrText(uint8_t e) {
  switch (e) {
    case ME_BUSY:          return "Mesin sedang dipakai";
    case ME_RESERVED:      return "Mesin sedang dipesan";
    case ME_NOT_AVAILABLE: return "Paket tidak tersedia";
    case ME_GATEWAY:       return "Pembayaran sedang\ngangguan";
    case ME_AUTH:          return "Kiosk belum terdaftar";
    case ME_EXPIRED:       return "Waktu pembayaran habis";
    case ME_CANCELLED:     return "Pembayaran dibatalkan";
    case ME_OFFLINE:       return "Tidak ada koneksi\nke server";
    default:               return "Pembayaran gagal";
  }
}
// A message in the QR card: with the spinner while something is going on, in red (and with the "try again" button when retry) when it failed.
static void payShowMsg(const char *txt, bool bad, bool retry = false) {
  lv_label_set_text(payMsg, txt);
  lv_obj_set_style_text_color(payMsg, bad ? lv_color_hex(0xB3261E) : C_NAVY, 0);
  lv_obj_align(payMsg, LV_ALIGN_CENTER, 0, bad ? (retry ? -30 : 0) : 36);
  lv_obj_clear_flag(payMsg, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(payQrObj, LV_OBJ_FLAG_HIDDEN);
  if (bad) lv_obj_add_flag(paySpin, LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(paySpin, LV_OBJ_FLAG_HIDDEN);
  if (retry) lv_obj_clear_flag(payRetry, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(payRetry, LV_OBJ_FLAG_HIDDEN);
}
// Which failures are worth another try from the same page (a network or server hiccup, a machine reserved for a few minutes); the others (machine running, expired, cancelled,
// refused credentials, program switched off) end the page as before.
static bool payRetryable(uint8_t e) { return e == ME_OFFLINE || e == ME_FAILED || e == ME_GATEWAY || e == ME_RESERVED; }
static void payShowQr() { lv_obj_add_flag(paySpin, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(payRetry, LV_OBJ_FLAG_HIDDEN); }
static void evtPayRetry(lv_event_t *) {
  if (curScr != SC_PAY) return;
  Serial.println("PAY: customer pressed try again");
  mapiPayCancel();                                                     // a stuck order of the first try (the worker ends it) ...
  mapiPayForget();
  payStarted = false;                                                  // ... and payTick() takes a new one as soon as the client is free
  payFailAt = 0;
  payBeginMs = millis();
  payRev = 0xFFFFFFFFu;
  payShowMsg("Membuat kode QR...", false);
}
#define PAY_CREATE_MAX_MS  45000UL      // making the order should take seconds; after this the page offers "try again"
#define PAY_RETRY_PAGE_MS   45000UL      // a failed page with its button stays this long, then the kiosk goes back to the menu by itself
static bool payWaiting(int k) { return curScr == SC_PAY && svc == k && payStarted && !payFailAt; }
static void payTick(uint32_t now) {
  if (!payStarted) {                                                  // the order before may still be cancelling: start as soon as the client is free
    if (mapiPayStart(svc, pick, payOpt.id, payOpt.amount)) { payStarted = true; payBeginMs = now; payRev = 0xFFFFFFFFu; }
    else if (now - payBeginMs > 12000UL && !payFailAt) { payFailAt = now; payShowMsg("Gagal, coba lagi", true, true); ledFlash(LC_RED, 2); }
  }
  if (!payStarted) {
    if (payFailAt && now - payFailAt > PAY_RETRY_PAGE_MS) showScreen(SC_CYCLE);
    return;
  }
  MapiPay p;
  mapiPayGet(&p);
  if (p.state == MPAY_PAID) { showScreen(SC_SUCCESS); return; }
  if (p.rev != payRev) {
    payRev = p.rev;
    if (p.amount && p.amount != payAmount) {
      payAmount = p.amount;
      char rp[24];
      lv_label_set_text(payAmtLbl, rpText(rp, sizeof rp, payAmount));
    }
    if (p.state == MPAY_PENDING && p.qr[0]) {
      uint32_t tq = millis();
      lv_qrcode_update(payQrObj, p.qr, strlen(p.qr));
      lv_obj_clear_flag(payQrObj, LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_flag(payMsg, LV_OBJ_FLAG_HIDDEN);
      payShowQr();
      Serial.printf("PAY: QR drawn in %lu ms (heap free %u, blk %u)\n", (unsigned long)(millis() - tq), (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
    } else if (p.state == MPAY_FAILED) {
      payFailAt = now;
      payShowMsg(payRetryable(p.err) ? "Gagal, coba lagi" : payErrText(p.err), true, payRetryable(p.err));
      Serial.printf("PAY: failed, error %d after %lu ms\n", (int)p.err, (unsigned long)(now - payBeginMs));
      ledFlash(LC_RED, 2);
    } else if (p.state != MPAY_PENDING) {
      payShowMsg("Membuat kode QR...", false);
    }
  }
  if (p.state == MPAY_CREATING && now - payBeginMs > PAY_CREATE_MAX_MS && !payFailAt) {      // the worker ends a call after about 20 s; this is the page's own last word
    mapiPayCancel();
    payFailAt = now;
    payShowMsg("Gagal, coba lagi", true, true);
    ledFlash(LC_RED, 2);
  }
  if (payFailAt && now - payFailAt > (payRetryable(p.err) || p.state == MPAY_CREATING ? PAY_RETRY_PAGE_MS : 3500UL) && (p.state == MPAY_FAILED || p.state == MPAY_CREATING)) {
    bool expired = p.err == ME_EXPIRED;
    mapiPayForget();
    showScreen(expired ? SC_IDLE : SC_CYCLE);
    return;
  }
  // the time left: the backend's own expiry when it is known, else the payment timeout from the moment the page opened
  uint32_t ep = mapiEpoch();
  int left = p.state == MPAY_PENDING && p.expiresAt && ep ? (int)(int32_t)(p.expiresAt - ep) : (int)mapiPayTimeoutS() - (int)((now - payBeginMs) / 1000UL);
  if (left < 0) left = 0;
  if (!payTotalS || (uint32_t)left > payTotalS) payTotalS = left ? (uint32_t)left : 1;
  if (left != payLastSec) {
    payLastSec = left;
    char tb[8];
    snprintf(tb, sizeof tb, "%d:%02d", left / 60, left % 60);
    lv_label_set_text(payTime, tb);
    lv_arc_set_value(payArc, (int16_t)((uint32_t)left * 1000UL / payTotalS));
  }
  if (p.state != MPAY_FAILED && now - payBeginMs > (payTotalS + 30UL) * 1000UL) {      // the backend never said it ended: leave
    mapiPayCancel();
    ledFlash(LC_RED, 3);
    showScreen(SC_IDLE);
  }
}
#endif

// ============================== SCREEN: SUCCESS ==============================

static void rippleCb(void *var, int32_t v) {   // v 0..100 -> ring size
  lv_obj_t *o = (lv_obj_t *)var;
  int sz = 130 + v * 60 / 100;
  lv_obj_set_size(o, sz, sz);
  lv_obj_set_pos(o, 160 - sz / 2, 150 - sz / 2);
  lv_obj_set_style_border_opa(o, (lv_opa_t)(220 - v * 2), 0);
}

static void goRun() { jobStart(svc, pick); showScreen(SC_RUN); }    // start the chosen program, then show its progress (the presentation's "paid" button, the serial test keys)
static lv_obj_t *sucCount, *sucBar;
static int sucLast = -1;
static void sucBarCb(void *v, int32_t x) { lv_bar_set_value((lv_obj_t *)v, x, LV_ANIM_OFF); }
// the page shows for SUCCESS_AUTO_MS, then the cycle starts by itself
static void sucTick(uint32_t now) {
  uint32_t el = now - payStartMs;
  int left = el >= SUCCESS_AUTO_MS ? 0 : (int)((SUCCESS_AUTO_MS - el + 999) / 1000);
  if (left == sucLast) return;
  sucLast = left;
  char t[48];
#if !KIOSK_DEMO
  if (!left && jobs[svc].st != JS_RUN) { lv_label_set_text(sucCount, "Menyiapkan mesin..."); return; }      // the START command is on its way
#endif
  snprintf(t, sizeof t, tr(svc ? "Pengeringan dimulai dalam %d detik" : "Pencucian dimulai dalam %d detik"), left);
  lv_label_set_text(sucCount, t);
}

static lv_obj_t *buildSuccess() {
  lv_obj_t *s = mkScreen(lv_color_hex(0x0E4A52));
  addBubbles(s, 7, lv_color_hex(0x3BDB7F), 5, 290, 480, 470, 4500, 8000, 10, 28);
  mkBrand(s, 16);
  mkTopRight(s, machineName, -14);

  lv_obj_t *ring = mkBox(s, 0, 0, 130, 130, C_WHITE, LV_RADIUS_CIRCLE);
  lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(ring, 4, 0);
  lv_obj_set_style_border_color(ring, C_MINT, 0);
  animStart(ring, rippleCb, 0, 100, 2200, 0, true);


  lv_obj_t *circ = mkBox(s, 100, 90, 120, 120, C_MINT, LV_RADIUS_CIRCLE);
  static const lv_point_t chk[3] = { {35, 62}, {53, 80}, {86, 43} };
  lv_obj_t *ln = lv_line_create(circ);
  lv_line_set_points(ln, chk, 3);
  lv_obj_set_style_line_width(ln, 11, 0);
  lv_obj_set_style_line_color(ln, C_NAVY, 0);
  lv_obj_set_style_line_rounded(ln, true, 0);
  noClick(ln);

  mkLblC(s, "Pembayaran\nberhasil!", &f_fredoka_28, C_WHITE, 250);
  char t[64];
  char rp[24];
#if KIOSK_DEMO
  uint32_t shown = curOpt()->amount;
#else
  uint32_t shown = payAmount;
#endif
  snprintf(t, sizeof t, tr("%s diterima.\nPastikan pintu mesin tertutup rapat."), rpText(rp, sizeof rp, shown));
  mkLblC(s, t, &f_nunito_16, C_LIGHT, 328);
  sucBar = lv_bar_create(s);                                                          // fills over the 5 s before the machine starts
  lv_obj_set_size(sucBar, 220, 8);
  lv_obj_set_pos(sucBar, 50, 412);
  lv_bar_set_range(sucBar, 0, 1000);
  lv_obj_set_style_bg_color(sucBar, lv_color_hex(0x1D6B66), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(sucBar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(sucBar, C_MINT, LV_PART_INDICATOR);
  lv_obj_set_style_radius(sucBar, 4, LV_PART_MAIN);
  lv_obj_set_style_radius(sucBar, 4, LV_PART_INDICATOR);
  noClick(sucBar);
  animStart(sucBar, sucBarCb, 0, 1000, SUCCESS_AUTO_MS);
  sucCount = mkLblC(s, "", &f_nunito_16, C_WHITE, 432);
  sucLast = -1;
  payStartMs = millis();
#if !KIOSK_DEMO
  startHoldUntilMs = payStartMs + SUCCESS_AUTO_MS;
#endif
  sucTick(payStartMs);
  return s;
}

// ============================== SCREEN: RUN (wash / dry) ==============================
static int runLastSec = -1;
static lv_obj_t *runArc, *runTimeLbl, *runStateLbl, *runPauseLbl;
static bool pinPause = false;                 // PIN pad opened to pause / resume the cycle
static uint32_t pinUnlockedUntil = 0;         // a right PIN is good for 5 minutes: whoever has just signed in is not asked again
static void pauseToggle() { if (jobPausable(svc)) jobPause[svc].want = !jobPause[svc].paused; }
static void evtPause(lv_event_t *) {
  if (pinUnlockedUntil && (int32_t)(pinUnlockedUntil - millis()) > 0) { pauseToggle(); return; }
  pinPause = true;
  showScreen(SC_PIN);
}

#if KIOSK_DEMO
static void evtSkip(lv_event_t *) { if (jobs[svc].st == JS_RUN) jobs[svc].startMs = millis() - jobs[svc].durMs; }

#endif
static lv_obj_t *buildRun() {
  bool dry = svc == 1;
  lv_color_t ac = accentCol();
  lv_obj_t *s = mkScreen(dry ? lv_color_hex(0x2A3B38) : C_NAVY);
  addBubbles(s, 5, dry ? lv_color_hex(0xFFC857) : lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 24);
  mkHeader(s, SC_SERVICE, machineName);                                                  // back to the service page: the other machine can be started meanwhile

  runArc = mkArc(s, 40, 64, 240, 10, C_NAVY3, ac);
  lv_obj_set_style_arc_color(runArc, ac, LV_PART_INDICATOR);

  int g = 196;
  lv_obj_t *glass = mkDrum(s, 58, 82, g + 12, 6, C_NAVY2, dry ? lv_color_hex(0xFFF4D6) : lv_color_hex(0xE3FAF7), NULL, 0);
  if (!dry) {
    mkWave(glass, 0, g * 52 / 100, g, g, C_BLUE, 44, 8, 2200);
  } else {
    static const int xs[4] = { 12, 24, 288, 300 };    // heat bars rise beside the drum, not over it
    addHeat(s, 4, xs, 242, 90, lv_color_hex(0xFFE08F));
  }
  addClothes(glass, g, dry ? CLOTH_DRY : CLOTH_WASH, dry ? 5000 : 3400);
  if (!dry) addFoam(glass, 4, 40, g - 40, g - 10, 110);

  lv_obj_t *left = mkLblC(s, "Sisa waktu", &f_nunito_14, C_LIGHT, 314);
  runTimeLbl = mkLblC(s, "00:00", &f_fredoka_64, C_WHITE, 330);
  if (!timed(svc)) {
    lv_obj_add_flag(left, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(runTimeLbl, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(runArc, LV_OBJ_FLAG_HIDDEN);
  }
  runStateLbl = mkLblC(s, dry ? "Mengeringkan" : "Mencuci", &f_fredoka_28, dry ? C_ORANGE : C_TEAL, 404);      // what is going on now
#if KIOSK_DEMO

  lv_obj_t *skip = mkPill(s, "Demo: lompat ke selesai", 50, 440, 220, 34, dry ? lv_color_hex(0x2A3B38) : C_NAVY, C_LIGHT, &f_nunito_14, evtSkip, NULL);
  lv_obj_set_style_border_width(skip, 2, 0);
  lv_obj_set_style_border_color(skip, ac, 0);
#endif

#if !KIOSK_DEMO
  lv_obj_t *pb = mkPill(s, "Jeda", 85, 440, 150, 36, C_NAVY3, C_WHITE, &f_fredoka_20, evtPause, NULL);
  runPauseLbl = lv_obj_get_child(pb, 0);
#endif

  runLastSec = -1;
  return s;
}

static void runTick(uint32_t now) {
  if (jobs[svc].st != JS_RUN) { showScreen(SC_DONE); return; }     // the job engine already switched the relays off
  uint32_t runDurMs = jobs[svc].durMs, el = jobElapsed(svc, now);
#if !KIOSK_DEMO
  static int lastPaused = -1;
  if (runLastSec < 0) lastPaused = -1;                               // a new page: write the labels again
  if (lastPaused != (int)jobPause[svc].paused) {
    lastPaused = jobPause[svc].paused;
    lv_label_set_text(runStateLbl, tr(lastPaused ? "Dijeda" : (svc == 1 ? "Mengeringkan" : "Mencuci")));
    lv_label_set_text(runPauseLbl, tr(lastPaused ? "Lanjutkan" : "Jeda"));
  }
#endif
  int remain = jobRemainSec(svc, now);
  if (remain != runLastSec) {
    runLastSec = remain;
    char tb[12];
    snprintf(tb, sizeof tb, "%02d:%02d", remain / 60, remain % 60);
    lv_label_set_text(runTimeLbl, tb);
    lv_arc_set_value(runArc, (int16_t)((el * 1000ULL) / runDurMs));
  }
}

// ============================== SCREEN: DONE ==============================
static uint32_t doneStartMs = 0;

static void doneRippleCb(void *var, int32_t v) {
  lv_obj_t *o = (lv_obj_t *)var;
  int sz = 116 + v * 60 / 100;
  lv_obj_set_size(o, sz, sz);
  lv_obj_set_pos(o, 160 - sz / 2, 128 - sz / 2);
  lv_obj_set_style_border_opa(o, (lv_opa_t)(220 - v * 2), 0);
}
static void evtDrySvc(lv_event_t *) {
  svc = 1; pick = 0;
  showScreen(jobs[1].st == JS_RUN ? SC_RUN : SC_CYCLE);
}

static lv_obj_t *buildDone() {
  if (jobs[svc].st == JS_DONE) jobs[svc].st = JS_FREE;           // customer is at the machine: collected
  lv_obj_t *s = mkScreen(lv_color_hex(0x0E4A52));
  addBubbles(s, 8, lv_color_hex(0x3BDB7F), 5, 290, 480, 470, 4500, 8000, 10, 30);
  mkBrand(s, 16);
  mkTopRight(s, machineName, -14);

  lv_obj_t *ring = mkBox(s, 0, 0, 116, 116, C_WHITE, LV_RADIUS_CIRCLE);
  lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(ring, 4, 0);
  lv_obj_set_style_border_color(ring, C_MINT, 0);
  animStart(ring, doneRippleCb, 0, 100, 1600, 0, true);

  lv_obj_t *circ = mkBox(s, 100, 68, 120, 120, C_MINT, LV_RADIUS_CIRCLE);
  lv_obj_t *bell = mkLbl(circ, LV_SYMBOL_BELL, &lv_font_montserrat_48, C_NAVY);
  lv_obj_center(bell);

  mkLblC(s, "Cucian sudah\nbersih!", &f_fredoka_28, C_WHITE, 224);
  mkLblC(s, "Ambil semua pakaian dan cek\nkantong sebelum pergi.", &f_nunito_16, C_LIGHT, 300);

  if (svc == 0) {
    mkPill(s, "Lanjut keringkan", 30, 360, 260, 56, C_ORANGE, C_NAVY, &f_fredoka_20, evtDrySvc, NULL);
    mkPill(s, "Selesai", 30, 424, 260, 44, C_MINT, C_NAVY, &f_fredoka_20, evtGo, (void *)(intptr_t)SC_IDLE);
  } else {
    mkPill(s, "Selesai", 30, 380, 260, 60, C_MINT, C_NAVY, &f_fredoka_20, evtGo, (void *)(intptr_t)SC_IDLE);
  }
  doneStartMs = millis();
  return s;
}

// ============================== SCREEN: PIN (admin lock) ==============================
static bool pinReveal = false;                 // PIN pad opened to reveal sensitive info
static uint32_t infoRevealUntil = 0;          // sensitive info visible until this time (ms)
static bool infoRevealed() { return infoRevealUntil && millis() < infoRevealUntil; }
static char pinBuf[8];
static int pinLen = 0;
static lv_obj_t *pinDots[6], *pinMsg;

static int pinTarget() { return 6; }

static void pinUpdateDots() {
  int n = pinTarget();
  for (int i = 0; i < 6; i++) {
    if (i >= n) lv_obj_add_flag(pinDots[i], LV_OBJ_FLAG_HIDDEN);
    else lv_obj_set_style_bg_color(pinDots[i], i < pinLen ? C_TEAL : C_NAVY3, 0);
  }
}

static void evtPinKey(lv_event_t *e) {
  int k = (int)(intptr_t)lv_event_get_user_data(e);   // 0-9 digit, 10 clear, 11 backspace
  int n = pinTarget();
  if (k == 10) { pinLen = 0; pinBuf[0] = 0; }
  else if (k == 11) { if (pinLen) pinBuf[--pinLen] = 0; }
  else if (pinLen < n) { pinBuf[pinLen++] = '0' + k; pinBuf[pinLen] = 0; }
  lv_label_set_text(pinMsg, "");
  pinUpdateDots();
  if (pinLen == n) {
    if (strcmp(pinBuf, cfg.pin) == 0) {
      pinUnlockedUntil = (millis() + 300000UL) | 1;
      if (pinPause) { pauseToggle(); showScreen(SC_RUN); return; }
      if (pinReveal) infoRevealUntil = millis() + 30000;
      showScreen(pinReveal ? SC_INFO : SC_SETTINGS);
    } else {
      lv_label_set_text(pinMsg, "PIN salah, coba lagi");
      ledFlash(LC_RED, 2);
      pinLen = 0; pinBuf[0] = 0;
      pinUpdateDots();
    }
  }
}

// the 3 x 4 digit pad (codes: 0-9 digit, 10 clear, 11 backspace), shared by the PIN page and the number editor
static void mkNumPad(lv_obj_t *s, int y0, lv_event_cb_t cb) {
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 3; c++) {
      int code = (r < 3) ? r * 3 + c + 1 : (c == 0 ? 10 : (c == 1 ? 0 : 11));
      lv_obj_t *b = mkClickBox(s, 20 + c * 98, y0 + r * 62, 84, 54, C_NAVY2, 16, cb, (void *)(intptr_t)code);
      lv_obj_set_style_bg_color(b, C_NAVY3, LV_STATE_PRESSED);
      lv_obj_t *l;
      if (code == 10) l = mkLbl(b, "C", &f_fredoka_20, C_LIGHT);
      else if (code == 11) l = mkLbl(b, LV_SYMBOL_BACKSPACE, &lv_font_montserrat_20, C_LIGHT);
      else { char t[2] = { (char)('0' + code), 0 }; l = mkLbl(b, t, &f_fredoka_28, C_WHITE); }
      lv_obj_center(l);
    }
}

static lv_obj_t *buildPin() {
  lv_obj_t *s = mkScreen(C_NAVY);
  mkHeader(s, pinPause ? SC_RUN : (pinReveal ? SC_INFO : SC_IDLE), NULL);
  mkLblC(s, "PIN admin", &f_fredoka_28, C_WHITE, 60);                                  // 60..95
  mkLblC(s, pinPause ? "Masukkan PIN untuk\nmenjeda mesin" : pinReveal ? "Masukkan PIN untuk menampilkan\ndata sensitif" : "Masukkan PIN untuk membuka\npengaturan",
         &f_nunito_14, C_LIGHT, 100, 280);                                             // 100..140
  int n = pinTarget();
  int x0 = (SCREEN_W - (n * 16 + (n - 1) * 14)) / 2;
  for (int i = 0; i < 6; i++) pinDots[i] = mkBox(s, x0 + i * 30, 152, 16, 16, C_NAVY3, LV_RADIUS_CIRCLE);
  pinMsg = mkLblC(s, "", &f_nunito_16, lv_color_hex(0xFF6B6B), 176, 280);              // 176..199
  mkNumPad(s, 204, evtPinKey);                                                        // ends y 444
  pinLen = 0; pinBuf[0] = 0;
  pinUpdateDots();
  return s;
}

// ============================== SCREEN: TEXT EDIT (generic) ==============================
struct EditCtx {
  const char *title, *hint;
  char *target;
  size_t cap;
  bool number, secret;
  uint8_t minLen;
  Scr ret;
  void (*onSave)();
};
static EditCtx ed;
static lv_obj_t *edTa, *edKb, *edHint, *edCount, *edEyeLbl;
static bool edShowingErr = false;

static void openEdit(const char *title, const char *hint, char *target, size_t cap, bool number, bool secret,
                     uint8_t minLen, Scr ret, void (*onSave)()) {
  ed.title = title; ed.hint = hint; ed.target = target; ed.cap = cap; ed.number = number;
  ed.secret = secret; ed.minLen = minLen; ed.ret = ret; ed.onSave = onSave;
  showScreen(SC_EDIT);
}

// ---- on-screen keyboard: taller keys, a permanent digit row, popover of the pressed key, one-shot capitals, symbols page for passwords
// 40 width units per row. Spacers are hidden keys. Letters carry POPOVER (not the digit row: that would reserve an extra row).
#define KB_FN   (LV_BTNMATRIX_CTRL_NO_REPEAT | LV_BTNMATRIX_CTRL_CLICK_TRIG)
#define KB_POP  LV_BTNMATRIX_CTRL_POPOVER
#define KB_HID  LV_BTNMATRIX_CTRL_HIDDEN
static const char *KB_LC[] = {
  "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
  "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
  " ", "a", "s", "d", "f", "g", "h", "j", "k", "l", " ", "\n",
  "ABC", "z", "x", "c", "v", "b", "n", "m", LV_SYMBOL_BACKSPACE, "\n",
  "1#", ".", "@", " ", "-", "_", LV_SYMBOL_OK, ""
};
static const char *KB_UC[] = {
  "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
  "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
  " ", "A", "S", "D", "F", "G", "H", "J", "K", "L", " ", "\n",
  "abc", "Z", "X", "C", "V", "B", "N", "M", LV_SYMBOL_BACKSPACE, "\n",
  "1#", ".", "@", " ", "-", "_", LV_SYMBOL_OK, ""
};
static const char *KB_SP[] = {
  "!", "@", "#", "$", "%", "^", "&", "*", "(", ")", "\n",
  "-", "_", "=", "+", "/", "\\", ":", ";", "\"", "'", "\n",
  "[", "]", "{", "}", "<", ">", "|", "~", "?", "`", "\n",
  "abc", ".", ",", " ", LV_SYMBOL_BACKSPACE, LV_SYMBOL_OK, ""
};
#define K4 4
#define KP (KB_POP | 4)
static const lv_btnmatrix_ctrl_t KB_CTRL_LC[] = {
  K4, K4, K4, K4, K4, K4, K4, K4, K4, K4,
  KP, KP, KP, KP, KP, KP, KP, KP, KP, KP,
  KB_HID | 2, KP, KP, KP, KP, KP, KP, KP, KP, KP, KB_HID | 2,
  KB_FN | 6, KP, KP, KP, KP, KP, KP, KP, 6,
  KB_FN | 6, KP, KP, 12, KP, KP, KB_FN | 6
};
static const lv_btnmatrix_ctrl_t KB_CTRL_SP[] = {
  KP, KP, KP, KP, KP, KP, KP, KP, KP, KP,
  KP, KP, KP, KP, KP, KP, KP, KP, KP, KP,
  KP, KP, KP, KP, KP, KP, KP, KP, KP, KP,
  KB_FN | 6, KP, KP, 12, 6, KB_FN | 8
};

static void edSave() {
  const char *t = lv_textarea_get_text(edTa);
  if (ed.secret && !t[0]) { showScreen(ed.ret); return; }      // empty secret = keep the old value
  if (strlen(t) < ed.minLen) {
    char m[40];
    snprintf(m, sizeof m, tr("Minimal %u karakter"), (unsigned)ed.minLen);
    lv_label_set_text(edHint, m);
    lv_obj_set_style_text_color(edHint, lv_color_hex(0xFF6B6B), 0);
    edShowingErr = true;
    return;
  }
  strlcpy(ed.target, t, ed.cap);
  if (ed.onSave) ed.onSave();
  showScreen(ed.ret);
}
// after every key: restore the hint after an error, refresh the character counter
static void edRefresh() {
  if (edShowingErr) { lv_label_set_text(edHint, ed.hint); lv_obj_set_style_text_color(edHint, C_LIGHT, 0); edShowingErr = false; }
  char c[16];
  snprintf(c, sizeof c, "%u/%u", (unsigned)strlen(lv_textarea_get_text(edTa)), (unsigned)(ed.cap - 1));
  lv_label_set_text(edCount, c);
}
static void evtKb(lv_event_t *e) {
  lv_event_code_t c = lv_event_get_code(e);
  if (c == LV_EVENT_READY) edSave();
  else if (c == LV_EVENT_CANCEL) showScreen(ed.ret);
  else if (c == LV_EVENT_VALUE_CHANGED) {
    uint16_t id = lv_btnmatrix_get_selected_btn(edKb);
    const char *t = id == LV_BTNMATRIX_BTN_NONE ? NULL : lv_btnmatrix_get_btn_text(edKb, id);
    if (t && lv_keyboard_get_mode(edKb) == LV_KEYBOARD_MODE_TEXT_UPPER && t[0] && !t[1] && isalpha((unsigned char)t[0]))
      lv_keyboard_set_mode(edKb, LV_KEYBOARD_MODE_TEXT_LOWER);            // one capital, then back to lower case (like a phone)
    edRefresh();
  } else if (c == LV_EVENT_DRAW_PART_BEGIN) {                              // function keys darker, OK in the accent colour
    lv_obj_draw_part_dsc_t *d = lv_event_get_draw_part_dsc(e);
    if (d->class_p != &lv_btnmatrix_class || d->type != LV_BTNMATRIX_DRAW_PART_BTN || !d->rect_dsc) return;
    if (lv_obj_has_state(edKb, LV_STATE_PRESSED) && lv_btnmatrix_get_selected_btn(edKb) == d->id) return;   // keep the pressed look
    const char *t = lv_btnmatrix_get_btn_text(edKb, d->id);
    if (!t) return;
    if (!strcmp(t, LV_SYMBOL_OK)) { d->rect_dsc->bg_color = C_TEAL; if (d->label_dsc) d->label_dsc->color = C_NAVY; }
    else if (!strcmp(t, "ABC") || !strcmp(t, "abc") || !strcmp(t, "1#") || !strcmp(t, LV_SYMBOL_BACKSPACE)) d->rect_dsc->bg_color = C_NAVY2;
  }
}
static void evtEdSave(lv_event_t *)   { edSave(); }
static void evtEdLeft(lv_event_t *)   { lv_textarea_cursor_left(edTa); }
static void evtEdRight(lv_event_t *)  { lv_textarea_cursor_right(edTa); }
static void evtEdClear(lv_event_t *)  { lv_textarea_set_text(edTa, ""); edRefresh(); }
static void evtEdPad(lv_event_t *e) {                                        // number editor: 0-9 digit, 10 clear, 11 backspace
  int k = (int)(intptr_t)lv_event_get_user_data(e);
  if (k == 10) lv_textarea_set_text(edTa, "");
  else if (k == 11) lv_textarea_del_char(edTa);
  else lv_textarea_add_char(edTa, '0' + k);
  edRefresh();
}
static void evtEdEye(lv_event_t *) {
  bool on = lv_textarea_get_password_mode(edTa);
  lv_textarea_set_password_mode(edTa, !on);
  lv_label_set_text(edEyeLbl, on ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
}

static lv_obj_t *buildEdit() {
  lv_obj_t *s = mkScreen(C_NAVY);
  mkHeader(s, ed.ret, NULL);                                                 // the back arrow cancels
  edShowingErr = false;
  lv_obj_t *t = mkLbl(s, ed.title, &f_fredoka_28, C_WHITE);                 // y 58..93
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_set_size(t, 186, 36);
  lv_obj_set_pos(t, 16, 58);
  mkPill(s, "Simpan", 208, 58, 96, 36, C_TEAL, C_NAVY, &f_fredoka_20, evtEdSave, NULL);   // y 58..94
  edHint = mkLbl(s, ed.hint, &f_nunito_14, C_LIGHT);                         // y 98..118
  lv_label_set_long_mode(edHint, LV_LABEL_LONG_DOT);
  lv_obj_set_size(edHint, 218, 20);
  lv_obj_set_pos(edHint, 16, 98);
  edCount = mkLbl(s, "", &f_nunito_14, C_MUTED);
  lv_obj_set_width(edCount, 70);
  lv_obj_set_style_text_align(edCount, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_set_pos(edCount, 234, 98);

  int taW = ed.secret ? 248 : 296;
  edTa = lv_textarea_create(s);                                              // y 122..172
  lv_obj_set_size(edTa, taW, 50);
  lv_obj_set_pos(edTa, 12, 122);
  lv_textarea_set_one_line(edTa, true);
  lv_textarea_set_max_length(edTa, ed.cap - 1);
  if (ed.number) lv_textarea_set_accepted_chars(edTa, "0123456789");
  if (!ed.secret) lv_textarea_set_text(edTa, ed.target);
  lv_textarea_set_password_mode(edTa, ed.secret);
  lv_obj_set_style_bg_color(edTa, C_NAVY2, 0);
  lv_obj_set_style_bg_opa(edTa, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(edTa, C_TXT, 0);
  lv_obj_set_style_text_font(edTa, &f_nunito_20, 0);
  lv_obj_set_style_border_width(edTa, 2, 0);
  lv_obj_set_style_border_color(edTa, C_TEAL, 0);
  lv_obj_set_style_radius(edTa, 14, 0);
  lv_obj_set_style_pad_hor(edTa, 12, 0);
  lv_obj_set_style_pad_ver(edTa, 11, 0);
  lv_obj_add_state(edTa, LV_STATE_FOCUSED);

  if (ed.secret) {
    lv_obj_t *eye = mkClickBox(s, 264, 122, 44, 50, C_NAVY2, 14, evtEdEye, NULL);
    edEyeLbl = mkLbl(eye, LV_SYMBOL_EYE_OPEN, &lv_font_montserrat_16, C_LIGHT);
    lv_obj_center(edEyeLbl);
  }

  edRefresh();
  if (ed.number) {                                                           // digits only: the same pad as the PIN page
    edKb = NULL;
    mkNumPad(s, 204, evtEdPad);                                              // y 204..444
    return s;
  }

  // quick edits above the keyboard: move the cursor, clear everything (y 186..222)
  mkPill(s, LV_SYMBOL_LEFT, 12, 186, 56, 36, C_NAVY3, C_TXT, &lv_font_montserrat_16, evtEdLeft, NULL);
  mkPill(s, LV_SYMBOL_RIGHT, 76, 186, 56, 36, C_NAVY3, C_TXT, &lv_font_montserrat_16, evtEdRight, NULL);
  mkPill(s, "Hapus semua", 140, 186, 168, 36, C_NAVY3, C_TXT, &f_nunito_16, evtEdClear, NULL);

  edKb = lv_keyboard_create(s);
  lv_keyboard_set_map(edKb, LV_KEYBOARD_MODE_TEXT_LOWER, KB_LC, KB_CTRL_LC);
  lv_keyboard_set_map(edKb, LV_KEYBOARD_MODE_TEXT_UPPER, KB_UC, KB_CTRL_LC);
  lv_keyboard_set_map(edKb, LV_KEYBOARD_MODE_SPECIAL, KB_SP, KB_CTRL_SP);
  lv_obj_set_size(edKb, SCREEN_W, 232);                                         // 5 rows of 42 px: keys about 29 x 42, close to square
  lv_obj_align(edKb, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_keyboard_set_textarea(edKb, edTa);
  lv_keyboard_set_popovers(edKb, true);
  lv_keyboard_set_mode(edKb, (!ed.secret && !ed.target[0]) ? LV_KEYBOARD_MODE_TEXT_UPPER : LV_KEYBOARD_MODE_TEXT_LOWER);   // a new name starts with a capital
  lv_obj_set_style_bg_color(edKb, C_NAVY, 0);
  lv_obj_set_style_border_width(edKb, 0, 0);
  lv_obj_set_style_pad_all(edKb, 3, 0);
  lv_obj_set_style_pad_row(edKb, 4, 0);
  lv_obj_set_style_pad_column(edKb, 3, 0);
  lv_obj_set_style_bg_color(edKb, C_NAVY3, LV_PART_ITEMS);
  lv_obj_set_style_text_color(edKb, C_TXT, LV_PART_ITEMS);
  lv_obj_set_style_text_font(edKb, &lv_font_montserrat_20, LV_PART_ITEMS);
  lv_obj_set_style_radius(edKb, 8, LV_PART_ITEMS);
  lv_obj_set_style_border_width(edKb, 0, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(edKb, 0, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(edKb, C_BLUE, (lv_style_selector_t)LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_add_event_cb(edKb, evtKb, LV_EVENT_ALL, NULL);
  return s;
}

// ============================== SCREEN: WI-FI ==============================
static char wifiSel[33], wifiPass[65], wifiHint[64];
static char scanSsid[10][33];
static int scanRssi[10];
static bool scanOpen[10];
static int nScan = 0;
static bool scanning = false;
static lv_obj_t *wifiStatus, *wifiList, *wifiScanLbl;

static void onWifiPass() {
  strlcpy(cfg.ssid, wifiSel, sizeof cfg.ssid);
  strlcpy(cfg.pass, wifiPass, sizeof cfg.pass);
  saveCfg();
  wifiConnect();
}

static void evtPickNet(lv_event_t *e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  strlcpy(wifiSel, scanSsid[i], sizeof wifiSel);
  if (scanOpen[i]) {
    strlcpy(cfg.ssid, wifiSel, sizeof cfg.ssid);
    cfg.pass[0] = 0;
    saveCfg();
    wifiConnect();
  } else {
    wifiPass[0] = 0;
    snprintf(wifiHint, sizeof wifiHint, "Jaringan: %s", wifiSel);
    openEdit("Kata sandi", wifiHint, wifiPass, sizeof wifiPass, false, true, 0, SC_WIFI, onWifiPass);
  }
}

static void buildScanRows() {
  lv_obj_clean(wifiList);
  if (nScan == 0) {
    lv_obj_t *l = mkLbl(wifiList, "Tidak ada jaringan ditemukan", &f_nunito_14, C_MUTED);
    lv_obj_set_pos(l, 8, 12);
    return;
  }
  for (int i = 0; i < nScan; i++) {
    lv_obj_t *row = mkClickBox(wifiList, 0, i * 50, 296, 44, C_NAVY2, 14, evtPickNet, (void *)(intptr_t)i);
    lv_obj_set_style_bg_color(row, C_NAVY3, LV_STATE_PRESSED);
    lv_obj_t *nm = mkLbl(row, scanSsid[i], &f_nunito_16, C_WHITE);
    lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
    lv_obj_set_size(nm, 150, 22);
    lv_obj_set_pos(nm, 14, 11);
    char r[32];
    snprintf(r, sizeof r, "%s  %d dBm", scanOpen[i] ? "terbuka" : "terkunci", scanRssi[i]);
    lv_obj_t *rl = mkLbl(row, r, &f_nunito_14, scanRssi[i] > -70 ? C_MINT : C_ORANGE);
    lv_obj_align(rl, LV_ALIGN_RIGHT_MID, -12, 0);
  }
}

static void collectScan(int n) {
  nScan = 0;
  for (int i = 0; i < n && nScan < 10; i++) {
    String ss = WiFi.SSID(i);
    if (ss.length() == 0) continue;
    bool dup = false;
    for (int j = 0; j < nScan; j++) if (!strcmp(scanSsid[j], ss.c_str())) { dup = true; break; }
    if (dup) continue;
    strlcpy(scanSsid[nScan], ss.c_str(), sizeof scanSsid[0]);
    scanRssi[nScan] = WiFi.RSSI(i);
    scanOpen[nScan] = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
    nScan++;
  }
  for (int a = 0; a < nScan; a++)                       // strongest first
    for (int b = a + 1; b < nScan; b++)
      if (scanRssi[b] > scanRssi[a]) {
        char tmp[33]; strlcpy(tmp, scanSsid[a], 33); strlcpy(scanSsid[a], scanSsid[b], 33); strlcpy(scanSsid[b], tmp, 33);
        int r = scanRssi[a]; scanRssi[a] = scanRssi[b]; scanRssi[b] = r;
        bool o = scanOpen[a]; scanOpen[a] = scanOpen[b]; scanOpen[b] = o;
      }
}

static void evtScan(lv_event_t *) {
  if (scanning) return;
  WiFi.mode(WIFI_STA);
  WiFi.scanDelete();
  WiFi.scanNetworks(true);
  scanning = true;
  lv_label_set_text(wifiScanLbl, "Mencari...");
  lv_obj_center(wifiScanLbl);
  lv_obj_clean(wifiList);
}

static void evtForget(lv_event_t *) {
  cfg.ssid[0] = 0; cfg.pass[0] = 0;
  saveCfg();
  WiFi.disconnect();
}

static void refreshWifiStatus() {
  static char last[160];
  char t[160];
  lv_color_t col = C_ORANGE;
  if (WiFi.status() == WL_CONNECTED) {
    snprintf(t, sizeof t, "Terhubung ke %s\nIP %s   %d dBm", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
    col = C_MINT;
  } else if (cfg.ssid[0]) {
    snprintf(t, sizeof t, "Menyambung ke %s...\nJika gagal, cek kata sandi", cfg.ssid);
  } else {
    snprintf(t, sizeof t, "Belum terhubung\nPilih jaringan di bawah");
  }
  if (strcmp(t, last)) {
    strlcpy(last, t, sizeof last);
    lv_label_set_text(wifiStatus, t);
    lv_obj_set_style_text_color(wifiStatus, col, 0);
  }
}

static lv_obj_t *buildWifi() {
  lv_obj_t *s = mkScreen(C_NAVY);
  mkHeader(s, SC_SETTINGS, NULL);
  lv_obj_t *t = mkLbl(s, "Wi-Fi", &f_fredoka_28, C_WHITE);                   // 58..93
  lv_obj_set_pos(t, 16, 58);
  lv_obj_t *card = mkBox(s, 12, 98, 296, 62, C_NAVY2, 16);                    // 98..160
  wifiStatus = mkLbl(card, "", &f_nunito_14, C_ORANGE);
  lv_label_set_long_mode(wifiStatus, LV_LABEL_LONG_DOT);
  lv_obj_set_size(wifiStatus, 270, 44);
  lv_obj_set_pos(wifiStatus, 14, 9);
  lv_obj_t *b1 = mkPill(s, "Cari jaringan", 12, 168, 176, 40, C_TEAL, C_NAVY, &f_fredoka_20, evtScan, NULL);   // 168..208
  wifiScanLbl = lv_obj_get_child(b1, 0);
  mkPill(s, "Lupakan", 196, 168, 112, 40, C_NAVY3, C_WHITE, &f_fredoka_20, evtForget, NULL);

  wifiList = mkBox(s, 12, 216, 296, 264, C_NAVY, 0);                          // 216..480
  lv_obj_set_style_bg_opa(wifiList, LV_OPA_TRANSP, 0);
  lv_obj_add_flag(wifiList, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scroll_dir(wifiList, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(wifiList, LV_SCROLLBAR_MODE_OFF);
  if (nScan) buildScanRows();
  else {
    lv_obj_t *l = mkLbl(wifiList, "Tekan \"Cari jaringan\" untuk\nmelihat jaringan Wi-Fi sekitar", &f_nunito_14, C_MUTED);
    lv_obj_set_pos(l, 8, 12);
  }
  scanning = false;
  refreshWifiStatus();
  return s;
}

// ============================== WEB FORM (PC) ==============================
// A small web server for entering owner / machine ID / API URL / API key from a PC on the same network.
// It only runs while an admin page is open on the kiosk (Settings, Wi-Fi, editor, Bluetooth), is protected by
// HTTP Basic auth (user "admin", password = admin PIN) and locks for 60 s after 5 wrong logins.
static WebServer web(80);
static bool webOn = false, webInit = false, mdnsOn = false, webDirty = false;
static int webFails = 0;
static uint32_t webLockUntil = 0;

static void webHost(char *out, size_t n) {            // nirmala-03
  size_t j = 0;
  const char *pre = "nirmala-";
  for (size_t i = 0; pre[i] && j < n - 1; i++) out[j++] = pre[i];
  for (const char *c = cfg.machineId; *c && j < n - 1; c++) {
    char ch = (*c >= 'A' && *c <= 'Z') ? *c + 32 : *c;
    out[j++] = ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) ? ch : '-';
  }
  out[j] = 0;
}

static String htmlEsc(const char *s) {
  String o;
  for (; *s; s++) {
    if (*s == '&') o += "&amp;";
    else if (*s == '<') o += "&lt;";
    else if (*s == '>') o += "&gt;";
    else if (*s == '"') o += "&quot;";
    else o += *s;
  }
  return o;
}

static bool webAuth() {
  if (millis() < webLockUntil) {
    web.send(429, "text/plain", tr("Terlalu banyak percobaan login. Coba lagi 1 menit."));
    return false;
  }
  if (web.authenticate("admin", cfg.pin)) { webFails = 0; return true; }
  if (web.hasHeader("Authorization") && ++webFails >= 5) { webLockUntil = millis() + 60000; webFails = 0; }
  web.requestAuthentication(BASIC_AUTH, "washable", "Login: admin + PIN admin");
  return false;
}

static void webRoot() {
  if (!webAuth()) return;
  String msg;
  if (web.hasArg("ok")) msg = String("<p class=ok>") + tr("Tersimpan. Layar mesin ikut diperbarui.") + "</p>";
  else if (web.hasArg("e")) msg = String("<p class=err>") + tr(web.arg("e") == "4" ? "ID outlet, set code, atau secret tidak valid" : web.arg("e") == "1" ? "API URL harus diawali http:// atau https://" : (web.arg("e") == "3" ? "URL OTA harus diawali https://" : "Isi terlalu panjang atau tidak valid")) + "</p>";
  String h = F("<!doctype html><html lang=");
  h += g_lang == LANG_EN ? "en" : "id";
  h += F("><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'><title>");
  h += tr("nirmala - pengaturan");
  h += F("</title><style>"
         "body{margin:0;background:#0A2E3E;color:#fff;font:16px/1.4 system-ui,sans-serif;display:flex;justify-content:center;padding:24px 16px}"
         "main{width:100%;max-width:440px}h1{margin:0 0 4px;font-size:28px}h1 span{color:#5CE0D4}p{color:#B5D3DA;margin:4px 0 16px}"
         "label{display:block;font-weight:700;margin:14px 0 6px}input{width:100%;box-sizing:border-box;padding:14px;border-radius:14px;"
         "border:2px solid #0F4659;background:#0F4659;color:#fff;font-size:17px}button{width:100%;margin-top:22px;padding:16px;border:0;"
         "border-radius:999px;background:#5CE0D4;color:#0A2E3E;font-size:18px;font-weight:800}.ok{color:#3BDB7F}.err{color:#FF6B6B}small{color:#8FB4BD}"
         "</style></head><body><main><h1>nirmala</h1><p>");
  h += tr("Pengaturan mesin. Perubahan langsung disimpan di mesin.");
  h += "</p>";
  h += msg;
  h += F("<form method=post action=/save><label>");
  h += tr("Pemilik");
  h += F("</label><input name=owner maxlength=31 value=\"");
  h += htmlEsc(cfg.owner);
  h += F("\"><label>");
  h += tr("ID pemilik");
  h += F("</label><input name=ownerid maxlength=31 value=\"");
  h += htmlEsc(cfg.ownerId);
  h += F("\"><label>");
  h += tr("ID mesin");
  h += F("</label><input name=mid maxlength=7 value=\"");
  h += htmlEsc(cfg.machineId);
  h += F("\"><label>");
  h += tr("Server API (URL)");
  h += F("</label><input name=apiurl maxlength=95 placeholder=\"https://api.example.com\" value=\"");
  h += htmlEsc(cfg.apiUrl);
  h += F("\"><label>");
  h += tr("Kunci API");
  h += F("</label><input name=apikey type=password maxlength=63 autocomplete=off placeholder=\"");
  h += tr(cfg.apiKey[0] ? "tersimpan - kosongkan jika tidak diubah" : "belum diisi");
  h += F("\"><small>");
  h += tr("Kunci API tidak pernah ditampilkan ulang.");
  h += F("</small><label>");
  h += tr("URL manifest OTA (HTTPS)");
  h += F("</label><input name=otaurl maxlength=159 placeholder=\"https://github.com/OWNER/REPO/releases/latest/download/manifest.json\" value=\"");
  h += htmlEsc(cfg.otaUrl);
  h += F("\"><small>");
  h += tr("Kosongkan untuk menonaktifkan pembaruan firmware otomatis.");
  h += F("</small>");
  static const char *const CRED[4][2] = { { "outlet", "ID outlet" }, { "setcode", "Set code" }, { "secw", "Secret mesin cuci" }, { "secd", "Secret pengering" } };
  const char *stored[4] = { cfg.outletId, cfg.setCode, cfg.secretW, cfg.secretD };
  for (int i = 0; i < 4; i++) {
    h += F("<label>");
    h += tr(CRED[i][1]);
    h += F("</label><input autocomplete=off autocapitalize=off spellcheck=false name=");
    h += CRED[i][0];
    if (i >= 2) h += F(" type=password");
    h += F(" placeholder=\"");
    h += tr(stored[i][0] ? "tersimpan - kosongkan jika tidak diubah" : "belum diisi");
    h += F("\">");
  }
  h += F("<button>");
  h += tr("Simpan");
  h += F("</button></form></main></body></html>");
  web.send(200, "text/html; charset=utf-8", h);
}

static void webSave() {
  if (!webAuth()) return;
  String owner = web.arg("owner"), oid = web.arg("ownerid"), mid = web.arg("mid"), url = web.arg("apiurl"), key = web.arg("apikey"), ota = web.arg("otaurl");
  ota.trim();
  owner.trim(); oid.trim(); mid.trim(); url.trim(); key.trim();
  if (owner.length() >= sizeof cfg.owner || oid.length() >= sizeof cfg.ownerId || mid.length() >= sizeof cfg.machineId || url.length() >= sizeof cfg.apiUrl ||
      key.length() >= sizeof cfg.apiKey || ota.length() >= sizeof cfg.otaUrl || mid.length() == 0) {
    web.sendHeader("Location", "/?e=2"); web.send(303); return;
  }
  if (url.length() && !url.startsWith("http://") && !url.startsWith("https://")) {
    web.sendHeader("Location", "/?e=1"); web.send(303); return;
  }
  if (ota.length() && !ota.startsWith("https://") && !(OTA_ALLOW_HTTP && ota.startsWith("http://"))) {
    web.sendHeader("Location", "/?e=3"); web.send(303); return;
  }
  // dashboard credentials: all are checked before anything is stored; an empty field keeps the stored value
  static const char *const CRED[4] = { "outlet", "setcode", "secw", "secd" };
  String cred[4];
  for (int i = 0; i < 4; i++) {
    cred[i] = web.arg(CRED[i]);
    cred[i].trim();
    if (cred[i].length() && !prov::Session::validValue(CRED[i], cred[i].c_str())) { web.sendHeader("Location", "/?e=4"); web.send(303); return; }
  }
  if (cred[0].length()) strlcpy(cfg.outletId, cred[0].c_str(), sizeof cfg.outletId);
  if (cred[1].length()) strlcpy(cfg.setCode, cred[1].c_str(), sizeof cfg.setCode);
  if (cred[2].length()) strlcpy(cfg.secretW, cred[2].c_str(), sizeof cfg.secretW);
  if (cred[3].length()) strlcpy(cfg.secretD, cred[3].c_str(), sizeof cfg.secretD);
  strlcpy(cfg.otaUrl, ota.c_str(), sizeof cfg.otaUrl);
  strlcpy(cfg.owner, owner.c_str(), sizeof cfg.owner);
  strlcpy(cfg.ownerId, oid.c_str(), sizeof cfg.ownerId);
  strlcpy(cfg.machineId, mid.c_str(), sizeof cfg.machineId);
  strlcpy(cfg.apiUrl, url.c_str(), sizeof cfg.apiUrl);
  if (key.length()) strlcpy(cfg.apiKey, key.c_str(), sizeof cfg.apiKey);   // empty = keep the stored key
  updateMachineName();
  saveCfg();
#if !KIOSK_DEMO
  backendConfigure();
#endif
  otaConfigure(otaUrlEff());
  Serial.printf("OTA: manifest URL = %s\n", otaUrlEff()[0] ? otaUrlEff() : "(not set)");
  webDirty = true;
  web.sendHeader("Location", "/?ok=1");
  web.send(303);
}

static void mdnsBegin() {
  if (mdnsOn || WiFi.status() != WL_CONNECTED) return;
  char host[32];
  webHost(host, sizeof host);
  if (MDNS.begin(host)) { MDNS.addService("http", "tcp", 80); mdnsOn = true; }
}
static void webStart() {
  if (webOn) return;
  if (!webInit) {
    static const char *hdrs[] = { "Authorization" };
    web.collectHeaders(hdrs, 1);
    web.on("/", HTTP_GET, webRoot);
    web.on("/save", HTTP_POST, webSave);
    webInit = true;
  }
  web.begin();
  webOn = true;
  mdnsBegin();
}
static void webStop() {
  if (!webOn) return;
  web.stop();
  if (mdnsOn) { MDNS.end(); mdnsOn = false; }
  webOn = false;
}
static void webTick() {
  if (!webOn) return;
  web.handleClient();
  if (!mdnsOn) mdnsBegin();
}
// ============================== SCREEN: ABOUT / INFORMATION (public, from the "i" button) ==============================
// contact details (placeholders: set the real number / site with -DCONTACT_WA_NUMBER=... etc. in platformio.ini)
#ifndef CONTACT_WA_NUMBER
#define CONTACT_WA_NUMBER "6281200000000"
#endif
#ifndef CONTACT_WA_TEXT
#define CONTACT_WA_TEXT "+62 812-0000-0000"
#endif
#ifndef CONTACT_WEB
#define CONTACT_WEB "nirmala.id"                       // placeholder, like the number above
#endif
#define CONTACT_WA_LINK "https://wa.me/" CONTACT_WA_NUMBER
static lv_obj_t *buildAbout() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 4, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 22);
  mkHeader(s, SC_IDLE, NULL);
  lv_obj_t *t = mkLbl(s, "Informasi", &f_fredoka_28, C_WHITE);                       // 58..93
  lv_obj_set_pos(t, 16, 58);

  lv_obj_t *c1 = mkBox(s, 15, 104, 290, 122, C_NAVY2, 18);                           // 104..226
  static const char *K[4] = { "Mesin", "Dikelola oleh", "Wi-Fi", "Versi" };
  char v[4][48];
  strlcpy(v[0], machineName, sizeof v[0]);
  strlcpy(v[1], cfg.owner[0] ? cfg.owner : "-", sizeof v[1]);
  strlcpy(v[2], WiFi.status() == WL_CONNECTED ? tr("terhubung") : tr("tidak terhubung"), sizeof v[2]);
  snprintf(v[3], sizeof v[3], "v%s", FW_LABEL);
  for (int i = 0; i < 4; i++) {
    lv_obj_t *k = mkLbl(c1, K[i], &f_nunito_14, C_MUTED);
    lv_obj_set_pos(k, 14, 10 + i * 28);
    lv_label_set_long_mode(k, LV_LABEL_LONG_CLIP);
    lv_obj_set_size(k, 100, 20);
    lv_obj_t *l = mkLbl(c1, v[i], &f_nunito_16, C_WHITE);
    lv_obj_set_pos(l, 118, 8 + i * 28);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_set_size(l, 160, 22);
  }

  lv_obj_t *c2 = mkBox(s, 15, 236, 290, 104, C_NAVY2, 18);                           // 236..340
  lv_obj_t *ct = mkLbl(c2, "Cara pakai", &f_nunito_16, C_TEAL);
  lv_obj_set_pos(ct, 14, 8);
  static const char *ST[3] = { "1. Pilih cuci atau keringkan", "2. Bayar pakai QRIS", "3. Tunggu, lalu ambil cucian" };
  for (int i = 0; i < 3; i++) {
    lv_obj_t *l = mkLbl(c2, ST[i], &f_nunito_14, C_WHITE);
    lv_obj_set_pos(l, 14, 34 + i * 22);
  }

  lv_obj_t *c3 = mkBox(s, 15, 350, 290, 122, C_NAVY2, 18);                           // 350..472  contact us
  lv_obj_t *ht = mkLbl(c3, "Hubungi kami", &f_nunito_16, C_TEAL);
  lv_obj_set_pos(ht, 14, 8);
  static const char *CK[2] = { "WhatsApp", "Website" };
  const char *CV[2] = { CONTACT_WA_TEXT, CONTACT_WEB };
  for (int i = 0; i < 2; i++) {
    lv_obj_t *k = mkLbl(c3, CK[i], &f_nunito_14, C_MUTED);
    lv_obj_set_pos(k, 14, 34 + i * 40);
    lv_obj_t *l = mkLbl(c3, CV[i], &f_nunito_16, C_WHITE);
    lv_obj_set_pos(l, 14, 52 + i * 40);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_set_size(l, 170, 22);
  }
  lv_obj_t *qc = mkBox(c3, 198, 22, 82, 82, C_WHITE, 8);                              // scan = WhatsApp chat
  lv_obj_t *qr = lv_qrcode_create(qc, 72, lv_color_hex(0x0A2E3E), lv_color_white());
  lv_qrcode_update(qr, CONTACT_WA_LINK, strlen(CONTACT_WA_LINK));
  lv_obj_center(qr);
  return s;
}

// ============================== SCREEN: SETTINGS ==============================
static lv_obj_t *setVal[5];
#if KIOSK_DEMO
static lv_obj_t *setBrightLbl, *setDemoLbl, *setResetLbl, *setWebLbl;
#else
static lv_obj_t *setBrightLbl, *setResetLbl, *setWebLbl;
#endif
static bool resetArmed = false;

// "Akhiri siklus": admin page (behind the PIN), one row per machine, two taps. States: 0 normal, 1 armed (tap again), 2 working, 3 result.
static lv_obj_t *setEndLbl[2];
static uint8_t endState[2], endResult[2];
static uint32_t endUntil[2];
static void endRefresh(int k) {
  if (curScr != SC_SETTINGS || !setEndLbl[k]) return;
  const char *t; lv_color_t col = C_MUTED;
  if (endState[k] == 1) { t = "Tap lagi untuk konfirmasi!"; col = lv_color_hex(0xFF6B6B); }
  else if (endState[k] == 2) { t = "Mengakhiri..."; col = C_TXT; }
  else if (endState[k] == 3) { t = endResult[k] ? "Siklus diakhiri. Periksa mesin secara fisik!" : "Tidak ada siklus yang berjalan"; col = endResult[k] ? C_MINT : C_MUTED; }
  else t = jobs[k].st == JS_RUN ? "berjalan · tap untuk mengakhiri" : "tidak ada siklus";
  if (strcmp(lv_label_get_text(setEndLbl[k]), tr(t))) lv_label_set_text(setEndLbl[k], t);
  lv_obj_set_style_text_color(setEndLbl[k], col, 0);
}
static void endTick(uint32_t now) {
  for (int k = 0; k < 2; k++) {
    if ((endState[k] == 1 || endState[k] == 3) && (int32_t)(now - endUntil[k]) >= 0) endState[k] = 0;
    endRefresh(k);
  }
}
static void endDoCb(lv_timer_t *t) {                         // one beat after the label says "Mengakhiri...": the page is never frozen
  int k = (int)(intptr_t)t->user_data;
  endResult[k] = jobAbort(k, cabort::R_MANUAL_LOCAL) ? 1 : 0;
  endState[k] = 3;
  endUntil[k] = millis() + (endResult[k] ? 20000UL : 4000UL);
  endRefresh(k);
}
static void evtEndK(int k) {
  if (endState[k] == 2) return;
  if (endState[k] != 1) {
    if (jobs[k].st != JS_RUN) { endResult[k] = 0; endState[k] = 3; endUntil[k] = millis() + 4000UL; }
    else { endState[k] = 1; endUntil[k] = millis() + 4000UL; }
    endRefresh(k);
    return;
  }
  endState[k] = 2;
  endRefresh(k);
  lv_timer_t *t = lv_timer_create(endDoCb, 60, (void *)(intptr_t)k);
  lv_timer_set_repeat_count(t, 1);
}
static void evtEndWash(lv_event_t *) { evtEndK(0); }
static void evtEndDry(lv_event_t *) { evtEndK(1); }

static void onCfgSaved() { updateMachineName(); saveCfg(); }

// device info card: owner / machine ID / server API / API key come from the web form;
// the API URL and key stay hidden until the admin PIN is confirmed (30 s)
static void fmtLastUpdate(char *out, size_t n) {
  uint32_t e;
  char v[16];
  if (otaLastUpdate(&e, v, sizeof v)) {
    static const char *MON[12] = { "Jan", "Feb", "Mar", "Apr", "Mei", "Jun", "Jul", "Agu", "Sep", "Okt", "Nov", "Des" };
    time_t t = (time_t)e + OTA_TZ_SECONDS;
    struct tm tmv;
    gmtime_r(&t, &tmv);
    snprintf(out, n, "%02d %s %d %02d:%02d WIB (v%s)", tmv.tm_mday, tr(MON[tmv.tm_mon % 12]), tmv.tm_year + 1900, tmv.tm_hour, tmv.tm_min, v);
  } else {
    snprintf(out, n, "belum ada (flash via USB)");
  }
}

static void webShort(char *out, size_t n) {
  if (WiFi.status() == WL_CONNECTED) { char host[32]; webHost(host, sizeof host); snprintf(out, n, "%s.local", host); }
  else snprintf(out, n, "Wi-Fi belum terhubung");
}
static const char *healthSummary();
static void settingsRefresh() {
  char t[112];
  if (cfg.ssid[0]) snprintf(t, sizeof t, "%s · %s", cfg.ssid, tr(WiFi.status() == WL_CONNECTED ? "terhubung" : "tidak terhubung"));
  else snprintf(t, sizeof t, "Belum diatur");
  lv_label_set_text(setVal[0], t);
  lv_label_set_text(setVal[1], "****");
  { char rt[48]; if (rl.helloOk) snprintf(rt, sizeof rt, "terhubung · fw %s", rl.fw); else snprintf(rt, sizeof rt, "belum terhubung"); lv_label_set_text(setVal[2], rt); }
  { char it[48]; snprintf(it, sizeof it, "v%s · lihat detail", FW_VERSION); lv_label_set_text(setVal[3], it); }
  { char wt[48]; webShort(wt, sizeof wt); lv_label_set_text(setWebLbl, wt); }
  lv_label_set_text(setVal[4], healthSummary());
}

static void evtSetWifi(lv_event_t *)  { showScreen(SC_WIFI); }
static void evtSetRelay(lv_event_t *) { showScreen(SC_RTEST); }
static void evtSetInfo(lv_event_t *)  { showScreen(SC_INFO); }
static void evtSetWeb(lv_event_t *)   { showScreen(SC_WEB); }
static void evtSetHealth(lv_event_t *) { showScreen(SC_HEALTH); }
static void evtSetPin(lv_event_t *)   { openEdit("PIN admin", "Tepat 6 angka", cfg.pin, 7, true, true, 6, SC_SETTINGS, onCfgSaved); }
static void infoRefresh();
static void evtReveal(lv_event_t *) {
  if (infoRevealed()) { infoRevealUntil = 0; infoRefresh(); }
  else { pinReveal = true; showScreen(SC_PIN); }
}

static void evtBright(lv_event_t *e) {
  lv_obj_t *sl = lv_event_get_target(e);
  lv_event_code_t c = lv_event_get_code(e);
  if (c == LV_EVENT_VALUE_CHANGED) {
    cfg.bright = (uint8_t)lv_slider_get_value(sl);
    applyBright();
    ledcWrite(BL_CH, blMax);
    char t[8];
    snprintf(t, sizeof t, "%d%%", cfg.bright);
    lv_label_set_text(setBrightLbl, t);
  } else if (c == LV_EVENT_RELEASED) {
    saveCfg();
  }
#if KIOSK_DEMO
}
static void evtDemo(lv_event_t *e) {
  cfg.demo = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
  saveCfg();
  lv_label_set_text(setDemoLbl, cfg.demo ? "1 detik = 1 menit" : "Durasi asli");
#endif
}
static void resetDisarmCb(lv_timer_t *) {
  resetArmed = false;
  if (curScr == SC_SETTINGS) lv_label_set_text(setResetLbl, "Hapus semua pengaturan");
}
static void evtReset(lv_event_t *) {
  if (!resetArmed) {
    resetArmed = true;
    lv_label_set_text(setResetLbl, "Tap lagi untuk konfirmasi!");
    lv_timer_t *t = lv_timer_create(resetDisarmCb, 4000, NULL);
    lv_timer_set_repeat_count(t, 1);
  } else {
    prefs.begin("washable", false);
    prefs.clear();
    prefs.end();
    if (spiffsOk) SPIFFS.remove("/cfg.bak");
    delay(100);
    sysRestart("factory reset (settings page)");
  }
}
static void evtRestart(lv_event_t *) { sysRestart("restart button (settings page)"); }

static lv_obj_t *mkRow(lv_obj_t *p, int y, int h, const char *icon, const char *title, lv_color_t iconCol,
                       lv_event_cb_t cb, lv_obj_t **valueOut) {
  lv_obj_t *r = cb ? mkClickBox(p, 4, y, 288, h, C_NAVY2, 18, cb, NULL) : mkBox(p, 4, y, 288, h, C_NAVY2, 18);
  if (cb) lv_obj_set_style_bg_color(r, C_NAVY3, LV_STATE_PRESSED);
  lv_obj_t *ic = mkBox(r, 12, 12, 36, 36, C_NAVY3, 18);
  if (h != 60) lv_obj_set_y(ic, (h - 36) / 2);
  lv_obj_t *il = mkLbl(ic, icon, &lv_font_montserrat_16, iconCol);
  lv_obj_center(il);
  lv_obj_t *t = mkLbl(r, title, &f_nunito_16, C_WHITE);
  lv_obj_set_pos(t, 58, 7);
  if (valueOut) {
    lv_obj_t *v = mkLbl(r, "", &f_nunito_14, C_MUTED);
    lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    lv_obj_set_size(v, 188, 20);
    lv_obj_set_pos(v, 58, 31);
    *valueOut = v;
  }
  if (cb) {
    lv_obj_t *c = mkLbl(r, LV_SYMBOL_RIGHT, &lv_font_montserrat_16, C_MUTED);
    lv_obj_align(c, LV_ALIGN_RIGHT_MID, -14, 0);
  }
  return r;
}

static lv_obj_t *buildSettings() {
  lv_obj_t *s = mkScreen(C_NAVY);
  mkHeader(s, SC_IDLE, NULL);
  lv_obj_t *t = mkLbl(s, "Pengaturan", &f_fredoka_28, C_WHITE);              // 58..93
  lv_obj_set_pos(t, 16, 58);

  lv_obj_t *list = mkBox(s, 12, 98, 296, 382, C_NAVY, 0);                     // 98..480, scrolls
  lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
  lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);

  int y = 0;
  mkRow(list, y, 60, LV_SYMBOL_WIFI, "Wi-Fi", C_MINT, evtSetWifi, &setVal[0]);        y += 68;
  mkRow(list, y, 60, LV_SYMBOL_UPLOAD, "Isi kode (scan QR)", C_TEAL, evtSetWeb, &setWebLbl);   y += 68;
  mkRow(list, y, 60, LV_SYMBOL_KEYBOARD, "PIN admin", C_ORANGE, evtSetPin, &setVal[1]); y += 68;
  mkRow(list, y, 60, LV_SYMBOL_CHARGE, "Kesehatan relay", C_MINT, evtSetHealth, &setVal[4]);   y += 68;
  mkRow(list, y, 60, LV_SYMBOL_SETTINGS, "Tes relay", C_BLUE, evtSetRelay, &setVal[2]);   y += 68;
  for (int k = 0; k < 2; k++) {                                                // end a cycle that is still shown running (the machine was stopped by hand)
    mkRow(list, y, 72, LV_SYMBOL_STOP, k ? "Akhiri siklus kering" : "Akhiri siklus cuci", lv_color_hex(0xFF6B6B), k ? evtEndDry : evtEndWash, &setEndLbl[k]);
    lv_label_set_long_mode(setEndLbl[k], LV_LABEL_LONG_WRAP);
    lv_obj_set_size(setEndLbl[k], 188, 36);
    if (endState[k] == 1 || endState[k] == 2) endState[k] = 0;
    y += 80;
  }

  // brightness slider row
  lv_obj_t *br = mkRow(list, y, 80, LV_SYMBOL_IMAGE, "Kecerahan layar", C_LIGHT, NULL, NULL);
  lv_obj_set_y(lv_obj_get_child(br, 0), 10);                                  // the icon sits beside the title, clear of the slider below it
  setBrightLbl = mkLbl(br, "", &f_nunito_16, C_WHITE);
  char bt[8];
  snprintf(bt, sizeof bt, "%d%%", cfg.bright);
  lv_label_set_text(setBrightLbl, bt);
  lv_obj_align(setBrightLbl, LV_ALIGN_TOP_RIGHT, -16, 7);
  lv_obj_t *sl = lv_slider_create(br);
  lv_obj_set_size(sl, 262, 10);
  lv_obj_set_pos(sl, 16, 56);
  lv_slider_set_range(sl, 20, 100);
  lv_slider_set_value(sl, cfg.bright, LV_ANIM_OFF);
  lv_obj_set_style_bg_color(sl, C_NAVY3, LV_PART_MAIN);
  lv_obj_set_style_bg_color(sl, C_BLUE, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(sl, C_WHITE, LV_PART_KNOB);
  lv_obj_set_style_pad_all(sl, 4, LV_PART_KNOB);
  lv_obj_add_event_cb(sl, evtBright, LV_EVENT_ALL, NULL);
  y += 88;

#if KIOSK_DEMO
  // demo mode switch row
  lv_obj_t *dm = mkRow(list, y, 60, LV_SYMBOL_PLAY, "Mode demo", C_MINT, NULL, &setDemoLbl);
  lv_obj_set_width(setDemoLbl, 150);
  lv_label_set_text(setDemoLbl, cfg.demo ? "1 detik = 1 menit" : "Durasi asli");
  lv_obj_t *sw = lv_switch_create(dm);
  lv_obj_set_size(sw, 52, 28);
  lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -14, 0);
  lv_obj_set_style_bg_color(sw, C_NAVY3, LV_PART_MAIN);
  lv_obj_set_style_bg_color(sw, C_MINT, (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(sw, C_WHITE, LV_PART_KNOB);
  if (cfg.demo) lv_obj_add_state(sw, LV_STATE_CHECKED);
  lv_obj_add_event_cb(sw, evtDemo, LV_EVENT_VALUE_CHANGED, NULL);
  y += 68;

#endif
  mkRow(list, y, 60, LV_SYMBOL_TRASH, "Reset pabrik", lv_color_hex(0xFF6B6B), evtReset, &setResetLbl);
  lv_label_set_text(setResetLbl, "Hapus semua pengaturan");
  y += 68;
  mkRow(list, y, 60, LV_SYMBOL_POWER, "Mulai ulang perangkat", C_ORANGE, evtRestart, NULL);
  y += 68;

  mkRow(list, y, 60, LV_SYMBOL_LIST, "Info perangkat", C_LIGHT, evtSetInfo, &setVal[3]);
  y += 68;
  resetArmed = false;
  settingsRefresh();
  endRefresh(0); endRefresh(1);
  mkBox(list, 0, y + 8, 4, 4, C_NAVY, 0);                                      // scroll end spacer
  lv_obj_set_style_bg_opa(lv_obj_get_child(list, lv_obj_get_child_cnt(list) - 1), LV_OPA_TRANSP, 0);
  return s;
}

// ============================== SCREEN: DEVICE INFO (detail) ==============================
// Everything about this kiosk on one scrolling page. The API URL and key stay hidden until the admin PIN is entered (30 s).
enum InfoRow { IR_OWNER, IR_OWNERID, IR_MID, IR_API, IR_KEY,
               IR_SSID, IR_WSTAT, IR_IP, IR_MAC, IR_HOST,
#if !KIOSK_DEMO
               IR_SRV,
               IR_BEW, IR_BED, IR_BESET,
#endif
               IR_FWV, IR_OTAST, IR_LAST, IR_BUILD, IR_PART, IR_OTAURL,
               IR_RLST, IR_RLRST, IR_RLFR, IR_RLCMD, IR_RLUP, IR_RLMASK,
               IR_JWASH, IR_JDRY,
#if KIOSK_DEMO
               IR_UP, IR_HEAP, IR_DEMO, IR_BRIGHT, IR_COUNT };
#else
               IR_UP, IR_HEAP, IR_BRIGHT, IR_COUNT };
#endif
struct InfoDef { const char *section, *key; uint8_t h; };            // section != NULL starts a new card
static const InfoDef INFO_DEF[IR_COUNT] = {
  { "Pemilik dan mesin", "Pemilik", 24 }, { NULL, "ID pemilik", 24 }, { NULL, "ID mesin", 24 }, { NULL, "Server API", 62 }, { NULL, "Kunci API", 62 },
  { "Jaringan", "Wi-Fi", 24 }, { NULL, "Status", 24 }, { NULL, "Alamat IP", 24 }, { NULL, "MAC", 24 }, { NULL, "Form web", 44 },
#if !KIOSK_DEMO
  { NULL, "Backend", 44 },
  { "Koneksi BE", "Mesin cuci", 44 }, { NULL, "Pengering", 44 }, { NULL, "Set / server", 44 },
#endif
  { "Firmware", "Versi", 24 }, { NULL, "Pembaruan", 44 }, { NULL, "Update terakhir", 44 }, { NULL, "Build", 24 }, { NULL, "Partisi", 24 }, { NULL, "URL OTA", 62 },
  { "Kontroler relay", "Status", 24 }, { NULL, "Restart", 24 }, { NULL, "Frame", 24 }, { NULL, "Cmd gagal", 24 }, { NULL, "Uptime", 24 }, { NULL, "Relay aktif", 24 },
  { "Siklus", "Mesin cuci", 24 }, { NULL, "Pengering", 24 },
#if KIOSK_DEMO
  { "Sistem", "Uptime", 24 }, { NULL, "RAM bebas", 24 }, { NULL, "Mode demo", 24 }, { NULL, "Kecerahan", 24 },
#else
  { "Sistem", "Uptime", 24 }, { NULL, "RAM bebas", 24 }, { NULL, "Kecerahan", 24 },
#endif
};
static lv_obj_t *infoList, *infoVal[IR_COUNT], *infoBtnLbl;

static bool infoPoolOk = true;      // false while LVGL's pool is nearly full (see info_mem.h): the texts are left as they are
static bool infoPoolRoomForText() {
  lv_mem_monitor_t mon;
  lv_mem_monitor(&mon);
  bool ok = infoMemTextFits(mon.free_biggest_size);
  if (ok != infoPoolOk) { infoPoolOk = ok; Serial.printf("INFO: LVGL pool %s (largest free block %u B)\n", ok ? "has room again" : "nearly full, not updating texts", (unsigned)mon.free_biggest_size); }
  return ok;
}
static void infoSet(InfoRow r, const char *t) { if (infoVal[r] && strcmp(lv_label_get_text(infoVal[r]), tr(t))) lv_label_set_text(infoVal[r], t); }
#if !KIOSK_DEMO
// One machine's heartbeat health: "OK" / "Gagal: reason" / "Belum ada", then the last good one and the failures in a row.
static void infoBeLink(InfoRow row, int role) {
  if (!infoVal[row]) return;
  MapiLinkInfo li = mapiLinkInfo(role);
  MapiLinkView v = mapiLinkSummary(li);
  char t[160], ago[24] = "-";
  if (li.okAgoS != 0xFFFFFFFFu) snprintf(ago, sizeof ago, "%lu %s", (unsigned long)li.okAgoS, tr("dtk lalu"));
  const char *head = v.state == ML_OK ? "OK" : (v.state == ML_FAIL ? "Gagal" : "Belum ada");
  if (v.state == ML_FAIL) snprintf(t, sizeof t, "%s: %s\n%s: %s · %s: %u", tr(head), tr(mapiLinkReasonText(v.reason)), tr("terakhir OK"), ago, tr("gagal beruntun"), (unsigned)li.failStreak);
  else if (v.state == ML_OK) snprintf(t, sizeof t, "%s\n%s: %s · %s: %u", tr(head), tr("terakhir OK"), ago, tr("gagal beruntun"), (unsigned)li.failStreak);
  else snprintf(t, sizeof t, "%s", tr(li.ready ? "Belum ada (menunggu)" : "Belum ada (belum diatur)"));
  if (strcmp(lv_label_get_text(infoVal[row]), t)) lv_label_set_text(infoVal[row], t);
  lv_obj_set_style_text_color(infoVal[row], v.state == ML_OK ? C_MINT : (v.state == ML_FAIL ? lv_color_hex(0xFF6B6B) : C_MUTED), 0);
}
#endif

static void infoRefresh() {
  if (!infoList) return;
  if (!infoPoolRoomForText()) return;
  uint32_t now = millis();
  bool rv = infoRevealed();
  char t[200], u[64];
  infoSet(IR_OWNER, cfg.owner[0] ? cfg.owner : "-");
  infoSet(IR_OWNERID, cfg.ownerId[0] ? cfg.ownerId : "-");
  snprintf(t, sizeof t, "%s (%s)", cfg.machineId, machineName); infoSet(IR_MID, t);
  infoSet(IR_API, cfg.apiUrl[0] ? (rv ? cfg.apiUrl : "tersimpan (disembunyikan)") : "belum diisi");
  infoSet(IR_KEY, cfg.apiKey[0] ? (rv ? cfg.apiKey : "********") : "belum diisi");
  infoSet(IR_SSID, cfg.ssid[0] ? cfg.ssid : "belum diatur");
  if (WiFi.status() == WL_CONNECTED) snprintf(t, sizeof t, "terhubung · %d dBm", WiFi.RSSI()); else snprintf(t, sizeof t, "tidak terhubung");
  infoSet(IR_WSTAT, t);
  infoSet(IR_IP, WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "-");
  infoSet(IR_MAC, WiFi.macAddress().c_str());
  webHost(u, sizeof u);
  snprintf(t, sizeof t, "http://%s.local", u); infoSet(IR_HOST, t);
#if !KIOSK_DEMO
  {
    MapiStatus ms = mapiStatus();
    if (ms == MS_ONLINE) snprintf(t, sizeof t, "terhubung · %u+%u paket", mapiProgramCount(0), mapiProgramCount(1));
    else strlcpy(t, ms == MS_NOT_SET ? "belum diatur" : (ms == MS_AUTH ? "ditolak server" : "tidak terhubung"), sizeof t);
    infoSet(IR_SRV, t);
    infoBeLink(IR_BEW, 0);
    infoBeLink(IR_BED, 1);
    char bh[64], bs[20];
    mapiLinkTarget(bh, sizeof bh, bs, sizeof bs);
    snprintf(t, sizeof t, "%s\n%s", bs[0] ? bs : "-", bh[0] ? bh : "-");
    infoSet(IR_BESET, t);
  }
#endif
  infoSet(IR_FWV, "v" FW_LABEL);
  otaStatusText(t, sizeof t); infoSet(IR_OTAST, t);
  fmtLastUpdate(t, sizeof t); infoSet(IR_LAST, t);
  snprintf(t, sizeof t, "%s %s", __DATE__, __TIME__); infoSet(IR_BUILD, t);
  infoSet(IR_PART, esp_ota_get_running_partition()->label);
  #if KIOSK_DEMO
  infoSet(IR_OTAURL, "tidak dipakai");
#else
  infoSet(IR_OTAURL, otaUrlEff()[0] ? otaUrlEff() : "belum diisi");
#endif
  if (rl.helloOk) snprintf(t, sizeof t, "terhubung (fw %s)", rl.fw); else snprintf(t, sizeof t, rl.up ? "menyapa..." : "tidak terhubung");
  infoSet(IR_RLST, t);
  infoSet(IR_RLRST, rl.rst[0] ? rl.rst : "-");
  snprintf(t, sizeof t, "%lu ok / %lu rusak", (unsigned long)rl.rxOk, (unsigned long)rl.rxBad); infoSet(IR_RLFR, t);
  snprintf(t, sizeof t, "%lu", (unsigned long)rl.cmdFail); infoSet(IR_RLCMD, t);
  snprintf(t, sizeof t, "%lu dtk", (unsigned long)rl.upSec); infoSet(IR_RLUP, t);
  for (int i = 0; i < 4; i++) t[i] = (rl.mask >> (3 - i)) & 1 ? '1' : '0';
  snprintf(t + 4, sizeof t - 4, "  (CH4..CH1)"); infoSet(IR_RLMASK, t);
  for (int k = 0; k < 2; k++) {
    if (jobs[k].st == JS_RUN) {
      int r = jobRemainSec(k, now);
      if (timed(k)) snprintf(t, sizeof t, "%s · sisa %02d:%02d", tr(jobs[k].name), r / 60, r % 60);
      else snprintf(t, sizeof t, "%s", tr(jobs[k].name));
    }
    else if (jobs[k].st == JS_DONE) snprintf(t, sizeof t, "selesai, belum diambil");
    else snprintf(t, sizeof t, "kosong");
    infoSet(k ? IR_JDRY : IR_JWASH, t);
  }
  uint32_t sec = now / 1000;
  snprintf(t, sizeof t, "%lu h %02lu j %02lu m", (unsigned long)(sec / 86400), (unsigned long)(sec / 3600 % 24), (unsigned long)(sec / 60 % 60)); infoSet(IR_UP, t);
  snprintf(t, sizeof t, "%u KB (maks %u KB)", (unsigned)(ESP.getFreeHeap() / 1024), (unsigned)(ESP.getMaxAllocHeap() / 1024)); infoSet(IR_HEAP, t);
#if KIOSK_DEMO
  infoSet(IR_DEMO, cfg.demo ? "aktif, 1 dtk = 1 mnt" : "mati (durasi asli)");
#endif
  snprintf(t, sizeof t, "%d%%", cfg.bright); infoSet(IR_BRIGHT, t);
  if (infoBtnLbl) lv_label_set_text(infoBtnLbl, rv ? "Sembunyikan data sensitif" : "Tampilkan data sensitif (PIN)");
  if (infoBtnLbl) lv_obj_center(infoBtnLbl);
}

static lv_obj_t *buildInfo() {
  uint32_t t0 = millis();
  {
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    Serial.printf("INFO: build start (LVGL pool %u of %u B free, largest block %u)\n", (unsigned)mon.free_size, (unsigned)mon.total_size, (unsigned)mon.free_biggest_size);
  }
  memset(infoVal, 0, sizeof infoVal);
  infoBtnLbl = NULL;
  infoPoolOk = true;
  lv_obj_t *s = mkScreen(C_NAVY);
  mkHeader(s, SC_SETTINGS, NULL);
  lv_obj_t *t = mkLbl(s, "Info perangkat", &f_fredoka_28, C_WHITE);           // 58..93
  lv_obj_set_pos(t, 16, 58);
  infoList = mkBox(s, 12, 98, 296, 382, C_NAVY, 0);                           // 98..480, scrolls
  lv_obj_set_style_bg_opa(infoList, LV_OPA_TRANSP, 0);
  lv_obj_add_flag(infoList, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scroll_dir(infoList, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(infoList, LV_SCROLLBAR_MODE_OFF);

  lv_obj_t *btn = mkPill(infoList, "", 4, 0, 288, 40, C_TEAL, C_NAVY, &f_nunito_16, evtReveal, NULL);
  infoBtnLbl = lv_obj_get_child(btn, 0);
  int y = 48;
  lv_obj_t *card = NULL;
  int cy = 0, cardTop = 0;
  int built = 0;
  for (int i = 0; i < IR_COUNT; i++) {
    const InfoDef &d = INFO_DEF[i];
    {
      lv_mem_monitor_t mon;
      lv_mem_monitor(&mon);
      if (!infoMemRowFits(mon.free_biggest_size)) { Serial.printf("INFO: LVGL pool full, page cut after %d of %d rows (largest free block %u B)\n", built, (int)IR_COUNT, (unsigned)mon.free_biggest_size); break; }
    }
    built++;
    if (d.section) {
      if (card) { lv_obj_set_height(card, cy + 6); y = cardTop + cy + 6 + 8; }
      cardTop = y;
      card = mkBox(infoList, 4, cardTop, 288, 40, C_NAVY2, 18);
      lv_obj_t *st = mkLbl(card, d.section, &f_nunito_16, C_TEAL);
      lv_obj_set_pos(st, 14, 8);
      cy = 34;
    }
    lv_obj_t *k = mkLbl(card, d.key, &f_nunito_14, C_MUTED);
    lv_obj_set_pos(k, 14, cy + 1);
    lv_label_set_long_mode(k, LV_LABEL_LONG_DOT);
    lv_obj_set_size(k, 104, d.h > 24 ? d.h - 4 : 18);
    infoVal[i] = mkLbl(card, "", &f_nunito_14, C_WHITE);
    lv_obj_set_pos(infoVal[i], 120, cy + 1);
    lv_obj_set_width(infoVal[i], 160);
    lv_label_set_long_mode(infoVal[i], d.h > 24 ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
    lv_obj_set_height(infoVal[i], d.h - 4);
    cy += d.h;
  }
  if (card) lv_obj_set_height(card, cy + 6);
  y = cardTop + cy + 6 + 8;
  lv_obj_t *sp = mkBox(infoList, 0, y + 8, 4, 4, C_NAVY, 0);                  // scroll end spacer
  lv_obj_set_style_bg_opa(sp, LV_OPA_TRANSP, 0);
  infoRefresh();
  {
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    Serial.printf("INFO: build done in %lu ms, %d rows (LVGL pool peak %u of %u B, largest free block %u)\n", (unsigned long)(millis() - t0), built, (unsigned)mon.max_used, (unsigned)mon.total_size, (unsigned)mon.free_biggest_size);
  }
  return s;
}

// ============================== SCREEN: WEB FORM (how to open it from a PC / phone) ==============================
static lv_obj_t *webQrCard, *webQr, *webMsg, *webVal[4];
static char webQrLast[64];

static void webInfoRefresh() {
  bool up = WiFi.status() == WL_CONNECTED;
  char host[32], t[64];
  webHost(host, sizeof host);
  if (up) {
    snprintf(t, sizeof t, "http://%s/", WiFi.localIP().toString().c_str());
    if (strcmp(t, webQrLast)) { strlcpy(webQrLast, t, sizeof webQrLast); lv_qrcode_update(webQr, t, strlen(t)); }
    lv_obj_clear_flag(webQr, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(webMsg, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(webQr, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(webMsg, LV_OBJ_FLAG_HIDDEN);
    webQrLast[0] = 0;
  }
  snprintf(t, sizeof t, "%s.local", host);
  lv_label_set_text(webVal[0], up ? t : "-");
  lv_label_set_text(webVal[1], up ? WiFi.localIP().toString().c_str() : "-");
  lv_label_set_text(webVal[2], "admin");
  lv_label_set_text(webVal[3], strcmp(cfg.pin, "123456") ? "PIN admin" : "PIN admin (bawaan!)");
}

static lv_obj_t *buildWebInfo() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 4, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 22);
  mkHeader(s, SC_SETTINGS, NULL);
  lv_obj_t *t = mkLbl(s, "Form web", &f_fredoka_28, C_WHITE);                  // 58..93
  lv_obj_set_pos(t, 16, 58);
  webQrCard = mkBox(s, 85, 100, 150, 150, C_WHITE, 16);                       // 100..250
  webQr = lv_qrcode_create(webQrCard, 130, C_NAVY, C_WHITE);
  lv_obj_center(webQr);
  webMsg = mkLbl(webQrCard, "Wi-Fi belum\nterhubung", &f_nunito_16, C_NAVY);
  lv_obj_set_style_text_align(webMsg, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(webMsg);
  mkLblC(s, "Scan pakai HP di Wi-Fi yang sama,\nlalu isi kode dari dashboard", &f_nunito_14, C_LIGHT, 256, 290);   // 256..296
  lv_obj_t *card = mkBox(s, 12, 304, 296, 164, C_NAVY2, 18);                  // 304..468
  static const char *KEYS[4] = { "Alamat", "Alamat IP", "Login", "Kata sandi" };
  for (int i = 0; i < 4; i++) {
    lv_obj_t *k = mkLbl(card, KEYS[i], &f_nunito_14, C_MUTED);
    lv_obj_set_pos(k, 14, 12 + i * 26);
    webVal[i] = mkLbl(card, "", &f_nunito_14, C_WHITE);
    lv_label_set_long_mode(webVal[i], LV_LABEL_LONG_DOT);
    lv_obj_set_size(webVal[i], 168, 20);
    lv_obj_set_pos(webVal[i], 112, 12 + i * 26);
  }
  lv_obj_t *note = mkLbl(card, "Isi: ID outlet, set code, secret mesin,\npemilik, ID mesin, server API, URL OTA.", &f_nunito_14, C_LIGHT);
  lv_obj_set_pos(note, 14, 122);
  webQrLast[0] = 0;
  webInfoRefresh();
  return s;
}

// ============================== SCREEN: RELAY HEALTH CHECK ==============================
// Runs the health check of the serial link in both directions: 10 pings ESP32 -> controller (round-trip time), then the controller pings the
// ESP32 10 times (self-test), then the controller reports its counters. Result: one verdict plus a checklist.
enum HState : uint8_t { HS_WAIT, HS_OK, HS_WARN, HS_BAD, HS_NA };
struct HRow { HState st; char val[40]; };
#define H_ROWS 7
static lv_obj_t *hDot[H_ROWS], *hVal[H_ROWS], *hVerdict, *hSub, *hBtn, *hBtnLbl;
static HState hVerdictLast = HS_NA;

// verdict of the last finished test (for the Settings row)
static int hLastVerdict = -1;                       // -1 never run, 0 healthy, 1 attention, 2 problem
static const char *healthSummary() {
  if (rlHealthBusy()) return "menguji...";
  return hLastVerdict < 0 ? "belum diuji" : hLastVerdict == 0 ? "sehat" : hLastVerdict == 1 ? "perhatian" : "ada gangguan";
}

static void healthRows(HRow r[H_ROWS]) {
  bool fin = rh.state == RH_DONE;
  for (int i = 0; i < H_ROWS; i++) { r[i].st = HS_WAIT; strlcpy(r[i].val, "menunggu...", sizeof r[i].val); }
  // 1 serial link
  if (rh.linkFail || !rl.up || !rl.helloOk) { r[0].st = HS_BAD; strlcpy(r[0].val, "tidak terhubung", sizeof r[0].val); }
  else { r[0].st = HS_OK; snprintf(r[0].val, sizeof r[0].val, "OK · fw %s", rl.fw); }
  if (rh.linkFail) { for (int i = 1; i < H_ROWS; i++) { r[i].st = HS_NA; strlcpy(r[i].val, "-", sizeof r[i].val); } return; }
  // 2 ESP32 -> controller
  if (rh.pingSent) {
    snprintf(r[1].val, sizeof r[1].val, "%u/%u · %lu.%lu ms", rh.pingOk, rh.pingN, (unsigned long)(rh.rttAvgUs / 1000), (unsigned long)(rh.rttAvgUs / 100 % 10));
    if (rh.state == RH_PING && rh.pingSent < rh.pingN) r[1].st = HS_WAIT;
    else r[1].st = rh.pingOk == rh.pingN ? HS_OK : rh.pingOk * 10 >= rh.pingN * 7 ? HS_WARN : HS_BAD;
    if (rh.state == RH_PING && rh.pingSent >= rh.pingN && rh.pingOk < rh.pingN) r[1].st = HS_WAIT;
  }
  // 3 controller -> ESP32
  if (rh.stGot) {
    snprintf(r[2].val, sizeof r[2].val, "%u/%u · %lu ms", rh.stOk, rh.stN, (unsigned long)rh.stRttMs);
    r[2].st = rh.stOk == rh.stN ? HS_OK : rh.stOk * 10 >= rh.stN * 7 ? HS_WARN : HS_BAD;
  } else if (fin || rh.state == RH_QUERY) { r[2].st = HS_BAD; strlcpy(r[2].val, "tidak ada hasil", sizeof r[2].val); }
  // 4 corrupted frames (CRC errors) on either side
  if (rh.infoGot || fin) {
    snprintf(r[3].val, sizeof r[3].val, "ESP %lu · Relay %lu", (unsigned long)rl.rxBad, (unsigned long)rh.ctlBad);
    uint32_t b = rl.rxBad + rh.ctlBad;
    r[3].st = b == 0 ? HS_OK : b < 10 ? HS_WARN : HS_BAD;
  }
  // 5 last restart of the controller
  if (rl.rst[0]) {
    snprintf(r[4].val, sizeof r[4].val, "%s", !strcmp(rl.rst, "power") ? "nyala normal" : !strcmp(rl.rst, "pin") ? "tombol reset" : !strcmp(rl.rst, "iwdg") ? "watchdog!" : rl.rst);
    r[4].st = (!strcmp(rl.rst, "iwdg") || !strcmp(rl.rst, "wwdg")) ? HS_WARN : HS_OK;
  }
  // 6 frames seen by the controller
  if (rh.infoGot) { snprintf(r[5].val, sizeof r[5].val, "rx %lu · tx %lu", (unsigned long)rh.ctlRx, (unsigned long)rh.ctlTx); r[5].st = HS_OK; }
  else if (fin) { r[5].st = HS_BAD; strlcpy(r[5].val, "tidak ada laporan", sizeof r[5].val); }
  // 7 sensors (optional)
  if (rh.infoGot || fin) {
    if (rh.vddMv > 0) {
      snprintf(r[6].val, sizeof r[6].val, "%d.%02d V · %d C", rh.vddMv / 1000, rh.vddMv / 10 % 100, rh.tempC);
      r[6].st = (rh.vddMv < 2800 || rh.vddMv > 3600 || rh.tempC > 85) ? HS_WARN : HS_OK;
    } else { r[6].st = HS_NA; strlcpy(r[6].val, "tidak tersedia", sizeof r[6].val); }
  }
}

static lv_color_t hCol(HState st) {
  return st == HS_OK ? C_MINT : st == HS_WARN ? C_ORANGE : st == HS_BAD ? lv_color_hex(0xFF6B6B) : st == HS_NA ? C_MUTED : C_NAVY3;
}

static void healthRefresh() {
  HRow r[H_ROWS];
  healthRows(r);
  int bad = 0, warn = 0, wait = 0;
  for (int i = 0; i < H_ROWS; i++) {
    lv_obj_set_style_bg_color(hDot[i], hCol(r[i].st), 0);
    if (strcmp(lv_label_get_text(hVal[i]), tr(r[i].val))) lv_label_set_text(hVal[i], r[i].val);
    lv_obj_set_style_text_color(hVal[i], r[i].st == HS_WAIT ? C_MUTED : C_WHITE, 0);
    bad += r[i].st == HS_BAD; warn += r[i].st == HS_WARN; wait += r[i].st == HS_WAIT;
  }
  bool busy = rlHealthBusy();
  const char *v; lv_color_t col; const char *sub;
  if (busy) { v = "Menguji..."; col = C_TEAL; sub = rh.state == RH_PING ? "ESP32 ping ke kontroler" : rh.state == RH_SELFTEST ? "Kontroler ping ke ESP32" : "meminta laporan kontroler"; }
  else if (rh.linkFail || r[0].st == HS_BAD) { v = "GANGGUAN"; col = hCol(HS_BAD); sub = "Relay tidak menjawab, cek kabel"; hLastVerdict = 2; }
  else if (bad) { v = "GANGGUAN"; col = hCol(HS_BAD); sub = "ada pemeriksaan yang gagal"; hLastVerdict = 2; }
  else if (warn) { v = "PERHATIAN"; col = hCol(HS_WARN); sub = "jalan, tapi ada yang perlu dicek"; hLastVerdict = 1; }
  else { v = "SEHAT"; col = hCol(HS_OK); sub = "koneksi dua arah baik"; hLastVerdict = 0; }
  if (strcmp(lv_label_get_text(hVerdict), tr(v))) lv_label_set_text(hVerdict, v);
  lv_obj_set_style_text_color(hVerdict, col, 0);
  if (strcmp(lv_label_get_text(hSub), tr(sub))) lv_label_set_text(hSub, sub);
  lv_obj_set_style_bg_color(hBtn, busy ? C_NAVY3 : C_TEAL, 0);
  lv_obj_set_style_text_color(hBtnLbl, busy ? C_MUTED : C_NAVY, 0);
}

static void evtHealthRun(lv_event_t *) { if (!rlHealthBusy()) rlHealthStart(); }

static lv_obj_t *buildHealth() {
  lv_obj_t *s = mkScreen(C_NAVY);
  mkHeader(s, SC_SETTINGS, NULL);
  lv_obj_t *t = mkLbl(s, "Kesehatan relay", &f_fredoka_28, C_WHITE);           // 58..93
  lv_obj_set_pos(t, 16, 58);
  lv_obj_t *vb = mkBox(s, 15, 100, 290, 62, C_NAVY2, 18);                      // 100..162
  hVerdict = mkLbl(vb, "", &f_fredoka_28, C_TEAL);
  lv_obj_set_style_text_align(hVerdict, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(hVerdict, LV_LABEL_LONG_CLIP);
  lv_obj_set_size(hVerdict, 270, 34);
  lv_obj_set_pos(hVerdict, 10, 2);
  hSub = mkLbl(vb, "", &f_nunito_14, C_LIGHT);
  lv_obj_set_style_text_align(hSub, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(hSub, LV_LABEL_LONG_CLIP);
  lv_obj_set_size(hSub, 270, 20);
  lv_obj_set_pos(hSub, 10, 36);
  static const char *NAMES[H_ROWS] = { "Koneksi serial", "Ping ke relay", "Ping dari relay", "Frame rusak", "Restart relay", "Frame relay", "Sensor MCU" };
  lv_obj_t *card = mkBox(s, 15, 170, 290, 7 * 36 + 12, C_NAVY2, 18);          // 170..434
  for (int i = 0; i < H_ROWS; i++) {
    int y = 8 + i * 36;
    hDot[i] = mkBox(card, 14, y + 12, 12, 12, C_NAVY3, LV_RADIUS_CIRCLE);
    lv_obj_t *k = mkLbl(card, NAMES[i], &f_nunito_14, C_MUTED);
    lv_label_set_long_mode(k, LV_LABEL_LONG_DOT);
    lv_obj_set_size(k, 128, 18);
    lv_obj_set_pos(k, 34, y + 9);
    hVal[i] = mkLbl(card, "", &f_nunito_14, C_WHITE);
    lv_label_set_long_mode(hVal[i], LV_LABEL_LONG_DOT);
    lv_obj_set_size(hVal[i], 118, 18);
    lv_obj_set_style_text_align(hVal[i], LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(hVal[i], 160, y + 9);
  }
  hBtn = mkPill(s, "Uji ulang", 15, 442, 290, 34, C_TEAL, C_NAVY, &f_fredoka_20, evtHealthRun, NULL);    // 442..476
  hBtnLbl = lv_obj_get_child(hBtn, 0);
  rlHealthStart();
  healthRefresh();
  return s;
}

// ============================== SCREEN: OTA UPDATE ==============================
static lv_obj_t *otaBar, *otaPct, *otaMsg;
static bool otaStarted = false, otaForceInstall = false;
static uint32_t otaErrAt = 0;

static lv_obj_t *buildOta() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 6, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 5000, 9000, 10, 26);
  lv_obj_t *mk = mkImg(s, &brand_mark_l, 120, 62, C_TEAL);                             // 62..172, bobs gently
  animStart(mk, posYCb, 62, 70, 1400, 0, true, 1400);
  mkLblC(s, "Memperbarui\nfirmware", &f_fredoka_28, C_WHITE, 190);                     // 190..260
  char v[48];
  snprintf(v, sizeof v, "v%s  >  v%s", FW_VERSION, ota.latest);
  mkLblC(s, v, &f_nunito_16, C_TEAL, 268);                                             // 268..291
  otaBar = lv_bar_create(s);                                                           // 312..326
  lv_obj_set_size(otaBar, 240, 14);
  lv_obj_set_pos(otaBar, 40, 312);
  lv_bar_set_range(otaBar, 0, 100);
  lv_obj_set_style_bg_color(otaBar, C_NAVY3, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(otaBar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(otaBar, C_TEAL, LV_PART_INDICATOR);
  lv_obj_set_style_radius(otaBar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
  lv_obj_set_style_radius(otaBar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
  otaPct = mkLblC(s, "0%", &f_fredoka_36, C_WHITE, 338);                               // 338..383
  otaMsg = mkLblC(s, "Jangan matikan daya.\nMesin akan menyala ulang sendiri.", &f_nunito_14, C_LIGHT, 400);   // 400..440
  otaStarted = false;
  otaErrAt = 0;
  return s;
}

// install gate: idle screen (checked by the caller), no cycle running, nobody touched the kiosk for 5 min, enough heap. Any time of day:
// an update is only ever installed on a kiosk an admin assigned it to.
static bool otaGate(uint32_t now) {
  if (anyJobRunning()) return false;   // never reboot in the middle of a paid cycle (also when forced)
  if (otaForceInstall) return true;
  if (now - lastActMs < 300000UL) return false;
  if (otaHeapOk(ESP.getFreeHeap(), ESP.getMaxAllocHeap())) {   // room for the download's TLS session (ota_policy.h)
    if (ota.msg[0]) ota.msg[0] = 0;
    return true;
  }
  otaMakeRoom();                                        // not yet: the Machine API connection lets go of its memory (it comes back after the update check)
  strlcpy(ota.msg, "menunggu memori", sizeof ota.msg);  // the Info page says so
  static uint32_t said = 0;
  if (now - said > 30000UL) { said = now; Serial.printf("OTA: install waits for memory (free %u, largest block %u; needs free >= %lu and blk >= %lu)\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (unsigned long)OTA_MIN_FREE, (unsigned long)OTA_MIN_BLOCK); }
  return false;
}
static void startOtaFlow() {
  otaForceInstall = false;
  if (!cfgFlushVerify()) {                          // never update unless the settings are safely stored
    strlcpy(ota.msg, "gagal menyimpan pengaturan", sizeof ota.msg);
    ota.state = OTA_ERROR;
    return;
  }
  setRelays(false, false);
  rlAllOff();
  showScreen(SC_OTA);
}

// ============================== SCREEN: RELAY TEST (installer) ==============================
// Switches the 4 relays one by one (20 s safety timer, refreshed while this page is open) and shows the two power meters.
static lv_obj_t *rtBtn[4], *rtName[4], *rtState[4], *rtStatus, *rtMeter[2];
static uint8_t rtWant = 0;
static uint8_t rtAddr = 0;                 // meter address just sent (0 = none), for the message on the status line
static uint32_t rtAddrAt = 0;

static void rtMeterText(int k) {
  const RlMeter &m = rlMeters[k];
  char t[64];
  if (m.live)
    snprintf(t, sizeof t, "%u V · %lu.%02lu A · %lu W · %lu.%lu kWh", (unsigned)((m.decivolts + 5) / 10),
             (unsigned long)(m.milliamps / 1000), (unsigned long)(m.milliamps % 1000 / 10), (unsigned long)((m.deciwatts + 5) / 10),
             (unsigned long)(m.wattHours / 1000), (unsigned long)(m.wattHours % 1000 / 100));
  else snprintf(t, sizeof t, "%s", tr("tidak menjawab"));
  lv_label_set_text(rtMeter[k], t);
  lv_obj_set_style_text_color(rtMeter[k], m.live ? C_TXT : C_MUTED, 0);
}

static void rtUpdate() {
  char t[96];
  bool bad = !rl.helloOk;
  if (rl.helloOk && rtAddr && millis() - rtAddrAt < 5000) {
    bad = rl.lastErr[0] != 0;
    if (!strcmp(rl.lastErr, "two_meters")) snprintf(t, sizeof t, "%s", tr("Gagal: lepas satu meter dulu"));
    else if (bad) snprintf(t, sizeof t, "Gagal: %s", rl.lastErr);
    else snprintf(t, sizeof t, "%s", tr(rtAddr == 1 ? "Dikirim: meter ini jadi meter cuci" : "Dikirim: meter ini jadi meter kering"));
  }
  else if (rl.helloOk) snprintf(t, sizeof t, "Kontroler terhubung  ·  fw %s", rl.fw);
  else if (rl.up) snprintf(t, sizeof t, "Kontroler menjawab, menyambung...");
  else snprintf(t, sizeof t, "Kontroler tidak terhubung");
  lv_label_set_text(rtStatus, t);
  lv_obj_set_style_text_color(rtStatus, bad ? lv_color_hex(0xFF6B6B) : C_MINT, 0);
  for (int i = 0; i < 4; i++) {
    bool on = rl.mask & (1u << i), want = rtWant & (1u << i);
    lv_obj_set_style_bg_color(rtBtn[i], on ? (i < 2 ? C_BLUE : C_ORANGE) : C_NAVY2, 0);
    lv_obj_set_style_text_color(rtName[i], on ? C_NAVY : C_TXT, 0);
    lv_obj_set_style_text_color(rtState[i], on ? C_NAVY : C_MUTED, 0);
    lv_label_set_text(rtState[i], on ? "HIDUP" : (want ? "menunggu..." : "MATI"));
  }
  for (int k = 0; k < 2; k++) rtMeterText(k);
}
static void evtRt(lv_event_t *e) {
  uint8_t bit = (uint8_t)(1u << (int)(intptr_t)lv_event_get_user_data(e));
  if (rtWant & bit) { rtWant &= (uint8_t)~bit; rlRelay(0, bit, 0); }
  else { rtWant |= bit; rlRelay(bit, 0, 20); }
  rtUpdate();
}
static void evtRtOff(lv_event_t *) { rtWant = 0; rlAllOff(); rtUpdate(); }
static void evtRtAddr(lv_event_t *e) {
  rtAddr = (uint8_t)(intptr_t)lv_event_get_user_data(e);
  rtAddrAt = millis();
  rlMeterAddr(rtAddr);
  rtUpdate();
}

static lv_obj_t *buildRelayTest() {
  lv_obj_t *s = mkScreen(C_NAVY);
  mkHeader(s, SC_SETTINGS, NULL);
  lv_obj_t *t = mkLbl(s, "Tes relay", &f_fredoka_28, C_WHITE);                       // 58..93
  lv_obj_set_pos(t, 16, 58);
  rtStatus = mkLbl(s, "", &f_nunito_14, C_MUTED);                                     // 96..116
  lv_label_set_long_mode(rtStatus, LV_LABEL_LONG_DOT);
  lv_obj_set_size(rtStatus, 290, 20);
  lv_obj_set_pos(rtStatus, 16, 96);
  lv_obj_t *g1 = mkLbl(s, "Relay 1-2", &f_nunito_14, C_MUTED);                         // 120..140
  lv_obj_set_pos(g1, 16, 120);
  lv_obj_t *g2 = mkLbl(s, "Relay 3-4", &f_nunito_14, C_MUTED);
  lv_obj_set_pos(g2, 166, 120);
  for (int i = 0; i < 4; i++) {                                                       // rows 142..278
    int col = i / 2, row = i % 2;
    rtBtn[i] = mkClickBox(s, 15 + col * 150, 142 + row * 72, 140, 64, C_NAVY2, 16, evtRt, (void *)(intptr_t)i);
    char n[12];
    snprintf(n, sizeof n, "Relay %d", i + 1);          // (what a relay presses is the kiosk's business: BTN_POWER_CH / BTN_PLAY_CH)
    rtName[i] = mkLbl(rtBtn[i], n, &f_fredoka_20, C_WHITE);
    lv_obj_set_pos(rtName[i], 14, 6);
    rtState[i] = mkLbl(rtBtn[i], "MATI", &f_nunito_14, C_MUTED);
    lv_obj_set_pos(rtState[i], 14, 36);
  }
  for (int k = 0; k < 2; k++) {                                                       // meters: 284..372
    lv_obj_t *box = mkBox(s, 15, 284 + k * 46, 290, 42, C_NAVY2, 12);
    lv_obj_t *h = mkLbl(box, k ? "Meter kering" : "Meter cuci", &f_nunito_14, k ? C_ORANGE : C_BLUE);
    lv_obj_set_pos(h, 10, 2);
    rtMeter[k] = mkLbl(box, "", &f_nunito_14, C_MUTED);
    lv_obj_set_pos(rtMeter[k], 10, 21);
  }
  lv_obj_t *hint = mkLbl(s, "Atur alamat: sambungkan 1 meter saja", &f_nunito_14, C_MUTED);   // 376..396
  lv_obj_set_pos(hint, 16, 376);
  mkPill(s, "Jadikan cuci", 15, 398, 140, 30, C_NAVY2, C_WHITE, &f_nunito_14, evtRtAddr, (void *)(intptr_t)1);   // 398..428
  mkPill(s, "Jadikan kering", 165, 398, 140, 30, C_NAVY2, C_WHITE, &f_nunito_14, evtRtAddr, (void *)(intptr_t)2);
  mkPill(s, "Semua mati", 15, 432, 290, 40, lv_color_hex(0xFF6B6B), C_WHITE, &f_fredoka_20, evtRtOff, NULL);   // 432..472
  rtAddr = 0;
  rtWant = 0;
  rtUpdate();
  return s;
}

// ============================== SCREEN SWAP + BACKLIGHT FADE ==============================
typedef lv_obj_t *(*BuildFn)();
static const BuildFn BUILDERS[SC_COUNT] = { buildIdle, buildService, buildCycle, buildPay, buildSuccess, buildRun, buildDone,
                                          buildPin, buildSettings, buildWifi, buildEdit, buildOta,
#if KIOSK_DEMO
                                          buildMask, buildPhone, buildCheck, buildOtp, buildMemberHome, buildRelayTest, buildInfo, buildWebInfo, buildHealth, buildAbout };
#else
                                          buildRelayTest, buildInfo, buildWebInfo, buildHealth, buildAbout };
#endif

static int blDummy = 0;

static void blCb(void *, int32_t v) { ledcWrite(BL_CH, v); }
static void blAnim(int from, int to, uint32_t t, lv_anim_ready_cb_t ready) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, &blDummy);
  lv_anim_set_exec_cb(&a, blCb);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_time(&a, t);
  if (ready) lv_anim_set_ready_cb(&a, ready);
  lv_anim_start(&a);
}

static void swapNow(Scr id, bool first) {
  wfBar[0] = NULL;                                      // the old page's Wi-Fi sign goes away with it; the new page makes its own
#if !KIOSK_DEMO
  if (curScr == SC_PAY && id != SC_PAY && id != SC_SUCCESS) mapiPayCancel();         // the customer left: the backend cancels the order
  if (curScr == SC_SUCCESS && id != SC_SUCCESS) mapiPayForget();
#endif
  if (curScr == SC_IDLE && id != SC_IDLE) homeStop();
  if (curScr == SC_RTEST && id != SC_RTEST) { rtWant = 0; rlAllOff(); }
  if (curScr == SC_INFO && id != SC_INFO) { infoList = NULL; if (id != SC_PIN) infoRevealUntil = 0; }
  pool ^= 1;
  nBubs = nWaves = nDrums = 0;
  lv_obj_t *old = lv_scr_act(), *blank = NULL;
  if (!first && old) { blank = lv_obj_create(NULL); lv_scr_load(blank); lv_obj_del(old); }     // the old page goes first: two pages never sit in memory together
  lv_obj_t *n = BUILDERS[id]();
  curScr = id;
  if (id == SC_SETTINGS || id == SC_WIFI || id == SC_EDIT || id == SC_WEB) webStart(); else webStop();
  if (id != SC_PIN) pinReveal = pinPause = false;
#if KIOSK_DEMO
  if (id == SC_IDLE) { infoRevealUntil = 0; memberReset(); }
#else
  if (id == SC_IDLE) infoRevealUntil = 0;
#endif
  if (id == SC_SUCCESS) ledFlash(LC_GREEN, 3);
  else if (id == SC_DONE) ledFlash(LC_GREEN, 5);
  lv_scr_load(n);
  if (blank) lv_obj_del(blank);
}

static void fadeInTimer(lv_timer_t *) { blAnim(0, blMax, 180, NULL); }     // first start only: the backlight comes up
// Page changes are instant and have no animation that could get lost: showScreen() only notes the wish (the first one of a loop turn),
// loop() builds it once LVGL's callbacks are over (deleting the page whose button was touched is then safe).
static void showScreen(Scr id) {
  if (swapPending) return;                                // the first request of a loop turn wins (as the old transition did)
  pendingScr = id;
  swapPending = true;
  lastActMs = millis();
}
static void swapTick() {
  if (!swapPending) return;
  swapPending = false;
  Scr id = pendingScr;
  swapNow(id, false);
  if (id == SC_IDLE) homeRestart();
}

// ============================== MAIN TICK ==============================
#if !KIOSK_DEMO
static bool labelDirty = false;       // the kiosk's name changed: the pages that show it are drawn again
// What the backend sends and wants to know, every tick: commands to run, new programs, and the machines' state for the heartbeat.
static void backendTick(uint32_t now) {
  backendPump(now);
  optsFromBackend();
  static uint32_t last = 0;
  if (now - last < 1000UL) return;
  last = now;
  char lb[24];                                      // the kiosk's name from the backend: kept, shown at the top right of the pages
  mapiKioskLabel(lb, sizeof lb);
  if (lb[0] && strcmp(lb, cfg.label)) {
    strlcpy(cfg.label, lb, sizeof cfg.label);
    updateMachineName();
    saveCfg();
    labelDirty = true;
  }
  for (int k = 0; k < 2; k++) mapiSetRunCmd(k, jobs[k].st == JS_RUN ? jobs[k].cmdId : "");
  for (int k = 0; k < 2; k++)
    mapiSetState(k, jobs[k].st == JS_RUN ? (jobPause[k].paused ? "paused" : "running") : (!controllerReady() ? "error" : (payWaiting(k) ? "awaiting_payment" : "idle")));
  mapiSuspend(otaNetBusy());           // an update check or download needs the memory of the connection
}
#endif

static void wifiWatch(uint32_t now) {
  static uint32_t downSince = 0;
  if (!cfg.ssid[0] || WiFi.status() == WL_CONNECTED) { downSince = 0; return; }
  if (!downSince) downSince = now;
  bool web = curScr == SC_SETTINGS || curScr == SC_WIFI || curScr == SC_EDIT || curScr == SC_WEB;
  if (!web && now - downSince > 60000UL && now - wifiAttemptMs > 60000UL) { Serial.println("WIFI: no network for a minute, connecting again"); wifiConnect(); }
}

// Last resorts, once a second: a kiosk that has no memory left for a long time, or whose backend task hangs, starts again (running cycles resume from the saved state).
static void guardTick(uint32_t now) {
  static uint32_t lowSince = 0, memLog = 0;
  if (now - memLog >= 30000UL) {                                       // memory on the serial log: the heap (network, Wi-Fi) and LVGL's own pool (pages)
    memLog = now;
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    Serial.printf("MEM heap free=%u min=%u blk=%u | lvgl %u%% used, peak %u of %u B | scr=%d\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
                  (unsigned)ESP.getMaxAllocHeap(), (unsigned)mon.used_pct, (unsigned)mon.max_used, (unsigned)(mon.total_size), (int)curScr);
  }
  // No memory left: a restart is the last resort, and never early in the middle of a cycle or a payment (those get ten times longer to recover).
  if (ESP.getFreeHeap() < 12000) {
    if (!lowSince) lowSince = now;
    else {
      bool busy = anyJobRunning()
#if !KIOSK_DEMO
                  || mapiPayOpen()
#endif
                  ;
      if (now - lowSince > (busy ? 200000UL : 20000UL)) { Serial.printf("MEM: no memory for %u s, restarting\n", (unsigned)((now - lowSince) / 1000)); sysRestart("no free memory"); }
    }
  } else lowSince = 0;
#if !KIOSK_DEMO
  // One network call that does not return (mbedtls / lwip hang): replace the network task only. The screens, the cycles and the payment page go on;
  // a payment that was being created shows "try again". Restarting the whole kiosk is possible only after several useless replacements in a row,
  // and never while a cycle runs or a payment is open (mapiRebootAllowed).
  if (mapiStallDecide(mapiStalledMs()) == MSA_RESTART_WORKER) {
    Serial.printf("API: a network call (%u: 1 connect, 2 send, 3 receive) has not returned for %u s: replacing the network task only (heap free %u, blk %u)\n",
                  (unsigned)mapiStalledOp(), (unsigned)(mapiStalledMs() / 1000), (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
    mapiRestartWorker();
  }
  static uint32_t rebootAsk = 0;
  MapiRebootInput ri = { mapiRestartsInARow(), anyJobRunning(), mapiPayOpen(), now, rebootAsk };
  if (mapiRebootAllowed(ri)) { rebootAsk = now ? now : 1; sysRestart("network task keeps hanging"); }
#endif
}

static void appTick(lv_timer_t *) {
  uint32_t now = millis();
  jobsTick(now);                       // cycles keep running during screen swaps, payments, admin pages...
#if !KIOSK_DEMO
  backendTick(now);
#endif
  strlcpy(otaTel.machine, cfg.machineId, sizeof otaTel.machine);       // facts for the fleet dashboard heartbeat
  otaTel.relayOk = rl.up && rl.helloOk;
  otaTel.jobs = (jobs[0].st == JS_RUN ? 1 : 0) | (jobs[1].st == JS_RUN ? 2 : 0);
#if KIOSK_DEMO
  otaTel.screen = (uint8_t)curScr;
#else
  otaTel.screen = screenWireId(curScr);
#endif
  strlcpy(otaTel.relayFw, rl.fw, sizeof otaTel.relayFw);
  strlcpy(otaTel.relayRst, rl.rst, sizeof otaTel.relayRst);
  { static uint32_t lw = 0; if (now - lw > 1000) { lw = now; wifiIconUpdate(); wifiWatch(now); guardTick(now); } }
  if (cfgRebuild) { cfgRebuild = false; showScreen(SC_IDLE); return; }
#if !KIOSK_DEMO
  if (progsDirty) {                    // new programs: the pages that list them are drawn again, the others read the lists when they open
    progsDirty = false;
    if (curScr == SC_SERVICE || curScr == SC_CYCLE) { showScreen(curScr); return; }
  }
  if (labelDirty) {
    labelDirty = false;
    if (curScr == SC_SERVICE || curScr == SC_CYCLE || curScr == SC_RUN) { showScreen(curScr); return; }
  }
#endif
  otaTick(now, WiFi.status() == WL_CONNECTED, curScr == SC_IDLE);
  static OtaState lastOs = OTA_IDLE;
  static OtaState lastLog = (OtaState)255;
  if (ota.state != lastLog) { lastLog = ota.state; Serial.printf("OTA: state=%d latest=%s msg=%s url=%s\n", (int)ota.state, ota.latest, ota.msg, otaUrlEff()[0] ? otaUrlEff() : "(not set)"); }
  if (ota.state == OTA_ERROR && lastOs != OTA_ERROR) ledFlash(LC_RED, 3);
  lastOs = ota.state;
  switch (curScr) {
    case SC_IDLE: {
      static uint32_t lw = 0;
      if (now - lw > 1000) { lw = now; idleJobsUpdate(now); }
      if (otaUpdateReady() && otaGate(now)) startOtaFlow();
      break;
    }
    case SC_OTA: {
      if (!otaStarted) { otaStarted = true; otaInstall(); }
      static uint32_t lw = 0;
      if (now - lw > 250) {
        lw = now;
        lv_bar_set_value(otaBar, ota.progress, LV_ANIM_OFF);
        char pc[8];
        snprintf(pc, sizeof pc, "%u%%", (unsigned)ota.progress);
        lv_label_set_text(otaPct, pc);
        if (ota.state == OTA_ERROR) {
          char m[96];
          snprintf(m, sizeof m, "Gagal: %s\nMencoba lagi nanti.", tr(ota.msg));
          lv_label_set_text(otaMsg, m);
          lv_obj_set_style_text_color(otaMsg, lv_color_hex(0xFF6B6B), 0);
          if (!otaErrAt) otaErrAt = now;
          else if (now - otaErrAt > 6000) { otaErrAt = 0; otaAck(); showScreen(SC_IDLE); }
        } else if (otaStarted && ota.state == OTA_IDLE) {
          showScreen(SC_IDLE);
        } else {                                       // one clear line per phase: no frozen-looking 0%
          const char *phase = ota.state == OTA_VERIFYING ? "Memverifikasi firmware..." : (ota.progress == 0 ? "Menghubungkan ke server..." : "Mengunduh firmware...");
          char m[112];
          snprintf(m, sizeof m, "%s\n%s", tr(phase), tr("Jangan matikan daya."));
          lv_label_set_text(otaMsg, m);
        }
      }
      break;
    }
    case SC_ABOUT:
      if (now - lastActMs > IDLE_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    case SC_SERVICE:
      { static uint32_t lb = 0; if (now - lb > 1000) { lb = now; svcBadgeUpdate(now); } }
      if (now - lastActMs > IDLE_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    case SC_CYCLE:
      cycReadyRefresh();
#if KIOSK_DEMO
      if (now - lastActMs > IDLE_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    case SC_MASK:
    case SC_PHONE:
    case SC_MHOME:
      if (now - lastActMs > IDLE_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    case SC_CHECK:
      if (!chkFound && now - chkStart > 2800) checkFoundApply();
      if (now - lastActMs > IDLE_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    case SC_OTP:
      otpTick(now);
#endif
      if (now - lastActMs > IDLE_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    case SC_SETTINGS: {
      static uint32_t lw = 0, li = 0;
      static bool lastLink = false;
      if (now - li > 10000 || rl.helloOk != lastLink) { li = now; lastLink = rl.helloOk; settingsRefresh(); }
      if (webDirty) { webDirty = false; lastActMs = now; settingsRefresh(); }
      if (now - lw > 1000) {
        lw = now;
        char wt[48];
        webShort(wt, sizeof wt);
        if (strcmp(lv_label_get_text(setWebLbl), tr(wt))) lv_label_set_text(setWebLbl, wt);
        lv_label_set_text(setVal[4], healthSummary());
        endTick(now);
      }
      if (now - lastActMs > ADMIN_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    }
    case SC_INFO: {
      static uint32_t li = 0;
      if (now - li > 1000 || (infoRevealUntil && now >= infoRevealUntil)) {
        li = now;
        if (infoRevealUntil && now >= infoRevealUntil) infoRevealUntil = 0;
        infoRefresh();
      }
      if (now - lastActMs > ADMIN_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    }
    case SC_WEB: {
      static uint32_t lw2 = 0;
      if (now - lw2 > 1000) { lw2 = now; webInfoRefresh(); }
      if (webDirty) { webDirty = false; lastActMs = now; webInfoRefresh(); }
      if (now - lastActMs > ADMIN_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    }
    case SC_HEALTH: {
      static uint32_t lh = 0;
      static RlHealthState lastHs = RH_IDLE;
      if (now - lh > 250) { lh = now; healthRefresh(); }
      if (rh.state != lastHs) {
        lastHs = rh.state;
        if (rh.state == RH_DONE) {
          healthRefresh();
          Serial.printf("HEALTH: %s | esp->stm %u/%u avg %lu us | stm->esp %u/%u %lu ms | stm rx=%lu tx=%lu bad=%lu | esp bad=%lu | rst=%s\n", healthSummary(),
                        rh.pingOk, rh.pingN, (unsigned long)rh.rttAvgUs, rh.stOk, rh.stN, (unsigned long)rh.stRttMs, (unsigned long)rh.ctlRx,
                        (unsigned long)rh.ctlTx, (unsigned long)rh.ctlBad, (unsigned long)rl.rxBad, rl.rst);
        }
      }
      if (rlHealthBusy()) lastActMs = now;
      if (now - lastActMs > ADMIN_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    }
    case SC_PIN:
    case SC_EDIT:
      if (now - lastActMs > ADMIN_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    case SC_RTEST: {
      static uint32_t lu = 0, lk = 0, lm = 0;
      static uint8_t mn = 0;
      if (now - lm > 600) { lm = now; mn ^= 1; if (rl.helloOk) rlMeterAsk(mn + 1); }   // one meter at a time
      if (now - lu > 300) { lu = now; rtUpdate(); }
      if (now - lk > 8000) { lk = now; if (rtWant) rlRelay(rtWant, 0, 20); }     // keep the safety timer alive while the page is open
      if (now - lastActMs > ADMIN_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    }
    case SC_WIFI: {
      static uint32_t lw = 0;
      if (scanning) {
        int n = WiFi.scanComplete();
        if (n >= 0) {
          collectScan(n);
          Serial.printf("scan done: %d raw, %d listed\n", n, nScan);
          WiFi.scanDelete();
          scanning = false;
          lv_label_set_text(wifiScanLbl, "Cari jaringan");
          lv_obj_center(wifiScanLbl);
          buildScanRows();
        } else if (n == WIFI_SCAN_FAILED) {
          scanning = false;
          lv_label_set_text(wifiScanLbl, "Cari jaringan");
          lv_obj_center(wifiScanLbl);
        }
      }
      if (now - lw > 800) { lw = now; refreshWifiStatus(); }
      if (now - lastActMs > ADMIN_TIMEOUT_MS) showScreen(SC_IDLE);
      break;
    }
    case SC_PAY: {
#if KIOSK_DEMO
      uint32_t el = (now - payStartMs) / 1000;
      if (el >= PAY_SEC) { ledFlash(LC_RED, 3); showScreen(SC_IDLE); break; }
      int left = PAY_SEC - (int)el;
      if (left != payLastSec) {
        payLastSec = left;
        char tb[8];
        snprintf(tb, sizeof tb, "%d:%02d", left / 60, left % 60);
        lv_label_set_text(payTime, tb);
        lv_arc_set_value(payArc, left * 1000 / PAY_SEC);
      }
#else
      payTick(now);
#endif
      break;
    }
    case SC_SUCCESS:
      sucTick(now);
#if KIOSK_DEMO
      if (now - payStartMs > SUCCESS_AUTO_MS) goRun();
#else
      if (now - payStartMs > SUCCESS_AUTO_MS && jobs[svc].st == JS_RUN) showScreen(SC_RUN);          // the START command began the cycle
      else if (now - payStartMs > 90000UL) showScreen(SC_IDLE);                                      // it has not come yet: the cycle begins whenever it does
#endif
      break;
    case SC_RUN:
      runTick(now);
      break;
    case SC_DONE:
      if (now - doneStartMs > DONE_AUTO_MS) showScreen(SC_IDLE);
      break;
    default:
      break;
  }
}

// ============================== SETTINGS FROM THE WEB FLASHER (USB serial) ==============================
// The page that installs the firmware sends the settings right after, so nothing has to be typed on the kiosk (provision.h).
static_assert(sizeof(Cfg::owner) == prov::MAX_NAME + 1 && sizeof(Cfg::ownerId) == prov::MAX_NAME + 1 && sizeof(Cfg::machineId) == prov::MAX_MID + 1 &&
              sizeof(Cfg::ssid) == prov::MAX_SSID + 1 && sizeof(Cfg::pass) == prov::MAX_PASS + 1 && sizeof(Cfg::apiUrl) == prov::MAX_APIURL + 1 &&
              sizeof(Cfg::apiKey) == prov::MAX_APIKEY + 1 && sizeof(Cfg::pin) > prov::PIN_DIGITS && sizeof(Cfg::otaUrl) == prov::MAX_OTAURL + 1 &&
              sizeof(Cfg::outletId) == prov::MAX_OUTLET + 1 && sizeof(Cfg::setCode) == prov::MAX_SETCODE + 1 &&
              sizeof(Cfg::secretW) == prov::SECRET_HEX + 1 && sizeof(Cfg::secretD) == prov::SECRET_HEX + 1,
              "provision.h limits must match the Cfg fields");
static prov::Session gProv;

static bool applyProvisioned() {
  char ssid[sizeof cfg.ssid], pass[sizeof cfg.pass];
  strlcpy(ssid, cfg.ssid, sizeof ssid);
  strlcpy(pass, cfg.pass, sizeof pass);
  gProv.forEach([](const char *key, const char *v) {
    for (const CfgStr &c : CFG_STR)
      if (!strcmp(key, c.key)) strlcpy(c.p, v, c.cap);
    if (!strcmp(key, "lang")) cfg.lang = (uint8_t)atoi(v);
    if (!strcmp(key, "theme")) cfg.theme = (uint8_t)atoi(v);
    if (!strcmp(key, "bright")) cfg.bright = (uint8_t)atoi(v);
#if KIOSK_DEMO
    if (!strcmp(key, "demo")) cfg.demo = atoi(v) != 0;
#endif
  });
  g_lang = cfg.lang;
  g_light = cfg.theme == 1;
  updateMachineName();
  applyBright();
  ledcWrite(BL_CH, blMax);
  bool saved = cfgFlushVerify();                              // written, read back and compared
  if (strcmp(ssid, cfg.ssid) || strcmp(pass, cfg.pass)) wifiConnect();
#if !KIOSK_DEMO
  backendConfigure();                                         // new credentials from the dashboard: the client starts over with them
#endif
  otaConfigure(otaUrlEff());
  Serial.println(saved ? "CFG: settings received over USB and saved" : "CFG: settings received over USB, but saving failed");
  ledFlash(saved ? LC_GREEN : LC_RED, 3);
  cfgRebuild = true;                                          // new language, theme and owner name: see appTick
  return saved;
}

// Which dashboard credentials the kiosk holds (bit 0 outlet, 1 set code, 2 washer secret, 3 dryer secret): all the page may learn about them.
static uint8_t credMask() {
  return (cfg.outletId[0] ? 1 : 0) | (cfg.setCode[0] ? 2 : 0) | (cfg.secretW[0] ? 4 : 0) | (cfg.secretD[0] ? 8 : 0);
}

static void onConfigFrame(const char *body) {
  prov::Info info = { FW_VERSION, WiFi.status() == WL_CONNECTED ? "ok" : (cfg.ssid[0] ? "wait" : "off"), credMask() };
  char out[160];
  prov::Action a = gProv.handle(body, millis(), cfg.pin, info, out, sizeof out);
  if (a == prov::APPLY) gProv.done(applyProvisioned(), out, sizeof out);
  if (a != prov::NONE) rlSendJson(out);
}

// ============================== SETUP / LOOP ==============================
#if DEBUG_KEYS
static void debugKey(char c);
#endif

void setup() {
  sysNvsInit();                    // the namespaces exist before anything reads them
  Serial.setRxBufferSize(1024);    // a settings frame from the web flasher is longer than the default 256 bytes while the screen is busy drawing
  Serial.begin(RELAY_LINK_BAUD);   // also the USB console: the serial monitor must use the same speed
  sysBootReport();
  otaBoot();
  Serial.printf("FW %s running from %s\n", FW_VERSION, esp_ota_get_running_partition()->label);
  spiffsOk = SPIFFS.begin(true);
  loadCfg();
  optsDefaults();
#if !KIOSK_DEMO
  backendConfigure();
  seenLoad();
#endif
  Serial.printf("reset reason: %d\n", (int)esp_reset_reason());
  Serial.printf("language: %s\n", cfg.lang ? "EN" : "ID");
  rlBegin(cfg.machineId, FW_VERSION);
  rlSetConfigHandler(onConfigFrame);
#if DEBUG_KEYS
  rlSetDebugHandler(debugKey);
#endif
  offFlagLoad();
  pauseLoad();
  jobsRestore();
#if !KIOSK_DEMO
  backendBoot();
#endif
  otaConfigure(otaUrlEff());

#if RELAY_WASH_PIN >= 0
  pinMode(RELAY_WASH_PIN, OUTPUT);
#endif
#if RELAY_DRY_PIN >= 0
  pinMode(RELAY_DRY_PIN, OUTPUT);
#endif
  setRelays(false, false);

  tft.init();
  tft.setRotation(0);
  tft.fillScreen(TFT_BLACK);
  tft.initDMA();
  tft.startWrite();                                   // keep the display transaction open; flush only waits for the previous DMA

  ledcSetup(BL_CH, 5000, 8);
  ledcAttachPin(BL_PIN, BL_CH);
  ledcWrite(BL_CH, 0);
  ledInit();

  gtInit();

  lv_init();
  buf1 = (lv_color_t *)heap_caps_malloc(SCREEN_W * DRAW_LINES * sizeof(lv_color_t), MALLOC_CAP_DMA);
  buf2 = (lv_color_t *)heap_caps_malloc(SCREEN_W * DRAW_LINES * sizeof(lv_color_t), MALLOC_CAP_DMA);
  if (!buf1 || !buf2) { Serial.println("FATAL: draw buffers"); delay(1000); sysRestart("no memory for the draw buffers"); }
  lv_disp_draw_buf_init(&drawBuf, buf1, buf2, SCREEN_W * DRAW_LINES);
  lv_disp_drv_init(&dispDrv);
  dispDrv.hor_res = SCREEN_W;
  dispDrv.ver_res = SCREEN_H;
  dispDrv.flush_cb = dispFlush;
  dispDrv.monitor_cb = monCb;
  dispDrv.draw_buf = &drawBuf;
  lv_disp_drv_register(&dispDrv);

  lv_indev_drv_init(&indevDrv);
  indevDrv.type = LV_INDEV_TYPE_POINTER;
  indevDrv.read_cb = touchRead;
  lv_indev_drv_register(&indevDrv);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  wifiAttemptMs = millis();
  wifiConnect();
#if !KIOSK_DEMO
  mapiBegin();                                   // the network task of the Machine API client
#endif

  swapNow(SC_IDLE, true);
  lv_timer_create(appTick, 100, NULL);
  lv_timer_t *t = lv_timer_create(fadeInTimer, 250, NULL);
  lv_timer_set_repeat_count(t, 1);
  lastActMs = millis();
  esp_task_wdt_init(WDT_SECONDS, true);          // last: SPIFFS formatting / LED self-test above may take a while
  esp_task_wdt_add(NULL);
}

#if DEBUG_KEYS
static void debugKey(char c) {
  {
    if (c >= '0' && c <= '9') {
      showScreen((Scr)(c - '0'));
    } else if (c == 'w') { svc = 0; pick = 1; goRun(); }
    else if (c == 'd') { svc = 1; pick = 1; goRun(); }
#if KIOSK_DEMO
    else if (c == 'a') showScreen(SC_MASK);
    else if (c == 'f') { memberBack = SC_IDLE; showScreen(SC_PHONE); }
    else if (c == 'k') { strlcpy(mDigits, "81234567890", sizeof mDigits); showScreen(SC_CHECK); }
    else if (c == 'l') { strlcpy(mDigits, "81234567890", sizeof mDigits); showScreen(SC_OTP); }
    else if (c == 'h') { memberActive = true; showScreen(SC_MHOME); }
#endif
    else if (c == 'o') { otaForceCheck(); Serial.println("OTA: forced check"); }
    else if (c == 'O') { otaForceInstall = true; Serial.println("OTA: gate bypassed"); }
    else if (c == 'e') openEdit("Pemilik", "Nama pemilik atau usaha", cfg.owner, sizeof cfg.owner, false, false, 0, SC_SETTINGS, onCfgSaved);
    else if (c == 'p') openEdit("PIN admin", "Tepat 6 angka", cfg.pin, 7, true, true, 6, SC_SETTINGS, onCfgSaved);
    else if (c == 'S' && curScr == SC_WIFI) { evtScan(NULL); Serial.println("scan started"); }
    else if (c == 'r') { rlRelay((rl.mask & 1) ? 0 : 1, (rl.mask & 1) ? 1 : 0, 10); Serial.println("relay 1 toggled"); }
    else if (c == 'x') { rlAllOff(); Serial.println("all relays off"); }
    else if (c == 't') { showScreen(SC_RTEST); }
    else if (c == 'L') { cfg.lang ^= 1; g_lang = cfg.lang; updateMachineName(); saveCfg(); Serial.printf("language: %s\n", cfg.lang ? "EN" : "ID"); showScreen(SC_IDLE); }
    else if (c == 'I') showScreen(SC_INFO);
    else if (c == 'W') showScreen(SC_WEB);
    else if (c == 'H') showScreen(SC_HEALTH);
  }
}
#endif

void loop() {
  esp_task_wdt_reset();
  static uint32_t last = millis(), perfLast = millis();
  uint32_t now = millis();
  lv_tick_inc(now - last);
  last = now;
  uint32_t th = micros();
  uint32_t d = lv_timer_handler();
  swapTick();
  th = micros() - th;
  perfHandlerUs += th; if (th > perfHandlerMax) perfHandlerMax = th; perfLoops++;
  ledTick(now);
  webTick();
  otaHealthTick(now);
  rlTick(now);
  if (now - perfLast >= 2000) {
    if (perfN) Serial.printf("scr=%d frames/s=%lu kpx/frame=%lu | handler avg=%luus max=%luus | dmaWait=%luus/frame | loops/s=%lu\n", (int)curScr,
                             (unsigned long)(perfN * 1000UL / (now - perfLast)), (unsigned long)(perfPx / perfN / 1000),
                             (unsigned long)(perfHandlerUs / (perfLoops ? perfLoops : 1)), (unsigned long)perfHandlerMax,
                             (unsigned long)(perfWaitUs / perfN), (unsigned long)(perfLoops * 1000UL / (now - perfLast)));
    if (perfN) Serial.printf("   flush cpu total=%luus/frame\n", (unsigned long)(perfFlushUs / perfN));      // perfN is 0 when no frame was drawn in the window: dividing by it panicked (IntegerDivideByZero)
    perfN = perfT = perfPx = 0; perfFlushUs = 0; perfWaitUs = perfHandlerUs = perfHandlerMax = perfLoops = 0;
    perfLast = now;
  }
  delay(d > 5 ? 5 : (d ? d : 1));
}
