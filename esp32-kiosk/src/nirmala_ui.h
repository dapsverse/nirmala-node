// Nirmala look: the first page with its short opening. (Page changes are plain and instant: nothing animated can hang or run out of memory.)
// Included once by main.cpp (single translation unit; uses its helpers and state). Ported from the design file nirmala-kiosk-home.html.
//
//  Home page: one object draws everything (the logo, "nirmala" written on, the Cuci > Bayar > Beres steps, the start button). The opening plays
//  once, each time the page is entered (about 2 s); after it the page is still, only the lit step moves on (Cuci, Kering, Bayar, Beres).
//  Touching the screen (not the gear) starts.
#pragma once

// ------------------------------------------------------------------ easing
static inline float nClamp(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
static inline float nSeg(float t, float a, float b) { return nClamp((t - a) / (b - a)); }
static inline float nMix(float a, float b, float p) { return a + (b - a) * p; }
static inline float nInQuad(float p) { return p * p; }
static inline float nOutCubic(float p) { float q = 1 - p; return 1 - q * q * q; }
static inline float nInOutCubic(float p) { if (p < .5f) return 4 * p * p * p; float q = -2 * p + 2; return 1 - q * q * q / 2; }
static inline float nOutBack(float p) { const float c = 1.70158f; float q = p - 1; return 1 + (c + 1) * q * q * q + c * q * q; }
#define N_TAU 6.2831853f

// palette of the design (the C_* macros of main.cpp are the same colours)
// the first page's palette. The first group is the same in both themes; the second follows the theme (g_light, see the colour macros of main.cpp)
#define HC_INK   0x0A2E3E                      // dark navy: text on aqua
#define HC_AQUA  0x5CE0D4
#define HC_WARM  0xFFC857
#define HC_BG     (g_light ? 0xE4F5F4u : 0x0A2E3Eu)       // page background
#define HC_WHITE  (g_light ? 0x0A2E3Eu : 0xFFFFFFu)       // text and icon lines (dark ink on the light page)
#define HC_DEEP   (g_light ? 0xFFFFFFu : 0x0F4659u)       // circles and the gear button
#define HC_WAVE1  (g_light ? 0xCDE7E6u : 0x0F4659u)       // the two waves at the bottom
#define HC_WAVE2  (g_light ? 0x9FD6D3u : 0x17697Au)
#define HC_MUTED  (g_light ? 0x5A8089u : 0xB5D3DAu)
#define HC_RING   (g_light ? 0x8DB8BBu : 0x2A6272u)
#define HC_LOGO   (g_light ? 0x17697Au : 0x5CE0D4u)       // the big mark
#define HC_SOFT   (g_light ? 0x2B9FA6u : 0x5CE0D4u)       // bubbles, ripples, dotted path
#define HC_AQUA_T (g_light ? 0x0B7C86u : 0x5CE0D4u)       // aqua as text
#define HC_WARM_T (g_light ? 0xA86F00u : 0xFFC857u)       // warm as text
#define HC_OK    0x3BDB7F
#define HC_OFF   0xFF6B6B

// ------------------------------------------------------------------ drawing primitives (all coordinates are screen pixels)
static lv_draw_ctx_t *hc = NULL;
static inline int ri(float v) { return (int)floorf(v + 0.5f); }

static void hRect(float x1, float y1, float x2, float y2, uint32_t col, int opa, int radius = 0) {
  if (opa <= 0) return;
  lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
  d.bg_color = lv_color_hex(col); d.bg_opa = (lv_opa_t)(opa > 255 ? 255 : opa); d.radius = radius; d.border_width = 0;
  lv_area_t a = { (lv_coord_t)ri(x1), (lv_coord_t)ri(y1), (lv_coord_t)(ri(x2) - 1), (lv_coord_t)(ri(y2) - 1) };
  if (a.x2 < a.x1 || a.y2 < a.y1) return;
  lv_draw_rect(hc, &d, &a);
}
static void hDisc(float cx, float cy, float rx, float ry, uint32_t col, int opa) { hRect(cx - rx, cy - ry, cx + rx, cy + ry, col, opa, LV_RADIUS_CIRCLE); }
static void hOutline(float x1, float y1, float x2, float y2, int radius, int w, uint32_t col, int opa) {   // rectangle (or circle) outline
  if (opa <= 0) return;
  lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
  d.bg_opa = LV_OPA_TRANSP; d.border_width = w < 1 ? 1 : w; d.border_color = lv_color_hex(col); d.border_opa = (lv_opa_t)(opa > 255 ? 255 : opa); d.radius = radius;
  lv_area_t a = { (lv_coord_t)ri(x1), (lv_coord_t)ri(y1), (lv_coord_t)(ri(x2) - 1), (lv_coord_t)(ri(y2) - 1) };
  if (a.x2 <= a.x1 || a.y2 <= a.y1) return;
  lv_draw_rect(hc, &d, &a);
}
static void hRing(float cx, float cy, float rx, float ry, float w, uint32_t col, int opa) { hOutline(cx - rx, cy - ry, cx + rx, cy + ry, LV_RADIUS_CIRCLE, ri(w), col, opa); }
static void hLine(float x1, float y1, float x2, float y2, float w, uint32_t col, int opa) {
  if (opa <= 0) return;
  lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d);
  d.color = lv_color_hex(col); d.opa = (lv_opa_t)(opa > 255 ? 255 : opa); d.width = w < 1 ? 1 : ri(w); d.round_start = d.round_end = 1;
  lv_point_t p1 = { (lv_coord_t)ri(x1), (lv_coord_t)ri(y1) }, p2 = { (lv_coord_t)ri(x2), (lv_coord_t)ri(y2) };
  lv_draw_line(hc, &d, &p1, &p2);
}
static void hText(const char *s, float cx, float cy, const lv_font_t *f, uint32_t col, int opa) {
  if (opa <= 0 || !s || !s[0]) return;
  lv_draw_label_dsc_t d; lv_draw_label_dsc_init(&d);
  d.font = f; d.color = lv_color_hex(col); d.opa = (lv_opa_t)(opa > 255 ? 255 : opa);
  lv_point_t sz; lv_txt_get_size(&sz, s, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  lv_area_t a = { (lv_coord_t)ri(cx - sz.x / 2.0f), (lv_coord_t)ri(cy - sz.y / 2.0f), 0, 0 };
  a.x2 = a.x1 + sz.x; a.y2 = a.y1 + sz.y;
  lv_draw_label(hc, &d, &a, s, NULL);
}
// 8-bit alpha bitmap blitted straight to the draw context (no image cache, no transform): LVGL 8.3 cannot scale alpha-only images.
// Its top-left corner is at (x1, y1); `col` is the ink colour.
static void hA8(const uint8_t *buf, int w, int h, int x1, int y1, uint32_t col, int opa) {
  if (opa <= 0) return;
  lv_draw_img_dsc_t d; lv_draw_img_dsc_init(&d);
  d.recolor = lv_color_hex(col); d.recolor_opa = LV_OPA_COVER; d.opa = (lv_opa_t)(opa > 255 ? 255 : opa);
  lv_area_t a = { (lv_coord_t)x1, (lv_coord_t)y1, (lv_coord_t)(x1 + w - 1), (lv_coord_t)(y1 + h - 1) };
  lv_area_t vis;
  if (!_lv_area_intersect(&vis, &a, hc->clip_area)) return;
  hc->draw_img_decoded(hc, &d, &a, buf, LV_IMG_CF_ALPHA_8BIT);
}
static inline void hImg(const lv_img_dsc_t *img, float cx, float footY, uint32_t col, int opa) {      // native size, bottom centre at (cx, footY)
  hA8(img->data, img->header.w, img->header.h, ri(cx - img->header.w / 2.0f), ri(footY) - img->header.h + 1, col, opa);
}

// ------------------------------------------------------------------ home page state
static lv_obj_t *homeObj = NULL;
static lv_timer_t *homeTimer = NULL;
static bool homePressed = false, homeChips = false;
static uint32_t homeBegin = 0, homeNow = 0;
static int homeBeatShown = -1;
#define H_SPEED   1.5f                     // the opening runs this much faster than its design (about 2 s)
#define H_INTRO   3.0f                     // design seconds until the steps start to move on
#define H_BEAT_MS 1500UL                   // the lit step moves on this often

static void homeRestart() { homeBegin = millis(); homeNow = homeBegin; homeBeatShown = -1; }

// wordmark centre lines: x16 logo units -> screen (design transform: scale .74, logo (220.3, 58) at screen (160, 190))
static inline float wmX(int16_t v) { return 160 + (v / 16.0f - 220.3f) * 0.74f; }
static inline float wmY(int16_t v, float dy) { return 190 + (v / 16.0f - 58.0f + dy) * 0.74f; }

static inline bool hVis(float y1, float y2) { return hc->clip_area->y2 >= y1 && hc->clip_area->y1 <= y2; }   // does the current redraw chunk touch these rows?

static void homeWater(float t) {
  if (!hVis(370, SCREEN_H)) return;
  const float rise = nOutCubic(nSeg(t, .6f, 1.7f));
  if (rise <= 0) return;
  const float drop = (1 - rise) * 70;
  struct W { float base, amp, len, phase; uint32_t col; };
  const W waves[2] = { { 443, 5, 190, 1.0f, HC_WAVE1 }, { 458, 4, 140, 2.5f, HC_WAVE2 } };      // two still waves
  for (int w = 0; w < 2; w++)
    for (int x = 0; x < SCREEN_W; x += 8) {
      float y = waves[w].base + drop + sinf((x + 4) / waves[w].len * N_TAU + waves[w].phase) * waves[w].amp;
      hRect(x, y, x + 8, SCREEN_H, waves[w].col, 255);
    }
}

// the logo mark: it fades in at its stored size (no scaling, nothing allocated)
static void homeMark(float t) {
  if (t <= .15f || !hVis(40, 170)) return;
  hImg(&brand_mark_l, 160, 154, HC_LOGO, ri(nSeg(t, .15f, .9f) * 255));
}

static void homeWordmark(float t) {
  if (t < .9f || !hVis(150, 235)) return;
  for (int L = 0; L < BRAND_WM_LETTERS; L++) {
    float a = .9f + .08f * L, p = nInOutCubic(nSeg(t, a, a + .42f));
    if (p <= 0) continue;
    float dy = 6 * (1 - nOutCubic(nSeg(t, a, a + .5f)));
    float total = 0;
    for (int l = brand_wm_first[L]; l < brand_wm_first[L + 1]; l++) {
      const int16_t *pt = brand_wm_pts + brand_wm_line[l * 2] * 2;
      for (int k = 1; k < brand_wm_line[l * 2 + 1]; k++) total += hypotf((pt[k * 2] - pt[k * 2 - 2]) / 16.0f, (pt[k * 2 + 1] - pt[k * 2 - 1]) / 16.0f);
    }
    float left = total * p;
    for (int l = brand_wm_first[L]; l < brand_wm_first[L + 1] && left > 0; l++) {
      const int16_t *pt = brand_wm_pts + brand_wm_line[l * 2] * 2;
      int n = brand_wm_line[l * 2 + 1];
      for (int k = 1; k < n && left > 0; k++) {
        float x0 = pt[k * 2 - 2] / 16.0f, y0 = pt[k * 2 - 1] / 16.0f, x1 = pt[k * 2] / 16.0f, y1 = pt[k * 2 + 1] / 16.0f;
        float d = hypotf(x1 - x0, y1 - y0), q = d > 0 ? fminf(1.0f, left / d) : 1;
        hLine(wmX(pt[k * 2 - 2]), wmY(pt[k * 2 - 1], dy), 160 + (nMix(x0, x1, q) - 220.3f) * 0.74f, 190 + (nMix(y0, y1, q) - 58 + dy) * 0.74f, 4.4f, HC_WHITE, 255);
        left -= d;
      }
    }
  }
  if (t > 1.5f) {   // the dot of the i lands as a droplet
    float b = nSeg(t, 1.72f, 1.92f), lift = 24 * (1 - nInQuad(nSeg(t, 1.5f, 1.72f))) + 5 * sinf(3.14159f * b);
    float squash = sinf(3.14159f * nSeg(t, 1.72f, 1.82f)), w = nSeg(t, 1.72f, 2.0f);
    const uint32_t ink = HC_WHITE;                                   // the droplet turns from aqua into the colour of the letters
    uint32_t col = ((uint32_t)nMix(92, (ink >> 16) & 255, w) << 16) | ((uint32_t)nMix(224, (ink >> 8) & 255, w) << 8) | (uint32_t)nMix(212, ink & 255, w);
    float cx = 160 + (143.76f - 220.3f) * 0.74f, cy = 190 + (35.64f - lift - 58) * 0.74f;
    hDisc(cx, cy, 3.8f * .74f * (1 + .35f * squash), 3.8f * .74f * (1 - .3f * squash), col, ri(nSeg(t, 1.5f, 1.57f) * 255));
  }
}

// ---- the three steps: washer / QRIS / shirt icons (and a dryer for the second beat), drawn with lines so they can animate
struct IcoCtx { float cx, cy, sx, sy, lw; uint32_t col; int opa; };
static void icLine(const IcoCtx &c, float x1, float y1, float x2, float y2) { hLine(c.cx + x1 * c.sx, c.cy + y1 * c.sy, c.cx + x2 * c.sx, c.cy + y2 * c.sy, c.lw, c.col, c.opa); }
static void icBox(const IcoCtx &c, float x1, float y1, float x2, float y2, float r) { hOutline(c.cx + x1 * c.sx, c.cy + y1 * c.sy, c.cx + x2 * c.sx, c.cy + y2 * c.sy, ri(r * c.sy), ri(c.lw), c.col, c.opa); }
static void icFill(const IcoCtx &c, float x1, float y1, float x2, float y2) { hRect(c.cx + x1 * c.sx, c.cy + y1 * c.sy, c.cx + x2 * c.sx, c.cy + y2 * c.sy, c.col, c.opa); }
static void icDot(const IcoCtx &c, float x, float y, float r) { hDisc(c.cx + x * c.sx, c.cy + y * c.sy, r * c.sx, r * c.sy, c.col, c.opa); }
static void icRing(const IcoCtx &c, float x, float y, float r) { hRing(c.cx + x * c.sx, c.cy + y * c.sy, r * c.sx, r * c.sy, c.lw, c.col, c.opa); }

static void iconWasher(const IcoCtx &c, float a) {
  icBox(c, -13, -15, 13, 15, 5); icLine(c, -13, -7, 13, -7); icDot(c, -7, -11, 1.4f); icDot(c, -2, -11, 1.4f); icRing(c, 0, 4, 7.5f);
  float ang = a * N_TAU * 1.5f, ca = cosf(ang), sa = sinf(ang), px = -6, py = 0;       // the swirl in the drum turns
  for (int i = 1; i <= 8; i++) {
    float u = i / 8.0f, v = 1 - u;
    float x = v*v*v*-6 + 3*v*v*u*-3 + 3*v*u*u*3 + u*u*u*6, y = 3*v*v*u*-4 + 3*v*u*u*4;
    icLine(c, (px * ca - py * sa) * .8f, 4 + (px * sa + py * ca) * .8f, (x * ca - y * sa) * .8f, 4 + (x * sa + y * ca) * .8f);
    px = x; py = y;
  }
}
static void iconQr(const IcoCtx &c, float a) {
  static const float Q[3][2] = { {-13,-13}, {3,-13}, {-13,3} };
  for (int i = 0; i < 3; i++) { icBox(c, Q[i][0], Q[i][1], Q[i][0] + 10, Q[i][1] + 10, 2); icFill(c, Q[i][0] + 3.5f, Q[i][1] + 3.5f, Q[i][0] + 6.5f, Q[i][1] + 6.5f); }
  static const float S[5][2] = { {3,3}, {10,3}, {6.5f,6.5f}, {3,10}, {10,10} };
  for (int i = 0; i < 5; i++) icFill(c, S[i][0], S[i][1], S[i][0] + 3.5f, S[i][1] + 3.5f);
  float k = nSeg(a, .3f, .84f);
  if (k > 0 && k < 1) { float y = -cosf(k * N_TAU) * 15; IcoCtx s = c; s.lw = 1.6f * c.sy; icLine(s, -19, y, 19, y); }
}
static void iconShirt(const IcoCtx &c, float a) {
  static const float P[10][2] = { {-6,-13}, {-15,-7}, {-11,0}, {-8,-2}, {-8,14}, {8,14}, {8,-2}, {11,0}, {15,-7}, {6,-13} };
  for (int i = 1; i < 10; i++) icLine(c, P[i - 1][0], P[i - 1][1], P[i][0], P[i][1]);
  icLine(c, 6, -13, 3, -8.5f); icLine(c, 3, -8.5f, 0, -7.5f); icLine(c, 0, -7.5f, -3, -8.5f); icLine(c, -3, -8.5f, -6, -13);   // collar
  float p = a > 0 ? nSeg(a, .08f, .4f) : 1;                                                     // the tick draws itself while the step is active
  if (p > 0) {
    float q = nSeg(p, 0, .4f), r = nSeg(p, .4f, 1);
    icLine(c, -4, 4, nMix(-4, -1, q), nMix(4, 7, q));
    if (r > 0) icLine(c, -1, 7, nMix(-1, 4.5f, r), nMix(7, 1, r));
  }
}
static void iconDryer(const IcoCtx &c, float a) {
  icBox(c, -13, -15, 13, 15, 5); icLine(c, -13, -7, 13, -7); icFill(c, 3, -12.2f, 9, -9.8f); icRing(c, 0, 4, 8.5f);
  for (int k = 0; k < 3; k++) {                                                                 // warm air rising
    float x = -3.6f + 3.6f * k, px = x + sinf(-1 * .95f + a * N_TAU * 3) * 1.3f, py = -1;
    for (int y = 0; y <= 9; y += 2) {
      float nx = x + sinf(y * .95f + a * N_TAU * 3) * 1.3f;
      if (y > 0) icLine(c, px, py, nx, (float)y);
      px = nx; py = (float)y;
    }
  }
}
static void drawIcon(int kind, const IcoCtx &c, float a) {   // kind 0 washer, 1 qr, 2 shirt, 3 dryer
  if (kind == 0) iconWasher(c, a); else if (kind == 1) iconQr(c, a); else if (kind == 2) iconShirt(c, a); else iconDryer(c, a);
}

static void homeSteps(float t) {
  if (!hVis(222, 342)) return;
  const float xs[3] = { 62, 160, 258 }, y = 258, r = 29;
  const bool running = t >= H_INTRO;
  const int beat = running ? (int)((homeNow - homeBegin) / H_BEAT_MS) % 4 : 0;
  static const int ACT[4] = { 0, 0, 1, 2 };                       // the first step takes two beats (Cuci, then Kering)
  const int active = running ? ACT[beat] : -1;
  const bool dry = running && beat > 0 && beat < 2;
  for (int g = 0; g < 2; g++)                                      // dotted path between the steps
    for (int k = 0; k < 3; k++) hDisc(xs[g] + 40 + k * 9, y, 2.0f, 2.0f, HC_SOFT, ri(nSeg(t, 2.2f + .1f * g, 2.5f + .1f * g) * .45f * 255));
  for (int i = 0; i < 3; i++) {
    float pop = nOutBack(nSeg(t, 1.9f + .15f * i, 2.35f + .15f * i));
    if (pop <= 0) continue;
    bool on = i == active, isDry = i == 0 && dry;
    uint32_t hue = isDry ? HC_WARM : HC_AQUA;
    int kind = isDry ? 3 : (i == 0 ? 0 : (i == 1 ? 1 : 2));
    float cx = xs[i];
    hDisc(cx, y, r * pop, r * pop, on ? hue : HC_DEEP, 255);
    IcoCtx ic = { cx, y, pop, pop, 2.4f * pop, on ? HC_INK : HC_WHITE, 255 };
    drawIcon(kind, ic, 0);
    hRing(cx, y, r * pop, r * pop, 2 * pop, on ? hue : HC_RING, 255);
    int lop = ri(nSeg(t, 2.05f + .15f * i, 2.4f + .15f * i) * 255);
    const char *label = i == 0 ? tr(isDry ? "Kering" : "Cuci") : tr(i == 1 ? "Bayar" : "Beres");
    hText(label, cx, 305, &f_fredoka_20, on ? (isDry ? HC_WARM_T : HC_AQUA_T) : HC_WHITE, lop);
    if (i == 0) for (int k = 0; k < 2; k++) hDisc(cx - 6 + 12 * k, 323, 3, 3, (k == 1) == dry ? (k ? HC_WARM_T : HC_AQUA_T) : HC_RING, lop);
    if (i == 1) hText(tr("QRIS"), cx, 323, &f_nunito_14, HC_MUTED, lop);
  }
}

static void homeButton(float t) {
  float p = nSeg(t, 2.35f, 2.85f);
  if (p <= 0 || !hVis(325, 415)) return;
  const float x = 28, y = 344 + (1 - nOutBack(p)) * 36, w = 264, h = 54;
  int op = ri(nSeg(t, 2.35f, 2.6f) * 255);
  float inset = homePressed ? 5.0f : 0;
  hRect(x + inset, y + inset / 2, x + w - inset, y + h - inset / 2, HC_AQUA, op, LV_RADIUS_CIRCLE);
  hText(tr("Sentuh untuk mulai"), 148, y + h / 2 + 1, &f_fredoka_20, HC_INK, op);
  hLine(264, y + 20, 271, y + 27, 3.2f, HC_INK, op); hLine(271, y + 27, 264, y + 34, 3.2f, HC_INK, op);
}

// the Wi-Fi sign: four bars, as many lit as the signal is strong; no connection = dim bars with a red slash. level: -1 none, 1..4 (wifiLevel in main.cpp)
static int homeWifi = -1;
static void hWifi(float x, float baseY, int level, int op) {
  static const float H[4] = { 6, 10, 14, 18 };
  const uint32_t lit = g_light ? 0x0B7C86u : 0x5CE0D4u;
  for (int i = 0; i < 4; i++)
    hRect(x + i * 7, baseY - H[i], x + i * 7 + 4, baseY, level > i ? lit : HC_RING, op, 1);
  if (level < 0) hLine(x - 2, baseY + 1, x + 29, baseY - 20, 2.4f, HC_OFF, op);
}

static void homeGear(float t) {
  int op = ri(nSeg(t, 2.4f, 2.9f) * 255);
  hDisc(292, 28, 17, 17, HC_DEEP, op);
  if (g_light) hRing(292, 28, 17, 17, 1.6f, HC_RING, op);
  hText(LV_SYMBOL_SETTINGS, 292, 28, &lv_font_montserrat_16, HC_WHITE, op);
  hWifi(240, 37, homeWifi, op);
}

static void homeDraw(lv_event_t *e) {
  hc = lv_event_get_draw_ctx(e);
  float t = (homeNow - homeBegin) / 1000.0f * H_SPEED;
  hRect(0, 0, SCREEN_W, SCREEN_H, HC_BG, 255);
  homeWater(t); homeMark(t); homeWordmark(t); homeSteps(t); homeButton(t);
  if (!homeChips && cfg.owner[0] && t > 2.6f) {
    char ow[64]; snprintf(ow, sizeof ow, "Dikelola oleh %s", cfg.owner);
    hText(ow, 160, 421, &f_nunito_14, HC_MUTED, ri(nSeg(t, 2.6f, 3.0f) * 255));
  }
  homeGear(t);
  hc = NULL;
}

static void homeInvalidate(int y1, int y2) { if (!homeObj) return; lv_area_t a = { 0, (lv_coord_t)y1, SCREEN_W - 1, (lv_coord_t)(y2 > SCREEN_H - 1 ? SCREEN_H - 1 : y2) }; lv_obj_invalidate_area(homeObj, &a); }

static void homeTick(lv_timer_t *) {
  if (!homeObj) return;
  homeNow = millis();
  float t = (homeNow - homeBegin) / 1000.0f * H_SPEED;
  if (t < H_INTRO + .3f) { homeInvalidate(0, SCREEN_H - 1); return; }           // the opening
  int beat = (int)((homeNow - homeBegin) / H_BEAT_MS) % 4;
  if (beat != homeBeatShown) { homeBeatShown = beat; homeInvalidate(222, 342); }  // the lit step moves on; nothing else is redrawn
}

static void homeEvt(lv_event_t *e) {
  lv_event_code_t c = lv_event_get_code(e);
  if (c == LV_EVENT_DRAW_MAIN) homeDraw(e);
  else if (c == LV_EVENT_PRESSED) { homePressed = true; homeInvalidate(325, 415); }
  else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) { homePressed = false; homeInvalidate(325, 415); }
  else if (c == LV_EVENT_CLICKED) showScreen(SC_SERVICE);
}

static void homeStop() {
  if (homeTimer) { lv_timer_del(homeTimer); homeTimer = NULL; }
  homeObj = NULL; homePressed = false;
}

static lv_obj_t *mkHome(lv_obj_t *scr) {
  homeStop();
  homeObj = lv_obj_create(scr);
  lv_obj_remove_style_all(homeObj);
  lv_obj_set_pos(homeObj, 0, 0);
  lv_obj_set_size(homeObj, SCREEN_W, SCREEN_H);
  lv_obj_clear_flag(homeObj, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(homeObj, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(homeObj, homeEvt, LV_EVENT_ALL, NULL);
  homeRestart();
  homeTimer = lv_timer_create(homeTick, 50, NULL);
  return homeObj;
}

