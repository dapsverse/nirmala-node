// Host renderer: compiles the REAL kiosk UI (esp32-kiosk/src/main.cpp) against stubs and writes each screen as raw RGB.
// Used by tools/sim/screenshots.sh to produce docs/img/screens/*.png. Not part of any firmware.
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
void otaMakeRoom() {} bool otaUpdateReady() { return false; } void otaInstall() {} void otaAck() {} void otaForceCheck() {}
void otaStatusText(char *o, size_t n) { strlcpy(o, "terbaru", n); }
bool otaLastUpdate(uint32_t *e, char *v, size_t n) { *e = 1794000000UL; strlcpy(v, "1.1.0", n); return true; }
void rlBegin(const char *, const char *) {} void rlTick(uint32_t) {} void rlSetDebugHandler(void (*)(char)) {} void rlSetConfigHandler(void (*)(const char *)) {} void rlSendJson(const char *) {}
static uint8_t g_cmdOn = 0; static int g_allOff = 0;
static std::string g_press; static uint32_t g_offAt = 0;     // every button press as its channel number ("12" = relay 1, then relay 2); the relay a press closes opens by itself after its ttl
static void relayEmuTick() { if (g_cmdOn && (int32_t)(g_ms - g_offAt) >= 0) g_cmdOn = 0; }
bool rlRelay(uint8_t on, uint8_t, uint16_t ttl) { if (on) { g_cmdOn |= on; g_offAt = g_ms + ttl * 1000UL; for (int i = 0; i < 8; i++) if (on & (1u << i)) g_press += (char)('1' + i); } return true; } void rlHealthStart() {}
bool rlAllOff() { g_cmdOn = 0; g_allOff++; return true; } bool rlStatus() { return true; }
RlMeter rlMeters[2]; void rlMeterAsk(uint8_t) {} bool rlMeterAddr(uint8_t) { return true; }

#if !KIOSK_DEMO
#include "sim_backend.h"           // the kiosk's Machine API client against a fake Nirmala server
#endif
#include "../../esp32-kiosk/src/main.cpp"
#include "../../esp32-kiosk/src/i18n.cpp"


// ---- layout linter: text that crosses the edge of the card it sits on, text beyond the screen, and overlapping texts
#include <vector>
struct LNode { lv_obj_t *o; lv_area_t a; bool label; };
static void collect(lv_obj_t *o, std::vector<LNode> &v) {
  uint32_t n = lv_obj_get_child_cnt(o);
  for (uint32_t i = 0; i < n; i++) {
    lv_obj_t *c = lv_obj_get_child(o, i);
    if (lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) continue;
    lv_area_t a; lv_obj_get_coords(c, &a);
    v.push_back({ c, a, lv_obj_check_type(c, &lv_label_class) });
    collect(c, v);
  }
}
static bool inside(const lv_area_t &in, const lv_area_t &out, int tol = 1) { return in.x1 >= out.x1 - tol && in.x2 <= out.x2 + tol && in.y1 >= out.y1 - tol && in.y2 <= out.y2 + tol; }
static bool overlap(const lv_area_t &a, const lv_area_t &b) { return a.x1 <= b.x2 && b.x1 <= a.x2 && a.y1 <= b.y2 && b.y1 <= a.y2; }
static lv_area_t tightRect(lv_obj_t *l, const lv_area_t &a) {            // where the glyphs really are inside the label box
  const char *txt = lv_label_get_text(l);
  lv_point_t sz; lv_label_long_mode_t lm = lv_label_get_long_mode(l);
  int boxw = a.x2 - a.x1 + 1;
  lv_txt_get_size(&sz, txt, lv_obj_get_style_text_font(l, 0), 0, 0, lm == LV_LABEL_LONG_WRAP ? boxw : LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  lv_area_t r = a;
  int w = sz.x < boxw || lm != LV_LABEL_LONG_WRAP ? sz.x : boxw;
  if (lm == LV_LABEL_LONG_DOT || lm == LV_LABEL_LONG_CLIP) w = w > boxw ? boxw : w;
  lv_text_align_t al = lv_obj_get_style_text_align(l, 0);
  if (al == LV_TEXT_ALIGN_CENTER) r.x1 = a.x1 + (boxw - w) / 2;
  else if (al == LV_TEXT_ALIGN_RIGHT) r.x1 = a.x2 - w + 1;
  r.x2 = r.x1 + w - 1;
  int h = sz.y; if (h > a.y2 - a.y1 + 1 && lm != LV_LABEL_LONG_WRAP) h = a.y2 - a.y1 + 1;
  r.y2 = r.y1 + h - 1;
  return r;
}
static int lintScreen(const char *name) {
  lv_obj_t *scr = lv_scr_act();
  lv_obj_update_layout(scr);
  std::vector<LNode> v; collect(scr, v);
  int bad = 0;
  auto clipArea = [&](lv_obj_t *l, lv_area_t a) {      // visible part: clipped by the scrolling list it lives in
    for (lv_obj_t *p = lv_obj_get_parent(l); p && p != scr; p = lv_obj_get_parent(p))
      if (lv_obj_has_flag(p, LV_OBJ_FLAG_SCROLLABLE)) { lv_area_t pa; lv_obj_get_coords(p, &pa); if (a.y1 < pa.y1) a.y1 = pa.y1; if (a.y2 > pa.y2) a.y2 = pa.y2; }
    return a;
  };
  for (size_t i = 0; i < v.size(); i++) {
    if (!v[i].label) continue;
    lv_obj_t *l = v[i].o; lv_area_t a = v[i].a;
    const char *txt = lv_label_get_text(l);
    if (!txt || !txt[0] || lv_label_get_recolor(l)) continue;      // (the recolored wordmark has a bogus box)
    char t[40]; snprintf(t, sizeof t, "%.34s", txt); for (char *c = t; *c; c++) if (*c == '\n') *c = '/';
    if (g_lang == LANG_EN) {                                       // untranslated Indonesian left on an English page?
      static const char *ID_WORDS[] = { "belum", "tidak", "dengan", "untuk", "yang", " dan ", "sudah", "kamu", "saya", "bayar", "cuci", "kering", "mesin", "pemilik",
        "pengatur", "jaringan", "kode ", "masuk", "simpan", "batal", "selesai", "terhubung", "gagal", "menunggu", "menit", "detik", "kembali", "lanjut", "pilih", "ambil", "diperbarui", "pakai", "kata sandi", "mulai", "sisa", "aktif", " mati", "salah", "coba" };
      char low[160]; size_t n = 0; for (const char *c = txt; *c && n < 158; c++) low[n++] = (char)tolower((unsigned char)*c); low[n] = 0;
      for (const char *w : ID_WORDS) if (strstr(low, w)) { printf("LINT %-14s INDONESIAN '%s' (%s)\n", name, t, w); bad++; break; }
    }
    // the label's own box is cropped by DOT/CLIP: compare the real text size with the box
    const lv_font_t *f = lv_obj_get_style_text_font(l, 0);
    lv_point_t sz; lv_label_long_mode_t lm = lv_label_get_long_mode(l);
    int boxw = a.x2 - a.x1 + 1, boxh = a.y2 - a.y1 + 1;
    // LV_LABEL_LONG_DOT wraps at the box width and cuts the lines that do not fit the height; CLIP cuts at the width
    lv_coord_t maxw = (lm == LV_LABEL_LONG_WRAP || lm == LV_LABEL_LONG_DOT) ? boxw : LV_COORD_MAX;
    lv_txt_get_size(&sz, txt, f, 0, 0, maxw, LV_TEXT_FLAG_NONE);
    if ((lm == LV_LABEL_LONG_DOT && ((lv_label_t *)l)->dot_end != 0xFFFFFFFF) || (lm == LV_LABEL_LONG_DOT && sz.y > boxh + 6) || (lm == LV_LABEL_LONG_CLIP && sz.x > boxw + 1)) { printf("LINT %-14s TRUNC  '%s' text %dx%d in box %dx%d\n", name, t, sz.x, sz.y, boxw, boxh); bad++; }
    lv_area_t ta = tightRect(l, a);
    ta = clipArea(l, ta);
    if (ta.x1 < 0 || ta.x2 > 319 || ta.y2 > 479) { printf("LINT %-14s SCREEN '%s' area %d,%d..%d,%d\n", name, t, ta.x1, ta.y1, ta.x2, ta.y2); bad++; }
    // container = last opaque non-label object before the label whose area holds the label's centre
    int cx = (a.x1 + a.x2) / 2, cy = (a.y1 + a.y2) / 2;
    const LNode *cont = nullptr;
    for (size_t j = 0; j < i; j++) {
      if (v[j].label || v[j].o == l) continue;
      if (lv_obj_get_style_bg_opa(v[j].o, 0) < LV_OPA_80) continue;
      int w = v[j].a.x2 - v[j].a.x1 + 1, h = v[j].a.y2 - v[j].a.y1 + 1;
      if (w >= 319 && h >= 479) continue;                       // the screen background
      if (cx >= v[j].a.x1 && cx <= v[j].a.x2 && cy >= v[j].a.y1 && cy <= v[j].a.y2 && w < 320 && w > 20) cont = &v[j];
    }
    if (cont) {
      lv_area_t ca = cont->a;                                    // card clipped by its own scrolling list
      ca = clipArea(cont->o, ca);
      if (!inside(ta, ca, 1)) { printf("LINT %-14s OUTSIDE '%s' text %d,%d..%d,%d card %d,%d..%d,%d\n", name, t, ta.x1, ta.y1, ta.x2, ta.y2, ca.x1, ca.y1, ca.x2, ca.y2); bad++; }
    }
    for (size_t j = i + 1; j < v.size(); j++) {                      // something drawn on top of the text
      if (v[j].label || lv_obj_get_style_bg_opa(v[j].o, 0) < LV_OPA_80) continue;
      lv_obj_t *anc = l; bool own = false; for (; anc; anc = lv_obj_get_parent(anc)) if (anc == v[j].o) own = true;   // a card that holds the label
      if (own) continue;
      lv_area_t b = clipArea(v[j].o, v[j].a);
      if (overlap(ta, b) && (b.x2 - b.x1) < 300) { printf("LINT %-14s COVERED '%s' by object %d,%d..%d,%d\n", name, t, b.x1, b.y1, b.x2, b.y2); bad++; }
    }
    for (size_t j = i + 1; j < v.size(); j++) {
      if (!v[j].label) continue;
      const char *t2 = lv_label_get_text(v[j].o); if (!t2 || !t2[0]) continue;
      if (strchr(t2, '#') || strchr(txt, '#')) continue;                  // the recolored wordmark
      lv_area_t b = clipArea(v[j].o, tightRect(v[j].o, v[j].a));
      lv_area_t a2 = ta; a2.x2 -= 1; a2.y2 -= 1; b.x2 -= 1; b.y2 -= 1;
      int iw = (a2.x2 < b.x2 ? a2.x2 : b.x2) - (a2.x1 > b.x1 ? a2.x1 : b.x1) + 1, ih = (a2.y2 < b.y2 ? a2.y2 : b.y2) - (a2.y1 > b.y1 ? a2.y1 : b.y1) + 1;
      if (overlap(a2, b) && iw > 4 && ih > 6) { printf("LINT %-14s OVERLAP '%s' x '%.30s'\n", name, t, t2); bad++; }
    }
  }
  return bad;
}

// ---- a pointer for typing tests: tapX/tapY press and release, hold keeps the finger down (to see the key popover)
static int g_tx = 0, g_ty = 0, g_td = 0;
static lv_indev_drv_t simIndev;
static void simTouchRead(lv_indev_drv_t *, lv_indev_data_t *d) { d->point.x = g_tx; d->point.y = g_ty; d->state = g_td ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL; }
static void ensureIndev() { static bool done = false; if (done) return; done = true; lv_indev_drv_init(&simIndev); simIndev.type = LV_INDEV_TYPE_POINTER; simIndev.read_cb = simTouchRead; lv_indev_drv_register(&simIndev); }

static int lintTotal = 0;
#if KIOSK_DEMO
static void step(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 5) { g_ms += 5; loop(); } }
#else
static bool g_ctlEmu = false;                        // the controller of the pictures: it answers and its relays follow the last command
static void step(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 5) { g_ms += 5; relayEmuTick(); if (g_ctlEmu) { rl.up = true; rl.helloOk = true; rl.mask = g_cmdOn; } mapiStep(g_ms); loop(); } }
static bool backendReady() { return mapiRoleReady(0) && mapiRoleReady(1); }
static bool waitReady(uint32_t maxMs = 20000) { for (uint32_t t = 0; t < maxMs && !backendReady(); t += 50) step(50); step(300); return backendReady(); }     // (the lists reach the pages at the next tick)
#endif
static void settle() { step(20); }                      // a page change is built by the next loop()
static void shot(const char *dir, const char *name, uint32_t animMs = 900) {
  step(animMs);
  if (strcmp(name, "idle-menu")) lintTotal += lintScreen(name);   // the dropdown overlays the page on purpose
  char p[256]; snprintf(p, sizeof p, "%s/%s.rgb", dir, name);
  FILE *f = fopen(p, "wb"); fwrite(g_fb, 1, sizeof g_fb, f); fclose(f);
  printf("shot %s\n", name);
}
#ifdef MEMPROBE                                      // `-DMEMPROBE` + tools/sim/memprobe.h: how much memory LVGL holds after every page change and at its peak
#include "memprobe.h"
static void go(Scr s) { pr_max = pr_cur; showScreen(s); step(20); settle(); printf("MEM page %2d  now %6zu  peak %6zu bytes\n", (int)s, pr_cur, pr_max); }
#else
static void go(Scr s) { showScreen(s); step(20); settle(); }
#endif
static void tap(int x, int y) { ensureIndev(); g_tx = x; g_ty = y; g_td = 1; step(120); g_td = 0; step(120); }
static void hold(int x, int y) { ensureIndev(); g_tx = x; g_ty = y; g_td = 1; step(200); }
static void release() { g_td = 0; step(150); }
// centre of key `id` of the on-screen keyboard
static void keyPos(int id, int *x, int *y) { lv_area_t a = ((lv_btnmatrix_t *)edKb)->button_areas[id]; lv_area_t k; lv_obj_get_coords(edKb, &k); *x = (a.x1 + a.x2) / 2 + k.x1 + lv_obj_get_style_pad_left(edKb, LV_PART_MAIN); *y = (a.y1 + a.y2) / 2 + k.y1 + lv_obj_get_style_pad_top(edKb, LV_PART_MAIN); }
static void tapKey(const char *txt) {
  for (int id = 0; id < 60; id++) { const char *t = lv_btnmatrix_get_btn_text(edKb, id); if (!t || !t[0]) break; if (!strcmp(t, txt)) { int x, y; keyPos(id, &x, &y); tap(x, y); return; } }
  printf("no key '%s'\n", txt);
}

static void tapPad(int code) { int r = code == 0 ? 3 : (code - 1) / 3, c = code == 0 ? 1 : (code - 1) % 3; tap(20 + c * 98 + 42, 204 + r * 62 + 27); }   // the PIN-style digit pad

// ---- headless checks of the cycle / relay logic (no screenshots): `sim --test`
static int fails = 0;
static void check(const char *n, bool ok) { printf("%s %s\n", ok ? "PASS" : "FAIL", n); if (!ok) fails++; }
static int runTests() {
  setup(); settle();
#if KIOSK_DEMO
  cfg.demo = false;                                   // real time: 1 "minute" = 60 s
#endif
  rl.up = true; rl.helloOk = true; rl.mask = 0;
#if !KIOSK_DEMO
  backendProgramsReset(); backendOn(true);
  check("both machines get their programs from the backend", waitReady() && svcN[0] == 3 && svcN[1] == 3 && !strcmp(svcOpts[0][1].id, "pw-reguler") && svcOpts[1][1].amount == 14000);
  step(1500);
  check("the kiosk's name comes from the backend and is kept", !strcmp(machineName, "Kios Uji") && !strcmp(cfg.label, "Kios Uji"));
#endif
  auto ctl = [&](uint32_t ms) { for (uint32_t t = 0; t < ms; t += 100) { g_ms += 100; relayEmuTick(); jobsTick(g_ms); rl.mask = g_cmdOn; } };   // emulated controller follows the last command
#if KIOSK_DEMO
  check("pay is allowed with a controller", controllerReady());
  rl.up = false; check("pay is refused when the controller is gone", !controllerReady()); rl.up = true;
#else
  check("a package can be bought with a controller and a payment backend", cycBlock() == 0);
  rl.up = false; check("buying is refused when the controller is gone", cycBlock() == 1); rl.up = true;
  backendOn(false); check("buying is refused while the kiosk cannot take payments", cycBlock() == 2);
  rl.up = false; check("the controller is named first when both are missing", cycBlock() == 1); rl.up = true;
  backendOn(true); waitReady();
#endif
  svc = 0; jobStart(0, 0);                            // wash, 1st program
  uint32_t dur = jobs[0].durMs;
#if !KIOSK_DEMO
  check("a program minute is a real minute", dur == svcOpts[0][0].minutes * 60000UL);
  check("the heartbeat keeps the screen numbers that older firmware sent",
        screenWireId(SC_IDLE) == 0 && screenWireId(SC_EDIT) == 10 && screenWireId(SC_OTA) == 11 && screenWireId(SC_RTEST) == 17 && screenWireId(SC_INFO) == 18
        && screenWireId(SC_WEB) == 19 && screenWireId(SC_HEALTH) == 20 && screenWireId(SC_ABOUT) == 21);
#endif
  ctl(7000);
  check("the washer's power button (relay 3), then its play button (relay 1), are pressed once each", g_press == "31" && jobs[0].step == ST_RUN);
  check("a button is held for one second only: no relay stays closed", g_cmdOn == 0);
  uint32_t r1 = jobRemainSec(0, g_ms);
  rl.up = false; for (int i = 0; i < 100; i++) { g_ms += 100; relayEmuTick(); jobsTick(g_ms); }       // controller lost for 10 s
  uint32_t r2 = jobRemainSec(0, g_ms);
  check("a running cycle keeps counting without the controller (it only needs it at the end)", r2 < r1);
  rl.up = true; ctl(2000);
  check("and no button is pressed again meanwhile", g_press == "31");
  jobs[0].st = JS_FREE; g_press.clear(); rl.up = false; jobStart(0, 0); ctl(5000);
  check("a start waits for the controller, the clock stands still", jobs[0].step == ST_POWER && g_press.empty() && jobRemainSec(0, g_ms) * 1000UL >= dur - 1000);
  rl.up = true; ctl(7000);
  check("and goes on when it returns", g_press == "31" && jobs[0].step == ST_RUN);
  jobSave(0, g_ms); uint32_t before = jobRemainSec(0, g_ms);
  jobs[0].st = JS_FREE;
 jobsRestore();
  check("running cycle is restored after a restart", jobs[0].st == JS_RUN && jobRemainSec(0, g_ms) + 1 >= before && jobRemainSec(0, g_ms) <= before + 1);
  jobs[0].step = ST_RUN; g_press.clear();                             // (the restored cycle does not press anything)
  ctl(3000);
  check("a restored cycle presses no button", g_press.empty());
  svc = 1; jobStart(1, 0); ctl(7000);
  check("the dryer: power (relay 4), then play (relay 2)", g_press == "42" && jobs[1].step == ST_RUN);
  g_press.clear();
  jobs[0].durMs = 45UL * 60000; jobs[0].startMs = g_ms - jobs[0].durMs; ctl(3000);
  check("a 45-minute wash (the machine may have stopped by itself) ends with its power button only (relay 3), the dryer keeps running",
        jobs[0].st == JS_DONE && jobs[1].st == JS_RUN && g_press == "3" && offStage[0] == OFF_NONE);
  g_press.clear(); jobs[1].durMs = 30UL * 60000; jobs[1].startMs = g_ms - jobs[1].durMs; ctl(1500);
  check("a 30-minute dry ends with its play/pause button first (relay 2)", jobs[1].st == JS_DONE && g_press == "2" && offStage[1] == OFF_POWER && g_cmdOn == 0);
  { Preferences q; q.begin("jobs", true); check("and the power press still to come is saved", q.getUChar("o1", 0) == OFF_POWER); }
  ctl(1000);
  check("the power button waits for the 3 seconds after the pause", g_press == "2");
  ctl(2500);
  check("then the power button (relay 4) is pressed, nothing else", g_press == "24" && offStage[1] == OFF_NONE && g_cmdOn == 0);
  { Preferences q; q.begin("jobs", true); check("the pending end presses are not left over", q.getUChar("o0", 9) == 0 && q.getUChar("o1", 9) == 0); }
  // the controller is away when a short program ends: nothing is pressed, the presses wait, and they are saved
  g_press.clear(); jobs[0].st = JS_FREE; svc = 0; jobStart(0, 0); jobs[0].durMs = 30UL * 60000; ctl(7000);
  check("a 30-minute wash starts with relay 3 then 1", g_press == "31" && jobs[0].durMs == 30UL * 60000);
  g_press.clear(); rl.up = false; jobs[0].startMs = g_ms - jobs[0].durMs; ctl(4000);
  check("the controller is away at the end: no button is pressed yet", jobs[0].st == JS_DONE && g_press.empty() && offStage[0] == OFF_PAUSE);
  offStage[0] = OFF_NONE; offFlagLoad();
  check("a restart does not forget them", offStage[0] == OFF_PAUSE);
  rl.up = true; ctl(6000);
  check("when it returns: play/pause (relay 1), then power (relay 3)", g_press == "13" && offStage[0] == OFF_NONE);
  { Preferences p; p.begin("jobs", true); check("nothing left to resume", p.getString("j0", "x") == "" && p.getString("j1", "x") == ""); }
#if KIOSK_DEMO
  // what only the presentation firmware does: the quick timer, the member question, the sample payment, no updates
  jobs[0].st = jobs[1].st = JS_FREE;
  cfg.demo = true; svc = 0; jobStart(0, 0);
  check("demo mode: a program minute lasts one second", jobs[0].durMs == svcOpts[0][0].minutes * 1000UL);
  jobs[0].st = JS_FREE;
  go(SC_SERVICE); tap(160, 150); settle();
  check("a guest is asked whether they are a member", curScr == SC_MASK);
  evtAskNo(NULL); settle();
  check("\"not a member\" goes on to the programs", curScr == SC_CYCLE);
  go(SC_PHONE); evtMockMember(NULL); settle();
  check("the sample member number goes on to the check page", curScr == SC_CHECK);
  svc = 0; pick = 1; go(SC_PAY); evtDemoPaid(NULL); settle();
  check("the sample \"paid\" button goes to the success page", curScr == SC_SUCCESS);
  jobs[0].st = jobs[1].st = JS_FREE; svc = 0; jobStart(0, 0); go(SC_RUN); ctl(7000); evtSkip(NULL); ctl(1500);
  check("the sample \"skip\" button finishes the cycle", jobs[0].st == JS_DONE);
  jobs[0].st = jobs[1].st = JS_FREE;
  strlcpy(cfg.otaUrl, "https://example.com/manifest.json", sizeof cfg.otaUrl);
  check("the presentation build never uses an update URL", otaUrlEff()[0] == 0);
  cfg.otaUrl[0] = 0;
  check("its version label says so", !strcmp(FW_LABEL, FW_VERSION " demo"));
#else
  // the production build takes the update URL it is given, and does not label itself
  strlcpy(cfg.otaUrl, "https://example.com/manifest.json", sizeof cfg.otaUrl);
  check("the production build uses the update URL it is given", !strcmp(otaUrlEff(), "https://example.com/manifest.json"));
  cfg.otaUrl[0] = 0;
  check("its version label is the plain version", !strcmp(FW_LABEL, FW_VERSION));
#endif
#if !KIOSK_DEMO
  // the way through the pages: no membership question, and nothing is sold without a payment backend
  jobs[0].st = jobs[1].st = JS_FREE;
  go(SC_SERVICE); tap(160, 150); settle();
  check("choosing a machine goes straight to its programs", curScr == SC_CYCLE);
  backendOn(false); go(SC_CYCLE); step(300); tap(160, 170); settle();
  check("a tap on a package does nothing while payments are unavailable", curScr == SC_CYCLE);
  backendOn(true); waitReady(); go(SC_CYCLE); step(300); tap(160, 170); settle();
  check("a tap on a package opens the payment page", curScr == SC_PAY);
  go(SC_CYCLE); step(1500);
  rl.up = false; go(SC_CYCLE); step(300); tap(160, 170); settle(); rl.up = true;
  check("a tap on a package does nothing while the controller is gone", curScr == SC_CYCLE);
  // nothing of the demo or of a membership is left on any page, in either language
  {
    bool clean = true;
    for (int lang = 0; lang < 2; lang++) {
      g_lang = lang ? LANG_EN : LANG_ID;
      static const Scr pages[] = { SC_IDLE, SC_SERVICE, SC_CYCLE, SC_PAY, SC_SUCCESS, SC_RUN, SC_DONE, SC_PIN, SC_SETTINGS, SC_WIFI, SC_RTEST, SC_INFO, SC_WEB, SC_HEALTH, SC_ABOUT };
      for (Scr p : pages) {
        jobs[0].st = jobs[1].st = JS_FREE; svc = 0; pick = 1;
        if (p == SC_RUN) jobStart(0, 1);
        if (p == SC_DONE) jobs[0].st = JS_DONE;
        go(p); step(300);
        std::vector<LNode> v; collect(lv_scr_act(), v);
        for (const LNode &n : v) {
          if (!n.label) continue;
          const char *t = lv_label_get_text(n.o);
          std::string low = t ? t : ""; for (char &c : low) c = (char)tolower((unsigned char)c);
          if (low.find("demo") != std::string::npos || low.find("member") != std::string::npos || low.find("anggota") != std::string::npos) { printf("  page %d (%s) shows '%s'\n", (int)p, lang ? "EN" : "ID", t); clean = false; }
        }
      }
    }
    g_lang = LANG_ID; jobs[0].st = jobs[1].st = JS_FREE;
    check("no page shows demo or membership text", clean);
  }
#endif
#if KIOSK_DEMO
  // payment success page: no button, the cycle starts by itself after 5 s and the progress page follows
  jobs[0].st = jobs[1].st = JS_FREE; svc = 0; pick = 1; go(SC_SUCCESS); step(3500);
  check("success page waits, nothing started yet", curScr == SC_SUCCESS && jobs[0].st == JS_FREE);
  step(2800);
  check("cycle starts by itself ~5 s after the payment page", jobs[0].st == JS_RUN && curScr == SC_RUN);
  svc = 1; pick = 0; go(SC_SUCCESS); step(6500);
  check("a dry order is accepted while the wash runs", jobs[0].st == JS_RUN && jobs[1].st == JS_RUN && curScr == SC_RUN);
#else
  // ---- the backend end to end: a customer pays at the kiosk, the cashier starts a machine, and what must never go wrong
  using fake::backend;
  g_ctlEmu = true;                                                      // the relay controller answers and follows the relays
  auto until = [&](bool (*cond)(), uint32_t maxMs) { for (uint32_t t = 0; t < maxMs && !cond(); t += 50) step(50); return cond(); };
  auto gotoScr = [&](Scr s) { for (int i = 0; i < 60 && curScr != s; i++) { go(s); step(100); } };       // (a request during a page swap is ignored: ask again)
  auto idle = [&]() { jobs[0].st = jobs[1].st = JS_FREE; for (auto &c : backend.cmds) if (c.status == "started" || c.status == "delivered") c.status = "done"; gotoScr(SC_IDLE); step(300); };   // (the cycles of the backend end too)
  auto tapProgram = [&](int machine, int i) { svc = machine; gotoScr(SC_CYCLE); step(300); tap(160, 124 + 52 + i * 114); settle(); };
  auto pending = []() { MapiPay q; mapiPayGet(&q); return q.state == MPAY_PENDING; };
  auto eventSeen = [&](const char *type, const char *role) { for (auto &e : backend.events) if (e.find(std::string(":") + type + ":") != std::string::npos && e.find(std::string(":") + role) != std::string::npos) return true; return false; };

  mapiPayCancel(); step(3000);                                          // a clean backend: no orders, commands or events from the checks above
  backend.pays.clear(); backend.cmds.clear(); backend.events.clear(); backend.acks.clear();
  idle();
  tapProgram(0, 1);                                                     // Reguler: Rp 15.000, 45 minutes
  check("a tap on a program opens the payment page", curScr == SC_PAY);
  check("the order reaches the backend with the program id", until(pending, 8000) && backend.pays.size() == 1 && backend.pays[0].programId == "pw-reguler" && backend.pays[0].amount == 15000);
  step(300);
  check("the QR code of the order is shown", !lv_obj_has_flag(payQrObj, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(payMsg, LV_OBJ_FLAG_HIDDEN));
  check("the heartbeat says the machine waits for a payment", [&]() { step(1100); MapiPay q; mapiPayGet(&q); return q.state == MPAY_PENDING && payWaiting(0); }());
  std::string payId = backend.pays[0].id;
  g_press.clear(); backend.customerPays(payId);                                          // the customer scanned the code and paid
  check("the page goes on to the success page", until([]() { return curScr == SC_SUCCESS; }, 6000));
  step(2000);
  check("the cycle waits for the countdown of the success page", jobs[0].st == JS_FREE);
  check("the START command begins the wash", until([]() { return jobs[0].st == JS_RUN; }, 8000));
  check("for 45 minutes, with the washer's two buttons pressed", jobs[0].durMs == 45UL * 60000 && (step(6000), g_press == "31"));
  check("it carries the id of the command, and the program's name", !strcmp(jobs[0].cmdId, backend.pays[0].cmdId.c_str()) && !strcmp(jobs[0].name, "Reguler"));
  check("the progress page follows the success page", until([]() { return curScr == SC_RUN; }, 4000));
  step(3000);
  check("the backend knows it started", backend.cmd(jobs[0].cmdId) && backend.cmd(jobs[0].cmdId)->status == "started" && eventSeen("cycle_started", "washer"));
  jobs[0].startMs = g_ms - jobs[0].durMs;                               // the time is up
  step(4000);
  check("the cycle ends and the backend is told", jobs[0].st != JS_RUN && backend.cmd(jobs[0].cmdId)->status == "done" && eventSeen("cycle_done", "washer"));
  { MapiCmd again; memset(&again, 0, sizeof again); strlcpy(again.id, jobs[0].cmdId, sizeof again.id); strlcpy(again.type, "START", sizeof again.type); strlcpy(again.source, "kiosk_payment", sizeof again.source);
    again.role = 0; again.minutes = 45; uint32_t was = jobs[0].startMs;
    check("a command delivered again is answered but never run twice", backendCommand(again, g_ms) && jobs[0].st != JS_RUN && jobs[0].startMs == was); }

  idle();
  g_press.clear();
  { auto &c = backend.cashierStart(1, "pd-standar", 45);                // the cashier starts the dryer from the dashboard
    std::string id = c.id;
    go(SC_IDLE);
    check("a command from the cashier begins the dryer within a poll", until([]() { return jobs[1].st == JS_RUN; }, 8000));
    step(400);
    step(6000);
    check("with the dryer's two buttons pressed, for the minutes of the command", jobs[1].durMs == 45UL * 60000 && g_press == "42" && !strcmp(jobs[1].name, "Standar"));
    step(3000);
    check("and the backend is told", backend.cmd(id)->status == "started" && eventSeen("cycle_started", "dryer"));
    auto &c2 = backend.cashierStart(1, "pd-hangat", 30);                // a second command for a machine that runs
    std::string id2 = c2.id;
    step(5000);
    check("a second command for a running machine is refused", backend.cmd(id2)->status == "rejected" && jobs[1].durMs == 45UL * 60000 && !strcmp(jobs[1].cmdId, id.c_str()));
    backend.cashierStart(0, "unknown", 0);                              // no minutes and no known program
    step(70000);
    check("a command without minutes for an unknown program is refused", backend.cmds.back().status == "rejected" && jobs[0].st == JS_FREE);
    auto &c3 = backend.cashierStart(0, "pw-hemat", 590);                // more than 8 hours
    std::string id3 = c3.id;
    step(5000);
    check("an absurd duration is refused", backend.cmd(id3)->status == "rejected" && jobs[0].st == JS_FREE);
    auto &c4 = backend.cashierStart(0, "pw-hemat", 0);                  // no minutes: the program's own
    std::string id4 = c4.id;
    step(5000);
    check("a command without minutes takes the program's", backend.cmd(id4)->status == "started" && jobs[0].st == JS_RUN && jobs[0].durMs == 35UL * 60000); }

  idle();
  g_ctlEmu = false; rl.up = false;
  { auto &c = backend.cashierStart(0, "pw-hemat", 35);
    std::string id = c.id;
    step(8000);
    check("a cashier command waits a little for the relay controller", jobs[0].st == JS_FREE && backend.cmd(id)->status != "rejected");
    step(15000);
    check("and is refused when the controller does not come back", backend.cmd(id)->status == "rejected" && jobs[0].st == JS_FREE); }
  g_ctlEmu = true;

  // a customer who paid is never refused for a reason that passes: the money does not come back when the machine refuses
  idle();
  tapProgram(1, 0);                                                     // Hangat: Rp 10.000, 30 minutes
  check("the dryer's payment page opens", curScr == SC_PAY && until(pending, 8000));
  backend.customerPays(backend.pays.back().id);
  g_ctlEmu = false; rl.up = false;                                      // the controller drops out right after the payment
  step(14000);
  check("the paid cycle waits for the controller", jobs[1].st == JS_FREE && backend.cmd(backend.pays.back().cmdId)->status != "rejected");
  g_ctlEmu = true;
  check("and begins when it is back", until([]() { return jobs[1].st == JS_RUN; }, 8000) && jobs[1].durMs == 30UL * 60000);
  idle();

  // leaving the payment page cancels the order, an error ends the page
  tapProgram(0, 0);
  check("the order is placed", until(pending, 8000));
  tap(32, 28); settle();                                                // the back arrow
  step(3000);
  check("leaving the page cancels the order at the backend", curScr == SC_CYCLE && backend.pays.back().status == "cancelled");
  backend.forceStatus = 409; backend.forceCode = "MACHINE_BUSY";
  tap(160, 124 + 52); settle();
  step(1500);
  check("a refused order says why", curScr == SC_PAY && !lv_obj_has_flag(payMsg, LV_OBJ_FLAG_HIDDEN) && !strcmp(lv_label_get_text(payMsg), "Mesin sedang dipakai"));
  step(5000);
  check("and the page goes back to the programs", curScr == SC_CYCLE);
  // a server failure: the page says so, keeps the "try again" button for a while, and the button makes a new order
  backend.forceStatus = 500; backend.forceCode = "INTERNAL";
  tapProgram(0, 0);
  step(2500);
  check("a server failure offers try again", curScr == SC_PAY && !lv_obj_has_flag(payRetry, LV_OBJ_FLAG_HIDDEN) && !strcmp(lv_label_get_text(payMsg), "Gagal, coba lagi"));
  step(6000);
  check("and the page waits for the button", curScr == SC_PAY && !lv_obj_has_flag(payRetry, LV_OBJ_FLAG_HIDDEN));
  backend.forceStatus = 0;
  tap(160, 313); settle();
  check("the button shows the spinner again", lv_obj_has_flag(payRetry, LV_OBJ_FLAG_HIDDEN) && !lv_obj_has_flag(paySpin, LV_OBJ_FLAG_HIDDEN));
  bool placed = until(pending, 20000);
  step(400);                                                            // the page draws the code at its next tick
  check("and the new order is placed", placed && !lv_obj_has_flag(payQrObj, LV_OBJ_FLAG_HIDDEN) && lv_obj_has_flag(paySpin, LV_OBJ_FLAG_HIDDEN));
  tap(32, 28); settle();
  step(3000);
  idle();

  // the backend changes the programs while the programs are on the screen
  svc = 0; go(SC_CYCLE); step(300);
  backend.progs[0].push_back({ "pw-baru", "washer", "Selimut", 30000, 90, true });
  backend.progs[0].push_back({ "pw-baru2", "washer", "Sepatu", 25000, 40, true });
  backend.cfgVersion[0] = 9;
  backendOn(true);                                                      // (a new set of credentials makes the client read the config again)
  check("new programs reach the page that lists them", until([]() { return svcN[0] == 5; }, 10000) && (settle(), step(800), curScr == SC_CYCLE) && !strcmp(svcOpts[0][4].name, "Sepatu"));
  g_ctlEmu = false; rl.up = true; rl.helloOk = true;
  idle();
#endif
  // ---- the Wi-Fi sign at the top of the pages, the opening of the first page, and a page swap that never ends
  {
    go(SC_SERVICE); step(1300);
    struct L { int rssi, level; } ls[] = { { -50, 4 }, { -60, 3 }, { -70, 2 }, { -80, 1 } };
    bool bars = true;
    for (auto &x : ls) { WiFi.rssi = x.rssi; step(1200); bars = bars && wifiLevel == x.level && lv_obj_has_flag(wfSlash, LV_OBJ_FLAG_HIDDEN); }
    check("the Wi-Fi sign shows 4, 3, 2 and 1 bars as the signal weakens", bars);
    WiFi.up = false; step(1200);
    check("no connection: the sign has no lit bar and a red slash", wifiLevel == -1 && !lv_obj_has_flag(wfSlash, LV_OBJ_FLAG_HIDDEN));
    WiFi.up = true; WiFi.rssi = -58; step(1200);
    check("and it comes back with the connection", wifiLevel == 3 && lv_obj_has_flag(wfSlash, LV_OBJ_FLAG_HIDDEN));
    go(SC_IDLE); step(300);
    uint32_t began = homeBegin;
    step(30000);
    check("the opening of the first page plays once, not again after a quiet time", homeBegin == began);
    go(SC_SERVICE); step(300);
    check("and the pages answer again", curScr == SC_SERVICE);
    go(SC_IDLE); step(300);
  }
  jobs[0].st = jobs[1].st = JS_FREE; jobSave(0, g_ms); jobSave(1, g_ms);
  printf(fails ? "SIM TESTS FAILED\n" : "SIM TESTS PASSED\n");
  return fails ? 1 : 0;
}

// ---- render benchmark: `sim --bench [seconds]` renders the heaviest screens continuously (use with `sample`/perf to find hot spots)
#include <chrono>
static int runBench(int secs) {
  setup(); settle();
#if !KIOSK_DEMO
  backendProgramsReset(); backendOn(true); waitReady();
  payOpt = svcOpts[0][1];
#endif
  struct B { const char *n; int scr; };
  const B list[] = { { "idle", SC_IDLE }, { "service", SC_SERVICE }, { "pay", SC_PAY }, { "run-wash", SC_RUN }, { "done", SC_DONE } };
  for (const B &b : list) {
    svc = 0; pick = 1;
    if (b.scr == SC_RUN) { jobs[0].st = JS_FREE; jobStart(0, 1); }
    go((Scr)b.scr); step(600);
    int frames = 0; auto t0 = std::chrono::steady_clock::now();
    double lim = secs;
    while (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < lim) { g_ms += 16;
#if !KIOSK_DEMO
      mapiStep(g_ms);
#endif
      loop(); frames++; }
    double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("bench %-9s %6.2f ms/frame (%d frames)\n", b.n, el * 1000 / frames, frames);
  }
  return 0;
}

// ---- animation frames: `sim --home dir t1 t2 ...` (home page at those seconds after the opening starts), `sim --flood dir step_ms n` (the page transition)
static void rawShot(const char *dir, const char *name) {
  char p[256]; snprintf(p, sizeof p, "%s/%s.rgb", dir, name);
  FILE *f = fopen(p, "wb"); fwrite(g_fb, 1, sizeof g_fb, f); fclose(f);
}
static int runFrames(int argc, char **argv) {
  g_nvs["washable/owner"] = "Laundry Bersih Jaya"; g_nvs["washable/mid"] = "03"; g_nvs["washable/bright"] = "80";
  if (getenv("SIM_LANG")) g_nvs["washable/lang"] = getenv("SIM_LANG");
  if (getenv("SIM_THEME")) g_nvs["washable/theme"] = getenv("SIM_THEME");
  setup(); settle(); step(500);
  const char *dir = argv[2];
  if (!strcmp(argv[1], "--home")) {
    homeRestart(); uint32_t t0 = g_ms;
    for (int i = 3; i < argc; i++) {
      uint32_t want = (uint32_t)(atof(argv[i]) * 1000);
      while (g_ms - t0 < want) step(5);
      char n[32]; snprintf(n, sizeof n, "home-%s", argv[i]); rawShot(dir, n); printf("frame %s\n", n);
    }
  } else {
    int stepMs = atoi(argv[3]), n = atoi(argv[4]);
    lv_disp_trig_activity(NULL);
    showScreen(SC_SERVICE);
    for (int i = 0; i < n; i++) { step(stepMs); char nm[32]; snprintf(nm, sizeof nm, "flood-%03d", i); rawShot(dir, nm); }
    printf("frames: %d, screen=%d\n", n, (int)curScr);
  }
  return 0;
}

int main(int argc, char **argv) {
  if (argc > 2 && (!strcmp(argv[1], "--home") || !strcmp(argv[1], "--flood"))) return runFrames(argc, argv);
  if (argc > 1 && !strcmp(argv[1], "--bench")) return runBench(argc > 2 ? atoi(argv[2]) : 2);
  if (argc > 1 && !strcmp(argv[1], "--test")) return runTests();
  const char *dir = argc > 1 ? argv[1] : ".";
  g_nvs["washable/owner"] = "Laundry Bersih Jaya";
  g_nvs["washable/ownerid"] = "OWN-0042";
  g_nvs["washable/mid"] = "03";
  g_nvs["washable/ssid"] = "WarungWiFi";
  g_nvs["washable/apiurl"] = "https://api.washable.id";
  g_nvs["washable/bright"] = "80";
  if (getenv("SIM_LANG")) g_nvs["washable/lang"] = getenv("SIM_LANG");
  if (getenv("SIM_THEME")) g_nvs["washable/theme"] = getenv("SIM_THEME");
  setup();
  settle();
#if !KIOSK_DEMO
  rl.up = true; rl.helloOk = true; strlcpy(rl.fw, "0.3.0", sizeof rl.fw);     // a controller that answers
  backendProgramsReset(); backendOn(true); waitReady();                         // and a backend: three programs per machine, the made-up QR of the pictures for every order
  g_ctlEmu = true;
#endif
  shot(dir, "idle", 3600);                                        // the opening takes 3 s; the step loop is running
  evtMenu(NULL); shot(dir, "idle-menu", 300); evtMenu(NULL);        // dropdown open
  go(SC_ABOUT); shot(dir, "about", 500);
  go(SC_SERVICE);  shot(dir, "service");
  svc = 0; pick = 1; go(SC_CYCLE); shot(dir, "cycle-wash");
  svc = 1; pick = 1; go(SC_CYCLE); shot(dir, "cycle-dry");
  { static const Opt many[4] = { { "Hemat", 12000, 35 }, { "Reguler", 15000, 45 }, { "Intensif", 20000, 60 }, { "Selimut & bedcover", 35000, 90 } };   // a backend config can bring any number of programs
    Opt keep[MAX_OPTS]; memcpy(keep, svcOpts[0], sizeof keep); uint8_t kn = svcN[0];
    static const Opt five[5] = { { "Hemat", 12000, 35 }, { "Reguler", 15000, 45 }, { "Intensif", 20000, 60 }, { "Selimut & bedcover", 35000, 90 }, { "Sepatu", 25000, 40 } };   // the most the kiosk lists
    optsSet(0, five, 5); svc = 0; go(SC_CYCLE); shot(dir, "cycle-5programs");
    optsSet(0, many, 4); svc = 0; go(SC_CYCLE); shot(dir, "cycle-4programs");
    optsSet(0, many, 2); svc = 0; go(SC_CYCLE); shot(dir, "cycle-2programs");
    optsSet(0, keep, kn); }
#if KIOSK_DEMO
  { bool d = cfg.demo, u = rl.up, h = rl.helloOk; cfg.demo = false; rl.up = false; rl.helloOk = false; svc = 1; go(SC_CYCLE); shot(dir, "cycle-not-ready"); cfg.demo = d; rl.up = u; rl.helloOk = h; }
#else
  { g_ctlEmu = false; rl.up = false; rl.helloOk = false; svc = 1; go(SC_CYCLE); shot(dir, "cycle-not-ready"); rl.up = true; rl.helloOk = true; g_ctlEmu = true; }
  { backendOn(false); svc = 0; go(SC_CYCLE); shot(dir, "cycle-no-payment"); backendOn(true); waitReady(); }        // what a kiosk shows until it is connected to the payment backend
#endif
#if KIOSK_DEMO
  svc = 0; pick = 1; go(SC_PAY);   shot(dir, "pay", 600);
  go(SC_SUCCESS); shot(dir, "success", 1000);
  goRun(); settle();
#else
  svc = 0; pick = 1; payOpt = svcOpts[0][1]; go(SC_PAY);                          // the order is placed, the backend makes the QR
  for (int i = 0; i < 100 && lv_obj_has_flag(payQrObj, LV_OBJ_FLAG_HIDDEN); i++) step(50);
  shot(dir, "pay", 600);
  fake::backend.customerPays(fake::backend.pays.back().id);                          // the customer pays: the success page, then the START command begins the wash
  for (int i = 0; i < 100 && curScr != SC_SUCCESS; i++) step(50);
  shot(dir, "success", 1000);
  for (int i = 0; i < 200 && curScr != SC_RUN; i++) step(50);
  settle();
#endif
  jobs[0].startMs = g_ms - jobs[0].durMs * 45 / 100; step(1200);
  shot(dir, "run-wash", 300);
  svc = 1; pick = 1; jobStart(1, 1); jobs[1].startMs = g_ms - jobs[1].durMs * 30 / 100; showScreen(SC_RUN); settle();
  shot(dir, "run-dry", 1100);
  jobs[1].startMs = g_ms - jobs[1].durMs; step(300); settle();
  shot(dir, "done", 900);
  svc = 0; jobs[0].st = JS_RUN; jobs[0].opt = 1; jobs[0].startMs = g_ms - jobs[0].durMs * 60 / 100;
  jobStart(1, 0); jobs[1].startMs = g_ms - jobs[1].durMs * 20 / 100;
  go(SC_IDLE); shot(dir, "idle-running", 3800);
  go(SC_SERVICE); shot(dir, "service-busy", 1200);
  jobs[1].st = JS_FREE; go(SC_SERVICE); shot(dir, "service-parallel", 1200);          // washing, and the dryer can be ordered meanwhile
  jobs[0].st = jobs[1].st = JS_FREE;
#if KIOSK_DEMO
  go(SC_MASK); shot(dir, "member-ask");
  mDigits[0] = 0; strlcpy(mDigits, "81234567890", sizeof mDigits); go(SC_PHONE); shot(dir, "member-phone", 500);
  go(SC_CHECK); shot(dir, "member-check", 600);
  go(SC_OTP); shot(dir, "member-otp", 500);
  memberActive = true; go(SC_MHOME); shot(dir, "member-home");
  memberActive = false;
#else
  g_ctlEmu = false;                                                   // the next pages set what they show of the controller themselves
#endif
  go(SC_PIN); shot(dir, "pin", 500);
  go(SC_SETTINGS); shot(dir, "settings", 600);
  for (uint32_t i = 0; i < lv_obj_get_child_cnt(lv_scr_act()); i++) { lv_obj_t *c = lv_obj_get_child(lv_scr_act(), i); if (lv_obj_get_height(c) == 382) lv_obj_scroll_by(c, 0, -240, LV_ANIM_OFF); }
  shot(dir, "settings-bottom", 300);                                  // the list scrolled down: the brightness slider, the language, the reset
  go(SC_WIFI); shot(dir, "wifi", 600);
  evtScan(NULL); step(1500); shot(dir, "wifi-list", 600);
  go(SC_SETTINGS); openEdit("Pemilik", "Nama pemilik atau usaha", cfg.owner, sizeof cfg.owner, false, false, 0, SC_SETTINGS, onCfgSaved); settle(); shot(dir, "edit", 500);
  { // the on-screen keyboard: typing, popover of the pressed key, symbols, web address, PIN
    char keep[32]; strlcpy(keep, cfg.owner, sizeof keep);
    cfg.owner[0] = 0; go(SC_SETTINGS); openEdit("Pemilik", "Nama pemilik atau usaha", cfg.owner, sizeof cfg.owner, false, false, 0, SC_SETTINGS, onCfgSaved); settle();
    shot(dir, "edit-new", 300);                                          // empty: starts in capitals
    tapKey("B"); tapKey("u"); tapKey("d"); tapKey("i");
    for (int id = 0; id < 60; id++) { const char *t = lv_btnmatrix_get_btn_text(edKb, id); if (t && !strcmp(t, "k")) { int x, y; keyPos(id, &x, &y); hold(x, y); break; } }
    shot(dir, "edit-typing", 100); release();                            // finger on a key: its popover
    tapKey("1#"); shot(dir, "edit-symbols", 200);
    strlcpy(cfg.owner, keep, sizeof cfg.owner);
    snprintf(wifiHint, sizeof wifiHint, "Jaringan: %s", "WarungWiFi"); wifiPass[0] = 0;
    go(SC_SETTINGS); openEdit("Kata sandi", wifiHint, wifiPass, sizeof wifiPass, false, true, 0, SC_WIFI, onWifiPass); settle();
    tapKey("ABC"); tapKey("W"); tapKey("a"); tapKey("r"); tapKey("u"); tapKey("n"); tapKey("g"); tapKey("2"); tapKey("0"); tapKey("2"); tapKey("4"); tapKey("1#"); tapKey("!");
    tap(286, 147); shot(dir, "edit-password", 300);                                  // the eye shows what was typed
    go(SC_SETTINGS); openEdit("PIN admin", "Tepat 6 angka", cfg.pin, 7, true, true, 6, SC_SETTINGS, onCfgSaved); settle(); tapPad(4); tapPad(2); tapPad(7); shot(dir, "edit-pin", 300);
  }
  rl.up = true; rl.helloOk = true; rl.mask = 0x03; strlcpy(rl.fw, "0.3.0", sizeof rl.fw);
  rlMeters[0] = { true, 2304, 12480, 28450, 1234567 }; rlMeters[1] = {};          // washer meter answering, dryer meter not
  go(SC_RTEST); shot(dir, "relay-test", 500); rl.mask = 0;
  rl.up = true; rl.helloOk = true; strlcpy(rl.fw, "0.3.0", sizeof rl.fw); strlcpy(rl.rst, "power", sizeof rl.rst);
  rl.rxOk = 18234; rl.rxBad = 2; rl.cmdFail = 1; rl.upSec = 5421; rl.mask = 0x03;
  svc = 0; jobStart(0, 1); jobs[0].startMs = g_ms - jobs[0].durMs * 40 / 100;
  go(SC_INFO); shot(dir, "info", 400);
  lv_obj_scroll_to_y(infoList, 330, LV_ANIM_OFF); shot(dir, "info-2", 400);
  lv_obj_scroll_to_y(infoList, 660, LV_ANIM_OFF); shot(dir, "info-3", 400);
  lv_obj_scroll_to_y(infoList, 2000, LV_ANIM_OFF); shot(dir, "info-4", 400);
  jobs[0].st = JS_FREE;
  go(SC_WEB); shot(dir, "web", 600);
  WiFi.up = false; step(1200); shot(dir, "web-nowifi", 300); WiFi.up = true;
  // health check: healthy, attention (watchdog reset, a few lost pings), failure (no controller)
  rh = {}; rh.state = RH_DONE; rh.pingN = 10; rh.pingSent = 10; rh.pingOk = 10; rh.rttAvgUs = 11800; rh.rttMaxUs = 15000; rh.stGot = true; rh.stN = 10; rh.stOk = 10; rh.stRttMs = 12; rh.stMaxMs = 15;
  rh.infoGot = true; rh.ctlRx = 4210; rh.ctlTx = 4388; rh.ctlBad = 0; rl.rxBad = 0; strlcpy(rl.rst, "power", sizeof rl.rst);
  go(SC_HEALTH); shot(dir, "health-ok", 700);
  rh.pingOk = 8; rh.stOk = 9; rh.ctlBad = 3; strlcpy(rl.rst, "iwdg", sizeof rl.rst);
  step(400); shot(dir, "health-warn", 300);
  rh = {}; rh.state = RH_DONE; rh.linkFail = true; rl.up = false; rl.helloOk = false;
  step(400); shot(dir, "health-fail", 300);
  rl.up = true; rl.helloOk = true;
  rh = {}; rh.state = RH_PING; rh.pingN = 10; rh.pingSent = 6; rh.pingOk = 6; rh.rttAvgUs = 12100;
  step(400); shot(dir, "health-run", 300);
  svc = 0; jobs[0].st = JS_DONE; go(SC_DONE); shot(dir, "done-wash", 900); jobs[0].st = JS_FREE;
  jobs[0].st = JS_FREE;
  strlcpy(ota.latest, "1.2.0", sizeof ota.latest); ota.state = OTA_DOWNLOADING; ota.progress = 62;
  go(SC_OTA); shot(dir, "ota", 1200);
  printf("LINT total: %d\n", lintTotal);
  return 0;
}
