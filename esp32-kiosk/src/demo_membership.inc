// Presentation build only (KIOSK_DEMO=1): included by main.cpp at the place where it was written, so it uses main.cpp's statics.
// The production build does not include this file.
// ============================== MEMBERSHIP ==============================
// Demo data: any number is "found", the code is always MEMBER_DEMO_OTP, points/coupons are sample values kept in RAM.
// Replace memberLookup/verify with calls to the backend (cfg.apiUrl + cfg.apiKey) when it exists.
#define MEMBER_NAME      "Budi"
#define MEMBER_FULL      "Budi S."
#define MEMBER_TIER      "Member Silver"
#define MEMBER_DEMO_OTP  "123456"
#define OTP_RESEND_SEC   60

static bool memberActive = false;
static char mDigits[12] = "";
static char mOtp[8] = "";
static int mPoints = 1250, mTab = 0;
static bool mUsed[3], mClaimed[3];
static Scr memberBack = SC_IDLE;           // where "back" on the phone screen leads

static void memberReset() {
  memberActive = false; mDigits[0] = 0; mOtp[0] = 0; mPoints = 1250; mTab = 0;
  for (int i = 0; i < 3; i++) mUsed[i] = mClaimed[i] = false;
}
// mode 0: "812 3456 7890"   1: "+62 812-3456-7890"   2: "+62 812-••••-7890"
static void fmtPhone(char *out, size_t n, int mode) {
  String d = mDigits;
  String g1 = d.substring(0, 3), g2 = d.length() > 3 ? d.substring(3, 7) : "", g3 = d.length() > 7 ? d.substring(7, 11) : "";
  if (mode == 0) {
    String s = g1; if (g2.length()) s += " " + g2; if (g3.length()) s += " " + g3;
    snprintf(out, n, "%s", s.c_str());
  } else if (mode == 1) {
    snprintf(out, n, "+62 %s-%s-%s", g1.c_str(), g2.c_str(), g3.c_str());
  } else {
    snprintf(out, n, "+62 %s-••••-%s", g1.c_str(), d.length() >= 4 ? d.substring(d.length() - 4).c_str() : "");
  }
}

// 3x4 numeric keypad (0-9, 10 = clear, 11 = backspace)
static void mkKeypad(lv_obj_t *p, int x, int y, int kw, int kh, int gap, lv_event_cb_t cb, int vgap = 6) {
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 3; c++) {
      int code = (r < 3) ? r * 3 + c + 1 : (c == 0 ? 10 : (c == 1 ? 0 : 11));
      lv_obj_t *b = mkClickBox(p, x + c * (kw + gap), y + r * (kh + vgap), kw, kh, C_NAVY2, 14, cb, (void *)(intptr_t)code);
      lv_obj_set_style_bg_color(b, C_NAVY3, LV_STATE_PRESSED);
      lv_obj_t *l;
      if (code == 10) l = mkLbl(b, "C", &f_fredoka_20, C_LIGHT);
      else if (code == 11) l = mkLbl(b, LV_SYMBOL_BACKSPACE, &lv_font_montserrat_20, C_LIGHT);
      else { char t[2] = { (char)('0' + code), 0 }; l = mkLbl(b, t, &f_fredoka_28, C_WHITE); }
      lv_obj_center(l);
    }
}

static void coinCb(void *var, int32_t w) {          // coin "flips" by squeezing its face
  lv_obj_t *o = (lv_obj_t *)var;
  lv_obj_set_width(o, w);
  lv_obj_set_x(o, lv_obj_get_user_data(o) ? (int)(intptr_t)lv_obj_get_user_data(o) - w / 2 : 0);
}
static lv_obj_t *mkCoin(lv_obj_t *p, int x, int y, int size) {
  lv_obj_t *c = mkBox(p, x, y, size, size, C_ORANGE, LV_RADIUS_CIRCLE);
  int f = size * 70 / 100;
  lv_obj_t *face = mkBox(c, (size - f) / 2, (size - f) / 2, f, f, lv_color_hex(0xFFE08F), LV_RADIUS_CIRCLE);
  lv_obj_set_style_border_width(face, 2, 0);
  lv_obj_set_style_border_color(face, C_NAVY, 0);
  lv_obj_set_user_data(face, (void *)(intptr_t)(size / 2));
  lv_obj_t *l = mkLbl(face, "N", &f_fredoka_20, C_NAVY);
  lv_obj_center(l);
  animStart(face, coinCb, f, 4, 1500, 0, true, 1500);
  return c;
}

// ---------------------------------------- Ask: "Kamu member Nirmala?"
static void evtAskYes(lv_event_t *) { memberBack = SC_MASK; showScreen(SC_PHONE); }
static void evtAskNo(lv_event_t *)  { showScreen(SC_CYCLE); }
static void riseCb(void *var, int32_t v) {
  lv_obj_t *o = (lv_obj_t *)var;
  lv_obj_set_y(o, 40 - v * 34 / 255);
  lv_obj_set_style_bg_opa(o, (lv_opa_t)(v < 40 ? v * 6 : 255 - v), 0);
}

static lv_obj_t *buildMask() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 5, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 24);
  mkHeader(s, SC_SERVICE, machineName);
  mkLblC(s, "Kamu member\nNirmala?", &f_fredoka_28, C_WHITE, 56);                         // 56..126
  mkLblC(s, "Member dapat poin, kupon,\ndan voucher", &f_nunito_14, C_LIGHT, 128, 280);    // 128..168

  lv_obj_t *a = mkClickBox(s, 15, 176, 290, 120, C_TEAL, 26, evtAskYes, NULL);            // 176..296
  lv_obj_set_style_bg_opa(a, LV_OPA_80, LV_STATE_PRESSED);
  for (int i = 0; i < 3; i++) {                                                           // coins rising above the card
    lv_obj_t *c = mkBox(a, 20 + i * 26, 40, 12, 12, C_ORANGE, LV_RADIUS_CIRCLE);
    lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
    animStart(c, riseCb, 0, 255, 2000, i * 650, true);
  }
  lv_obj_t *card = mkBox(a, 14, 46, 84, 58, C_WHITE, 10);
  mkBox(card, 0, 10, 84, 10, C_NAVY, 0);
  lv_obj_t *lg = mkBox(card, 10, 30, 20, 20, C_NAVY, LV_RADIUS_CIRCLE);
  (void)lg;
  mkBox(card, 38, 32, 36, 6, C_BLUE, 3);
  mkBox(card, 38, 43, 24, 6, lv_color_hex(0xCFE3E6), 3);
  lv_obj_t *nm = mkLbl(a, "Ya, saya member", &f_fredoka_20, C_NAVY);
  lv_obj_set_pos(nm, 112, 30);
  lv_obj_t *sb = mkLbl(a, "Masuk pakai nomor\nWhatsApp", &f_nunito_14, C_NAVY);
  lv_obj_set_pos(sb, 112, 62);

  lv_obj_t *b = mkClickBox(s, 15, 306, 290, 104, C_NAVY2, 26, evtAskNo, NULL);            // 306..410
  lv_obj_set_style_border_width(b, 3, 0);
  lv_obj_set_style_border_color(b, C_BLUE, 0);
  lv_obj_t *qr = mkBox(b, 14, 20, 56, 56, C_WHITE, 10);
  mkBox(qr, 8, 8, 14, 14, C_NAVY, 3); mkBox(qr, 34, 8, 14, 14, C_NAVY, 3); mkBox(qr, 8, 34, 14, 14, C_NAVY, 3);
  mkBox(qr, 34, 34, 7, 7, C_BLUE, 0); mkBox(qr, 42, 42, 6, 6, C_BLUE, 0);
  for (int i = 0; i < 3; i++) {
    lv_obj_t *ch = mkLbl(b, LV_SYMBOL_RIGHT, &lv_font_montserrat_20, C_BLUE);
    lv_obj_set_pos(ch, 78 + i * 12, 14);
    animStart(ch, textOpaCb, 40, 255, 700, i * 230, true, 700);
  }
  lv_obj_t *n2 = mkLbl(b, "Lanjut tanpa member", &f_fredoka_20, C_WHITE);
  lv_obj_set_pos(n2, 78, 42);
  lv_obj_t *s2 = mkLbl(b, "Langsung pilih & bayar", &f_nunito_14, C_LIGHT);
  lv_obj_set_pos(s2, 78, 72);

  lv_obj_t *f = mkBox(s, 20, 424, 280, 44, C_NAVY2, 22);                                  // 424..468
  mkCoin(f, 8, 6, 32);
  lv_obj_t *fl = mkLbl(f, "Tiap cuci dapat poin & voucher", &f_nunito_14, C_WHITE);
  lv_obj_set_pos(fl, 50, 12);
  return s;
}

// ---------------------------------------- Phone number
static lv_obj_t *mPhoneVal, *mPhonePH, *mPhoneBtn, *mPhoneBtnLbl, *mCaret;

static void phoneRefresh() {
  char t[24];
  fmtPhone(t, sizeof t, 0);
  bool any = mDigits[0] != 0;
  lv_label_set_text(mPhoneVal, t);
  if (any) { lv_obj_clear_flag(mPhoneVal, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(mPhonePH, LV_OBJ_FLAG_HIDDEN); }
  else     { lv_obj_add_flag(mPhoneVal, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(mPhonePH, LV_OBJ_FLAG_HIDDEN); }
  lv_obj_update_layout(mPhoneVal);
  lv_obj_set_x(mCaret, 74 + (any ? lv_obj_get_width(mPhoneVal) : 0) + 3);
  bool ready = strlen(mDigits) >= 9;
  lv_obj_set_style_bg_color(mPhoneBtn, ready ? C_TEAL : C_NAVY3, 0);
  lv_obj_set_style_text_color(mPhoneBtnLbl, ready ? C_NAVY : C_LIGHT, 0);
}
static void evtKeyPhone(lv_event_t *e) {
  int k = (int)(intptr_t)lv_event_get_user_data(e);
  size_t n = strlen(mDigits);
  if (k == 10) mDigits[0] = 0;
  else if (k == 11) { if (n) mDigits[n - 1] = 0; }
  else if (n < 11 && !(n == 0 && k == 0)) { mDigits[n] = '0' + k; mDigits[n + 1] = 0; }
  phoneRefresh();
}
static void evtPhoneGo(lv_event_t *) { if (strlen(mDigits) >= 9) showScreen(SC_CHECK); }
// mock: fill a sample number and run the member flow (check -> code -> home)
static void evtMockMember(lv_event_t *) { strlcpy(mDigits, "81234567890", sizeof mDigits); showScreen(SC_CHECK); }
static void rippleSmallCb(void *var, int32_t v) {
  lv_obj_t *o = (lv_obj_t *)var;
  int sz = 26 + v * 14 / 100;
  lv_obj_set_size(o, sz, sz);
  lv_obj_set_pos(o, 16 - sz / 2, 16 - sz / 2);
  lv_obj_set_style_border_opa(o, (lv_opa_t)(220 - v * 2), 0);
}

static lv_obj_t *buildPhone() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 4, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 22);
  mkHeader(s, memberBack, NULL);
  lv_obj_t *mock = mkPill(s, "Demo: masuk", 196, 9, 112, 32, C_NAVY, C_LIGHT, &f_nunito_14, evtMockMember, NULL);   // mock member login
  lv_obj_set_style_border_width(mock, 2, 0);
  lv_obj_set_style_border_color(mock, C_ORANGE, 0);
  lv_obj_t *t = mkLbl(s, "Masuk Member", &f_fredoka_28, C_WHITE);                         // 54..89
  lv_obj_set_pos(t, 16, 54);
  lv_obj_t *st = mkLbl(s, "Masukkan nomor WhatsApp kamu", &f_nunito_14, C_LIGHT);        // 90..110
  lv_obj_set_pos(st, 18, 90);

  lv_obj_t *fld = mkBox(s, 15, 114, 290, 60, C_NAVY2, 18);                                // 114..174
  lv_obj_set_style_border_width(fld, 3, 0);
  lv_obj_set_style_border_color(fld, C_TEAL, 0);
  lv_obj_t *cc = mkLbl(fld, "+62", &f_fredoka_28, C_LIGHT);
  lv_obj_set_pos(cc, 14, 8);
  mkBox(fld, 64, 12, 2, 30, C_NAVY3, 1);
  mPhoneVal = mkLbl(fld, "", &f_fredoka_28, C_WHITE);
  lv_obj_set_pos(mPhoneVal, 74, 8);
  mPhonePH = mkLbl(fld, "812 3456 7890", &f_fredoka_28, lv_color_hex(0x7FA3AC));
  lv_obj_set_pos(mPhonePH, 74, 8);
  mCaret = mkBox(fld, 74, 10, 3, 32, C_TEAL, 1);
  animStart(mCaret, bgOpaCb, 255, 0, 500, 0, true, 500);

  lv_obj_t *wa = mkBox(s, 15, 180, 32, 32, C_MINT, LV_RADIUS_CIRCLE);                     // 180..212
  lv_obj_t *rg = mkBox(wa, 0, 0, 26, 26, C_WHITE, LV_RADIUS_CIRCLE);
  lv_obj_set_style_bg_opa(rg, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(rg, 2, 0);
  lv_obj_set_style_border_color(rg, C_MINT, 0);
  animStart(rg, rippleSmallCb, 0, 100, 1800, 0, true);
  lv_obj_t *wi = mkLbl(wa, LV_SYMBOL_ENVELOPE, &lv_font_montserrat_16, C_NAVY);
  lv_obj_center(wi);
  lv_obj_t *wt = mkLbl(s, "Kode dikirim lewat WhatsApp", &f_nunito_14, C_LIGHT);
  lv_obj_set_pos(wt, 56, 188);

  mPhoneBtn = mkPill(s, "Cek Member", 15, 214, 290, 38, C_NAVY3, C_LIGHT, &f_fredoka_20, evtPhoneGo, NULL);   // 214..252
  mPhoneBtnLbl = lv_obj_get_child(mPhoneBtn, 0);
  mkKeypad(s, 15, 260, 90, 48, 10, evtKeyPhone);   // 4 rows of 48 + gaps: y 260..470 (gap is 10 sideways, 6 vertically below)
  phoneRefresh();
  return s;
}

// ---------------------------------------- Checking
static uint32_t chkStart = 0;
static bool chkFound = false;
static lv_obj_t *chkSk[2], *chkScan, *chkOrb, *chkName, *chkTier, *chkPh, *chkOk, *chkTitle, *chkSub, *chkBtn, *chkDot[3];

static void shimCb(void *var, int32_t x) { lv_obj_set_x((lv_obj_t *)var, x); }
static void orbCb(void *var, int32_t a) {
  lv_obj_set_pos((lv_obj_t *)var, 145 + ((lv_trigo_cos((int16_t)a) * 105) >> 15) - 14, 112 + ((lv_trigo_sin((int16_t)a) * 42) >> 15) - 14);
}
static void hopCb(void *var, int32_t v) { lv_obj_set_y((lv_obj_t *)var, 345 - v); }
static void evtSendCode(lv_event_t *) { showScreen(SC_OTP); }

static void checkFoundApply() {
  chkFound = true;
  for (int i = 0; i < 2; i++) { lv_anim_del(lv_obj_get_child(chkSk[i], 0), NULL); lv_obj_add_flag(chkSk[i], LV_OBJ_FLAG_HIDDEN); }
  lv_anim_del(chkScan, NULL); lv_obj_add_flag(chkScan, LV_OBJ_FLAG_HIDDEN);
  lv_anim_del(chkOrb, NULL);  lv_obj_add_flag(chkOrb, LV_OBJ_FLAG_HIDDEN);
  for (int i = 0; i < 3; i++) { lv_anim_del(chkDot[i], NULL); lv_obj_add_flag(chkDot[i], LV_OBJ_FLAG_HIDDEN); }
  lv_obj_clear_flag(chkName, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(chkTier, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(chkPh, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(chkOk, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(chkBtn, LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text(chkTitle, "Member ditemukan!");
  lv_obj_set_style_text_color(chkTitle, C_MINT, 0);
  lv_label_set_text(chkSub, "Halo, " MEMBER_NAME "! Kami kirim kode\nke WhatsApp kamu.");
}

static lv_obj_t *buildCheck() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 4, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 22);
  mkHeader(s, SC_PHONE, "Member");

  lv_obj_t *card = mkBox(s, 15, 60, 290, 170, C_TEAL, 24);                                 // 60..230
  lv_obj_set_style_clip_corner(card, true, 0);
  mkImg(card, &brand_mark_s, 14, 14, C_NAVY);                                              // brand on the aqua card: navy ink
  mkImg(card, &brand_word_s, 43, 20, C_NAVY);
  for (int i = 0; i < 2; i++) {                                                            // skeleton lines with shimmer
    int w = i ? 140 : 200, h = i ? 18 : 26;
    chkSk[i] = mkBox(card, 16, 62 + i * 36, w, h, lv_color_hex(0x17697A), 9);
    lv_obj_set_style_clip_corner(chkSk[i], true, 0);
    lv_obj_t *sh = mkBox(chkSk[i], -50, 0, 50, h, C_WHITE, 0);
    lv_obj_set_style_bg_opa(sh, LV_OPA_50, 0);
    animStart(sh, shimCb, -50, w, 1300, i * 200, true);
  }
  chkScan = mkBox(card, 0, 52, 290, 4, C_WHITE, 2);
  animStart(chkScan, posYCb, 52, 160, 1500, 0, true, 1500);
  chkOrb = mkBox(card, 0, 0, 28, 28, C_WHITE, LV_RADIUS_CIRCLE);                          // magnifier orbiting the card
  lv_obj_set_style_bg_opa(chkOrb, LV_OPA_20, 0);
  lv_obj_set_style_border_width(chkOrb, 3, 0);
  lv_obj_set_style_border_color(chkOrb, C_WHITE, 0);
  animStart(chkOrb, orbCb, 0, 359, 3000, 0, true);

  chkName = mkLbl(card, MEMBER_FULL, &f_fredoka_36, C_NAVY);
  lv_obj_set_pos(chkName, 16, 56);
  chkTier = mkLbl(card, MEMBER_TIER, &f_nunito_16, C_NAVY);
  lv_obj_set_pos(chkTier, 16, 108);
  char ph[40];
  fmtPhone(ph, sizeof ph, 2);
  chkPh = mkLbl(card, ph, &f_nunito_14, C_NAVY);
  lv_obj_set_pos(chkPh, 16, 134);
  chkOk = mkBox(card, 222, 12, 52, 52, C_MINT, LV_RADIUS_CIRCLE);
  lv_obj_t *ck = mkLbl(chkOk, LV_SYMBOL_OK, &lv_font_montserrat_28, C_NAVY);
  lv_obj_center(ck);
  lv_obj_add_flag(chkName, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(chkTier, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(chkPh, LV_OBJ_FLAG_HIDDEN);   lv_obj_add_flag(chkOk, LV_OBJ_FLAG_HIDDEN);

  chkTitle = mkLblC(s, "Memeriksa member", &f_fredoka_28, C_WHITE, 250);                   // 250..285
  char sub[64];
  fmtPhone(ph, sizeof ph, 1);
  snprintf(sub, sizeof sub, "Nomor %s", ph);
  chkSub = mkLblC(s, sub, &f_nunito_16, C_LIGHT, 292);                                     // 292..338
  for (int i = 0; i < 3; i++) {
    chkDot[i] = mkBox(s, 140 + i * 18, 345, 12, 12, C_TEAL, LV_RADIUS_CIRCLE);
    animStart(chkDot[i], hopCb, 345, 335, 450, i * 150, true, 450);
  }
  chkBtn = mkPill(s, "Kirim kode WhatsApp", 30, 392, 260, 56, C_MINT, C_NAVY, &f_fredoka_20, evtSendCode, NULL);
  lv_obj_add_flag(chkBtn, LV_OBJ_FLAG_HIDDEN);
  chkFound = false;
  chkStart = millis();
  return s;
}

// ---------------------------------------- Code (OTP)
static uint32_t otpStart = 0;
static int otpLast = -1;
static lv_obj_t *mBox[6], *mBoxLbl[6], *mOtpBtn, *mOtpBtnLbl, *mOtpMsg, *mOtpResend;

static void otpRefresh() {
  size_t n = strlen(mOtp);
  for (int i = 0; i < 6; i++) {
    char t[2] = { i < (int)n ? mOtp[i] : ' ', 0 };
    lv_label_set_text(mBoxLbl[i], t);
    lv_obj_center(mBoxLbl[i]);
    lv_obj_set_style_border_color(mBox[i], i == (int)n && n < 6 ? C_TEAL : (i < (int)n ? C_BLUE : C_NAVY3), 0);
  }
  bool ready = n == 6;
  lv_obj_set_style_bg_color(mOtpBtn, ready ? C_TEAL : C_NAVY3, 0);
  lv_obj_set_style_text_color(mOtpBtnLbl, ready ? C_NAVY : C_LIGHT, 0);
}
static void evtKeyOtp(lv_event_t *e) {
  int k = (int)(intptr_t)lv_event_get_user_data(e);
  size_t n = strlen(mOtp);
  lv_label_set_text(mOtpMsg, "");
  if (k == 10) mOtp[0] = 0;
  else if (k == 11) { if (n) mOtp[n - 1] = 0; }
  else if (n < 6) { mOtp[n] = '0' + k; mOtp[n + 1] = 0; }
  otpRefresh();
}
static void evtOtpGo(lv_event_t *) {
  if (strlen(mOtp) != 6) return;
  if (!strcmp(mOtp, MEMBER_DEMO_OTP)) { memberActive = true; showScreen(SC_MHOME); }
  else {
    lv_label_set_text(mOtpMsg, "Kode salah, coba lagi");
    mOtp[0] = 0;
    otpRefresh();
    ledFlash(LC_RED, 2);
  }
}
static void evtResend(lv_event_t *) {
  if (millis() - otpStart >= OTP_RESEND_SEC * 1000UL) { otpStart = millis(); otpLast = -1; lv_label_set_text(mOtpMsg, "Kode dikirim ulang"); }
}
static void otpTick(uint32_t now) {
  int left = OTP_RESEND_SEC - (int)((now - otpStart) / 1000);
  if (left < 0) left = 0;
  if (left != otpLast) {
    otpLast = left;
    char t[48];
    if (left) snprintf(t, sizeof t, "Kirim ulang kode dalam %d:%02d", left / 60, left % 60);
    else snprintf(t, sizeof t, "Tekan di sini untuk kirim ulang");
    lv_label_set_text(mOtpResend, t);
  }
}
static void dotHopCb(void *var, int32_t v) {
  lv_obj_set_style_bg_opa((lv_obj_t *)var, (lv_opa_t)(100 + v * 155 / 100), 0);
}

static lv_obj_t *buildOtp() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 3, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 22);
  mkHeader(s, SC_PHONE, "Member");
  lv_obj_t *t = mkLbl(s, "Masukkan kode", &f_fredoka_28, C_WHITE);                          // 54..89
  lv_obj_set_pos(t, 16, 54);
  char ph[40], sub[96];
  fmtPhone(ph, sizeof ph, 1);
  snprintf(sub, sizeof sub, "6 digit dikirim ke WhatsApp\n%s", ph);
  lv_obj_t *st = mkLbl(s, sub, &f_nunito_14, C_LIGHT);                                       // 90..130
  lv_obj_set_pos(st, 18, 90);
  lv_obj_t *dm = mkLbl(s, "Demo: " MEMBER_DEMO_OTP, &f_nunito_14, C_MUTED);
  lv_obj_align(dm, LV_ALIGN_TOP_RIGHT, -14, 64);

  for (int i = 0; i < 6; i++) {                                                              // y 138..190
    mBox[i] = mkBox(s, 15 + i * 49, 138, 42, 52, C_NAVY2, 12);
    lv_obj_set_style_border_width(mBox[i], 3, 0);
    lv_obj_set_style_border_color(mBox[i], C_NAVY3, 0);
    mBoxLbl[i] = mkLbl(mBox[i], " ", &f_fredoka_28, C_WHITE);
    lv_obj_center(mBoxLbl[i]);
  }
  mOtpMsg = mkLbl(s, "", &f_nunito_14, lv_color_hex(0xFF6B6B));                              // 194..214
  lv_obj_set_pos(mOtpMsg, 18, 194);
  lv_obj_t *rs = mkClickBox(s, 15, 214, 290, 30, C_NAVY, 15, evtResend, NULL);               // 214..244
  lv_obj_set_style_bg_opa(rs, LV_OPA_TRANSP, 0);
  lv_obj_t *bub = mkBox(rs, 0, 3, 46, 24, C_MINT, 12);
  for (int i = 0; i < 3; i++) {
    lv_obj_t *d = mkBox(bub, 9 + i * 11, 9, 7, 7, C_NAVY, LV_RADIUS_CIRCLE);
    animStart(d, dotHopCb, 0, 100, 450, i * 150, true, 450);
  }
  mOtpResend = mkLbl(rs, "", &f_nunito_14, C_LIGHT);
  lv_obj_set_pos(mOtpResend, 56, 5);

  mOtpBtn = mkPill(s, "Verifikasi", 15, 248, 290, 38, C_NAVY3, C_LIGHT, &f_fredoka_20, evtOtpGo, NULL);   // 250..288
  mOtpBtnLbl = lv_obj_get_child(mOtpBtn, 0);
  mkKeypad(s, 15, 294, 90, 40, 8, evtKeyOtp, 6);                                                           // 294..472
  mOtp[0] = 0;
  otpStart = millis();
  otpLast = -1;
  otpRefresh();
  otpTick(millis());
  return s;
}

// ---------------------------------------- Member home (points, coupons, vouchers)
struct MItem { const char *value, *title, *note; uint32_t col; int cost; };
static const MItem KUPON[3] = {
  { "3rb",    "Diskon Rp 3.000",   "Cuci · 30 Nov",      0x5CE0D4, 0 },
  { "Gratis", "Kering 10 menit",   "Kering · 15 Des", 0xFFC857, 0 },
  { "10%",    "Diskon 10%",        "Semua · 30 Nov",     0x5CE0D4, 0 },
};
static const MItem TUKAR[3] = {
  { "5rb",    "Voucher Rp 5.000",  "300 poin",  0x5CE0D4, 300 },
  { "Gratis", "Cuci Hemat gratis", "600 poin",  0x3BDB7F, 600 },
  { "10rb",   "Voucher Rp 10.000", "900 poin",  0xFFC857, 900 },
};
static lv_obj_t *mhPts, *mhBar, *mhGold, *mhTabK, *mhTabT, *mhTabKL, *mhTabTL;
static lv_obj_t *mhStub[3], *mhStubL[3], *mhTitle[3], *mhNote[3], *mhBtn[3], *mhBtnL[3];

static void fmtInt(char *out, size_t n, int v) {
  char tmp[16];
  snprintf(tmp, sizeof tmp, "%d", v);
  int len = strlen(tmp), j = 0;
  char g[24];
  for (int i = 0; i < len && j < 22; i++) { if (i && (len - i) % 3 == 0) g[j++] = g_lang == LANG_EN ? ',' : '.'; g[j++] = tmp[i]; }
  g[j] = 0;
  snprintf(out, n, "%s", g);
}

static void mhRefresh() {
  char t[32];
  fmtInt(t, sizeof t, mPoints);
  lv_label_set_text(mhPts, t);
  lv_bar_set_value(mhBar, mPoints * 100 / 1500 > 100 ? 100 : mPoints * 100 / 1500, LV_ANIM_OFF);
  fmtInt(t, sizeof t, mPoints >= 1500 ? 0 : 1500 - mPoints);
  char g[48];
  snprintf(g, sizeof g, "%s poin lagi ke Gold", t);
  lv_label_set_text(mhGold, g);
  bool k = mTab == 0;
  lv_obj_set_style_bg_color(mhTabK, k ? C_TEAL : C_NAVY2, 0);
  lv_obj_set_style_bg_color(mhTabT, k ? C_NAVY2 : C_TEAL, 0);
  lv_obj_set_style_text_color(mhTabKL, k ? C_NAVY : C_TXT, 0);
  lv_obj_set_style_text_color(mhTabTL, k ? C_TXT : C_NAVY, 0);
  for (int i = 0; i < 3; i++) {
    const MItem &it = k ? KUPON[i] : TUKAR[i];
    lv_obj_set_style_bg_color(mhStub[i], lv_color_hex(it.col), 0);
    lv_label_set_text(mhStubL[i], it.value);
    lv_obj_center(mhStubL[i]);
    lv_label_set_text(mhTitle[i], it.title);
    lv_label_set_text(mhNote[i], (!k && mClaimed[i]) ? "Voucher siap dipakai" : it.note);
    const char *bt; lv_color_t bg, fg = C_NAVY;
    if (k) { bool u = mUsed[i]; bt = u ? "Dipakai" : "Pakai"; bg = u ? C_MINT : C_TEAL; }
    else if (mClaimed[i]) { bt = "Diklaim"; bg = C_MINT; }
    else if (mPoints >= it.cost) { bt = "Klaim"; bg = C_ORANGE; }
    else { bt = "Kurang"; bg = C_NAVY3; fg = C_LIGHT; }
    lv_obj_set_style_bg_color(mhBtn[i], bg, 0);
    lv_label_set_text(mhBtnL[i], bt);
    lv_obj_set_style_text_color(mhBtnL[i], fg, 0);
    lv_obj_center(mhBtnL[i]);
  }
}
static void evtTab(lv_event_t *e) { mTab = (int)(intptr_t)lv_event_get_user_data(e); mhRefresh(); }
static void evtItem(lv_event_t *e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (mTab == 0) mUsed[i] = true;
  else if (!mClaimed[i] && mPoints >= TUKAR[i].cost) { mPoints -= TUKAR[i].cost; mClaimed[i] = true; }
  mhRefresh();
}
static void evtMemberExit(lv_event_t *) { showScreen(SC_IDLE); }
static void evtMemberNext(lv_event_t *) { showScreen(SC_CYCLE); }

static lv_obj_t *buildMemberHome() {
  lv_obj_t *s = mkScreen(C_NAVY);
  addBubbles(s, 3, lv_color_hex(0x5CE0D4), 5, 290, 480, 470, 6000, 10000, 10, 22);
  mkBrand(s, 16);
  mkPill(s, "Keluar", 236, 8, 72, 34, C_NAVY3, C_TXT, &f_nunito_14, evtMemberExit, NULL);

  lv_obj_t *card = mkBox(s, 15, 52, 290, 138, C_NAVY2, 24);                                   // 52..190
  mkCoin(card, 14, 14, 62);
  lv_obj_t *hi = mkLbl(card, "Halo, " MEMBER_NAME "!", &f_nunito_14, C_LIGHT);
  lv_obj_set_pos(hi, 88, 8);
  mhPts = mkLbl(card, "", &f_fredoka_36, C_WHITE);
  lv_obj_set_pos(mhPts, 88, 24);
  lv_obj_t *chip = mkBox(card, 88, 74, 118, 24, lv_color_hex(0xCFE3E6), 12);
  lv_obj_t *cl = mkLbl(chip, MEMBER_TIER, &f_nunito_14, C_NAVY);
  lv_obj_center(cl);
  mhBar = lv_bar_create(card);
  lv_obj_set_size(mhBar, 262, 10);
  lv_obj_set_pos(mhBar, 14, 108);
  lv_bar_set_range(mhBar, 0, 100);
  lv_obj_set_style_bg_color(mhBar, C_NAVY3, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(mhBar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(mhBar, C_BLUE, LV_PART_INDICATOR);
  lv_obj_set_style_radius(mhBar, 5, LV_PART_MAIN);
  lv_obj_set_style_radius(mhBar, 5, LV_PART_INDICATOR);
  lv_obj_t *sh = mkBox(card, 14, 108, 30, 10, C_WHITE, 5);                                    // shimmer over the bar
  lv_obj_set_style_bg_opa(sh, LV_OPA_30, 0);
  animStart(sh, shimCb, 14, 246, 1800, 0, true);
  mhGold = mkLbl(card, "", &f_nunito_14, C_LIGHT);
  lv_obj_set_pos(mhGold, 14, 118);

  mhTabK = mkClickBox(s, 15, 198, 142, 38, C_TEAL, 19, evtTab, (void *)(intptr_t)0);          // 198..236
  mhTabKL = mkLbl(mhTabK, "Kupon saya", &f_nunito_16, C_NAVY); lv_obj_center(mhTabKL);
  mhTabT = mkClickBox(s, 163, 198, 142, 38, C_NAVY2, 19, evtTab, (void *)(intptr_t)1);
  mhTabTL = mkLbl(mhTabT, "Tukar poin", &f_nunito_16, C_WHITE); lv_obj_center(mhTabTL);

  for (int i = 0; i < 3; i++) {                                                               // rows 244..434
    lv_obj_t *row = mkBox(s, 15, 244 + i * 66, 290, 58, C_NAVY2, 16);
    lv_obj_set_style_clip_corner(row, true, 0);
    mhStub[i] = mkBox(row, 0, 0, 68, 58, C_BLUE, 0);
    mhStubL[i] = mkLbl(mhStub[i], "", &f_fredoka_20, C_NAVY);
    mkBox(row, 68, 0, 3, 58, C_NAVY, 0);
    mhTitle[i] = mkLbl(row, "", &f_nunito_14, C_WHITE);
    lv_label_set_long_mode(mhTitle[i], LV_LABEL_LONG_DOT);
    lv_obj_set_size(mhTitle[i], 128, 20);
    lv_obj_set_pos(mhTitle[i], 80, 8);
    mhNote[i] = mkLbl(row, "", &f_nunito_14, C_MUTED);
    lv_label_set_long_mode(mhNote[i], LV_LABEL_LONG_DOT);
    lv_obj_set_size(mhNote[i], 128, 20);
    lv_obj_set_pos(mhNote[i], 80, 30);
    mhBtn[i] = mkClickBox(row, 212, 11, 70, 36, C_TEAL, 18, evtItem, (void *)(intptr_t)i);
    mhBtnL[i] = mkLbl(mhBtn[i], "", &f_nunito_14, C_NAVY);
  }
  mkPill(s, "Lanjut pilih program", 15, 440, 290, 36, C_TEAL, C_NAVY, &f_fredoka_20, evtMemberNext, NULL);   // 440..476
  mhRefresh();
  return s;
}
