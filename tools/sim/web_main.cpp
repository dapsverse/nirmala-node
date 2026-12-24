// Browser build of the kiosk simulator: the REAL kiosk UI (esp32-kiosk/src/main.cpp) + LVGL compiled to WebAssembly
// by the OTA dashboard (ota-server/scripts/preview-build.sh). Same stubs as sim_main.cpp (no hardware); the page drives it:
//   sim_init(lang, theme)  boot the kiosk      sim_frame(dtMs)  run the UI     sim_pixels()  RGBA framebuffer 320x480
//   sim_touch(x, y, down)  mouse / finger      sim_scene(n)     jump to a screen with demo data (names: sim_scene_names())
// Not part of any firmware.
#include <emscripten.h>
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <SPIFFS.h>
#include <esp_ota_ops.h>
#include "version.h"
#include "ota.h"
#include "relay_link.h"

uint32_t g_ms = 100000;
SerialStub Serial;
TwoWireStub Wire;
WiFiStub WiFi;
MDNSStub MDNS;
SPIFFSStub SPIFFS;
std::map<std::string, std::string> g_nvs;
uint8_t g_fb[320 * 480 * 3];
OtaInfo ota;
OtaTelemetry otaTel;
RelayLink rl;
RlHealth rh;

void otaBoot() {} void otaHealthTick(uint32_t) {} void otaConfigure(const char *) {} void otaTick(uint32_t, bool, bool) {}
void otaMakeRoom() {} bool otaUpdateReady() { return false; } void otaInstall() {} void otaAck() {} void otaForceCheck() {} bool otaInWindow() { return false; }
void otaStatusText(char *o, size_t n) { strlcpy(o, "terbaru", n); }
bool otaLastUpdate(uint32_t *e, char *v, size_t n) { *e = 1794000000UL; strlcpy(v, "1.1.0", n); return true; }
void rlBegin(const char *, const char *) {} void rlTick(uint32_t) {} void rlSetDebugHandler(void (*)(char)) {} void rlSetConfigHandler(void (*)(const char *)) {} void rlSendJson(const char *) {}
static uint8_t g_cmdOn = 0; static int g_allOff = 0;
bool rlRelay(uint8_t on, uint8_t, uint16_t) { g_cmdOn = on; return true; } void rlHealthStart() {}
bool rlAllOff() { g_cmdOn = 0; g_allOff++; return true; } bool rlStatus() { return true; }
RlMeter rlMeters[2]; void rlMeterAsk(uint8_t) {} bool rlMeterAddr(uint8_t) { return true; }

// The kiosk firmware has no QRIS of its own (the payment backend gives one per order). The preview plays that backend (sim_backend.h: the kiosk's real
// Machine API client against a fake Nirmala server): it is online, and the order's QR is a made-up one (fake_qris.h), so that
// tools/dashboard-shots/sheets.py (which fails the run if any published frame decodes to anything else) can still check that no real merchant's code is ever published.
#include "sim_backend.h"
#include "../../esp32-kiosk/src/main.cpp"
#include "../../esp32-kiosk/src/i18n.cpp"

// ---- pointer input: a second LVGL pointer device fed by the page (the kiosk's own touch driver reads nothing here)
static int g_tx = 0, g_ty = 0, g_td = 0;
static lv_indev_drv_t webIndev;
static void webTouchRead(lv_indev_drv_t *, lv_indev_data_t *d) {
  d->point.x = g_tx; d->point.y = g_ty;
  d->state = g_td ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
}

static uint32_t g_rgba[320 * 480];
static bool g_up = false;

// the emulated controller always answers and follows the last relay command
static void controllerTick() { rl.up = true; rl.helloOk = true; rl.mask = g_cmdOn; strlcpy(rl.fw, "0.3.0", sizeof rl.fw); }
static void step(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 5) { g_ms += 5; controllerTick(); mapiStep(g_ms); loop(); } }
static void settle() { step(20); }
static void go(Scr s) { showScreen(s); settle(); }
static bool g_backendOn = false;
static void previewBackend(bool on) {                          // the preview's backend is online, or (for one scene) not reachable
  if (on == g_backendOn) return;
  g_backendOn = on;
  backendOn(on);
  for (int i = 0; on && i < 400 && !(mapiRoleReady(0) && mapiRoleReady(1)); i++) step(50);
  step(300);
}
static void placeOrder(int machine, int program) {            // what a tap on a program does: the order is placed and the backend makes the QR
  svc = machine; pick = program; payOpt = svcOpts[machine][program];
  go(SC_PAY);
  for (int i = 0; i < 100 && lv_obj_has_flag(payQrObj, LV_OBJ_FLAG_HIDDEN); i++) step(50);
}

// every kiosk page (the Scr enum in main.cpp) plus the states worth looking at; the order is what the dashboard shows
static const char *SCENES[] = {
  "Idle", "Idle menu", "Service list", "Wash options", "Dryer options", "Wash options, no payment", "Payment (QRIS)", "Payment done",
  "Wash running", "Dry running", "Cycle finished", "Idle, both running",
  "Admin PIN", "Settings", "Wi-Fi setup", "Wi-Fi networks", "Text editor", "Relay test",
  "Device info 1", "Device info 2", "Device info 3", "Device info 4", "Web form",
  "Health: healthy", "Health: attention", "Health: failure", "Firmware update", "About",
};
static const int NSCENES = sizeof SCENES / sizeof *SCENES;

extern "C" {

EMSCRIPTEN_KEEPALIVE void sim_init(int lang, int theme) {
  g_nvs.clear();
  g_nvs["washable/owner"] = "Laundry Bersih Jaya";
  g_nvs["washable/ownerid"] = "OWN-0042";
  g_nvs["washable/mid"] = "03";
  g_nvs["washable/ssid"] = "WarungWiFi";
  g_nvs["washable/apiurl"] = "https://api.washable.id";
  g_nvs["washable/bright"] = "80";
  g_nvs["washable/lang"] = lang ? "1" : "0";
  g_nvs["washable/theme"] = theme ? "1" : "0";
  controllerTick();
  setup();
  settle();
  backendProgramsReset();                                         // the backend of the preview: connected, three programs per machine, a made-up QR for every order
  g_backendOn = false;
  previewBackend(true);
  lv_indev_drv_init(&webIndev);
  webIndev.type = LV_INDEV_TYPE_POINTER;
  webIndev.read_cb = webTouchRead;
  lv_indev_drv_register(&webIndev);
  g_up = true;
}

// advance the kiosk by dtMs of wall-clock time
EMSCRIPTEN_KEEPALIVE void sim_frame(int dtMs) {
  if (!g_up) return;
  if (dtMs < 1) dtMs = 1;
  if (dtMs > 100) dtMs = 100;
  step((uint32_t)dtMs < 5 ? 5 : (uint32_t)dtMs);
}

EMSCRIPTEN_KEEPALIVE const uint32_t *sim_pixels() {
  for (int i = 0; i < 320 * 480; i++) {
    const uint8_t *s = g_fb + i * 3;
    g_rgba[i] = 0xFF000000u | ((uint32_t)s[2] << 16) | ((uint32_t)s[1] << 8) | s[0];   // little-endian RGBA
  }
  return g_rgba;
}

EMSCRIPTEN_KEEPALIVE void sim_touch(int x, int y, int down) { g_tx = x; g_ty = y; g_td = down; }
EMSCRIPTEN_KEEPALIVE int sim_screen() { return (int)curScr; }
EMSCRIPTEN_KEEPALIVE int sim_relays() { return g_cmdOn; }
EMSCRIPTEN_KEEPALIVE int sim_scene_count() { return NSCENES; }
EMSCRIPTEN_KEEPALIVE const char *sim_scene_name(int i) { return i >= 0 && i < NSCENES ? SCENES[i] : ""; }
EMSCRIPTEN_KEEPALIVE const char *sim_fw_version() { return FW_VERSION; }

// fast-forward every running cycle by `sec` seconds (a real wash takes tens of minutes)
EMSCRIPTEN_KEEPALIVE void sim_skip(int sec) {
  for (int k = 0; k < 2; k++) if (jobs[k].st == JS_RUN) jobs[k].startMs -= (uint32_t)sec * 1000u;
  step(300);
}

static void demoController() {       // what the documentation screenshots show on the controller pages
  rl.up = true; rl.helloOk = true; strlcpy(rl.fw, "0.3.0", sizeof rl.fw); strlcpy(rl.rst, "power", sizeof rl.rst);
  rl.rxOk = 18234; rl.rxBad = 2; rl.cmdFail = 1; rl.upSec = 5421; rl.mask = 0x02;
}
static void demoHealth(int level) {  // 0 healthy, 1 attention (watchdog reset, lost pings), 2 failure (no controller)
  rh = {}; rh.state = RH_DONE; rh.pingN = 10; rh.pingSent = 10; rh.pingOk = level == 1 ? 8 : 10; rh.rttAvgUs = 11800; rh.rttMaxUs = 15000;
  rh.stGot = true; rh.stN = 10; rh.stOk = level == 1 ? 9 : 10; rh.stRttMs = 12; rh.stMaxMs = 15; rh.infoGot = true; rh.ctlRx = 4210; rh.ctlTx = 4388;
  rh.ctlBad = level == 1 ? 3 : 0; rl.rxBad = 0; strlcpy(rl.rst, level == 1 ? "iwdg" : "power", sizeof rl.rst);
  if (level == 2) { rh = {}; rh.state = RH_DONE; rh.linkFail = true; }
}

// jump to a screen and load the sample data the documentation screenshots use
EMSCRIPTEN_KEEPALIVE void sim_scene(int id) {
  if (!g_up) return;
  jobs[0].st = jobs[1].st = JS_FREE;
  mapiPayCancel(); fake::backend.cmds.clear(); fake::backend.pays.clear(); step(100);     // a scene starts from a backend with no orders and no commands
  previewBackend(id != 5);
  switch (id) {
    case 0: go(SC_IDLE); break;
    case 1: go(SC_ABOUT); go(SC_IDLE); step(3300); evtMenu(NULL); break;                       // the dropdown opens over the idle page
    case 2: go(SC_SERVICE); break;
    case 3: svc = 0; pick = 1; go(SC_CYCLE); break;
    case 4: svc = 1; pick = 1; go(SC_CYCLE); break;
    case 5: svc = 0; pick = 1; go(SC_CYCLE); break;                                            // what a kiosk shows until it is connected to the payment backend
    case 6: placeOrder(0, 1); break;
    case 7: placeOrder(0, 1); fake::backend.customerPays(fake::backend.pays.back().id); for (int i = 0; i < 100 && curScr != SC_SUCCESS; i++) step(50); break;       // paid: the START command follows
    case 8: svc = 0; pick = 1; jobStart(0, 1); jobs[0].startMs = g_ms - jobs[0].durMs * 45 / 100; go(SC_RUN); break;
    case 9: svc = 1; pick = 1; jobStart(1, 1); jobs[1].startMs = g_ms - jobs[1].durMs * 30 / 100; go(SC_RUN); break;
    case 10: svc = 0; jobs[0].st = JS_DONE; go(SC_DONE); break;
    case 11:
      svc = 0; pick = 1; jobStart(0, 1); jobs[0].startMs = g_ms - jobs[0].durMs * 60 / 100;
      jobStart(1, 0); jobs[1].startMs = g_ms - jobs[1].durMs * 20 / 100; go(SC_IDLE); break;
    case 12: go(SC_PIN); break;
    case 13: go(SC_SETTINGS); break;
    case 14: go(SC_WIFI); break;
    case 15: go(SC_WIFI); evtScan(NULL); step(1500); break;
    case 16: go(SC_SETTINGS); openEdit("Pemilik", "Nama pemilik atau usaha", cfg.owner, sizeof cfg.owner, false, false, 0, SC_SETTINGS, onCfgSaved); settle(); break;
    case 17: go(SC_RTEST); break;
    case 18: case 19: case 20: case 21:
      demoController(); svc = 0; jobStart(0, 1); jobs[0].startMs = g_ms - jobs[0].durMs * 40 / 100;
      go(SC_INFO); step(400);
      { static const int off[4] = { 0, 330, 660, 2000 }; if (infoList) lv_obj_scroll_to_y(infoList, off[id - 18], LV_ANIM_OFF); }
      break;
    case 22: go(SC_WEB); break;
    case 23: demoHealth(0); go(SC_HEALTH); break;
    case 24: demoHealth(1); go(SC_HEALTH); break;
    case 25: demoHealth(2); go(SC_HEALTH); break;
    case 26: strlcpy(ota.latest, "9.9.9", sizeof ota.latest); ota.state = OTA_DOWNLOADING; ota.progress = 62; go(SC_OTA); break;
    case 27: go(SC_ABOUT); break;
    default: break;
  }
  step(900);
  if (id == 0 || id == 1 || id == 10) step(3200);      // the home page opening takes 3 s: show it with the step loop running
}

}  // extern "C"
