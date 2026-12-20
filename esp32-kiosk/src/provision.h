#pragma once
/*
 * Settings sent by the web flasher over the USB serial port (ota-dashboard/public/flasher/provision.js), so a freshly flashed kiosk needs no typing.
 * Same framing as the relay protocol ({json}*CRC on UART0):
 *   computer -> kiosk   {"v":1,"t":"cfg","id":7,"op":"set","k":"ssid","x":"5761..."}*CRC     x = hex of the value's UTF-8 bytes
 *   kiosk -> computer   {"v":1,"t":"cfgr","id":7,"op":"set","ok":1}*CRC
 *   ops: hello (firmware, is a PIN needed, Wi-Fi state), begin (with the current PIN), set (one setting), commit (apply them all).
 * Nothing changes before commit. Once the kiosk has its own admin PIN, begin must carry it; 5 wrong PINs lock this for a minute.
 * Plain C++ without Arduino, so web-flasher/test/provision.test.mjs runs this very code on the computer.
 */
#include "relay_proto.h"

namespace prov {

// longest value of each setting (main.cpp checks these against the sizes of its Cfg fields)
enum : uint16_t { MAX_NAME = 31, MAX_MID = 7, MAX_SSID = 32, MAX_PASS = 64, MAX_APIURL = 95, MAX_APIKEY = 63, PIN_DIGITS = 6, MAX_OTAURL = 159 };
constexpr size_t LINE_BYTES = 420;            // the serial line buffer must hold the longest frame: MAX_OTAURL characters as hex
constexpr const char *DEFAULT_PIN = "123456";

enum Kind : uint8_t { TEXT, REQUIRED, HTTP_URL, HTTPS_URL, PIN, NUMBER };
struct Rule { const char *key; uint16_t max; Kind kind; uint8_t lo, hi; };     // the keys are the ones the kiosk stores them under
static const Rule RULES[] = {
  { "ssid",    MAX_SSID,   TEXT,      0, 0 },
  { "pass",    MAX_PASS,   TEXT,      0, 0 },
  { "mid",     MAX_MID,    REQUIRED,  0, 0 },
  { "owner",   MAX_NAME,   TEXT,      0, 0 },
  { "ownerid", MAX_NAME,   TEXT,      0, 0 },
  { "apiurl",  MAX_APIURL, HTTP_URL,  0, 0 },
  { "apikey",  MAX_APIKEY, TEXT,      0, 0 },
  { "otaurl",  MAX_OTAURL, HTTPS_URL, 0, 0 },
  { "pin",     PIN_DIGITS, PIN,       0, 0 },
  { "lang",    1,          NUMBER,    0, 1 },
  { "theme",   1,          NUMBER,    0, 1 },
  { "bright",  3,          NUMBER,   20, 100 },
  { "demo",    1,          NUMBER,    0, 1 },
};
constexpr int RULE_COUNT = 13;
static_assert(sizeof RULES / sizeof *RULES == RULE_COUNT, "RULE_COUNT");

enum Action : uint8_t { NONE, REPLY, APPLY };
struct Info { const char *fw; const char *wifi; };      // wifi: "ok" connected, "wait" trying, "off" no network set

class Session {
 public:
  // body: the JSON of a "cfg" frame (already CRC checked). REPLY: send `out`.
  // APPLY: save the values (forEach), then call done() and send what it writes.
  Action handle(const char *body, uint32_t now, const char *pin, const Info &info, char *out, size_t cap) {
    long id = 0;
    char op[8] = "";
    if (!rp::num(body, "id", &id) || !rp::str(body, "op", op, sizeof op)) return NONE;
    id_ = id;
    if (!strcmp(op, "hello")) {
      snprintf(out, cap, "{\"v\":1,\"t\":\"cfgr\",\"id\":%ld,\"op\":\"hello\",\"fw\":\"%s\",\"pin\":%d,\"wifi\":\"%s\"}", id, info.fw, needsPin(pin) ? 1 : 0, info.wifi);
      return REPLY;
    }
    if (!strcmp(op, "begin")) return reply(out, cap, op, begin(body, now, pin));
    if (!strcmp(op, "set")) return reply(out, cap, op, set(body, now));
    if (!strcmp(op, "commit")) {
      if (id == doneId_) return committed(out, cap);                  // the answer got lost: repeat it, apply nothing twice
      long n = -1;
      if (!isOpen(now)) return reply(out, cap, op, "closed");
      rp::num(body, "n", &n);
      if (n != count()) return reply(out, cap, op, "count");
      return APPLY;
    }
    return NONE;
  }

  template <class F> void forEach(F apply) const {
    for (int i = 0; i < RULE_COUNT; i++)
      if (has_[i]) apply(RULES[i].key, val_[i]);
  }

  void done(bool saved, char *out, size_t cap) {
    doneId_ = id_;
    doneOk_ = saved;
    doneN_ = count();
    open_ = false;
    committed(out, cap);
  }

 private:
  static constexpr uint32_t IDLE_MS = 15000, LOCK_MS = 60000;
  bool open_ = false, doneOk_ = false, has_[RULE_COUNT] = {};
  uint8_t fails_ = 0;
  uint32_t seen_ = 0, lockedAt_ = 0;
  bool locked_ = false;
  long id_ = 0, doneId_ = -1;
  int doneN_ = 0;
  char val_[RULE_COUNT][MAX_OTAURL + 1] = {};

  static bool needsPin(const char *pin) { return strcmp(pin, DEFAULT_PIN) != 0; }
  bool isOpen(uint32_t now) const { return open_ && now - seen_ < IDLE_MS; }
  int count() const {
    int n = 0;
    for (int i = 0; i < RULE_COUNT; i++) n += has_[i];
    return n;
  }

  Action reply(char *out, size_t cap, const char *op, const char *err) {       // err == nullptr: ok
    if (err) snprintf(out, cap, "{\"v\":1,\"t\":\"cfgr\",\"id\":%ld,\"op\":\"%s\",\"ok\":0,\"err\":\"%s\"}", id_, op, err);
    else snprintf(out, cap, "{\"v\":1,\"t\":\"cfgr\",\"id\":%ld,\"op\":\"%s\",\"ok\":1}", id_, op);
    return REPLY;
  }
  Action committed(char *out, size_t cap) {
    if (!doneOk_) return reply(out, cap, "commit", "save");
    snprintf(out, cap, "{\"v\":1,\"t\":\"cfgr\",\"id\":%ld,\"op\":\"commit\",\"ok\":1,\"n\":%d}", id_, doneN_);
    return REPLY;
  }

  const char *begin(const char *body, uint32_t now, const char *pin) {
    if (locked_ && now - lockedAt_ < LOCK_MS) return "locked";
    locked_ = false;
    open_ = false;
    if (needsPin(pin)) {
      char got[12] = "";
      rp::str(body, "pin", got, sizeof got);
      if (strcmp(got, pin)) {
        if (got[0] && ++fails_ >= 5) { fails_ = 0; locked_ = true; lockedAt_ = now; }
        return "pin";
      }
    }
    fails_ = 0;
    open_ = true;
    seen_ = now;
    doneId_ = -1;
    memset(has_, 0, sizeof has_);
    return nullptr;
  }

  static int nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  }

  const char *set(const char *body, uint32_t now) {
    if (!isOpen(now)) return "closed";
    char key[8] = "";
    rp::str(body, "k", key, sizeof key);
    int i = 0;
    while (i < RULE_COUNT && strcmp(key, RULES[i].key)) i++;
    if (i == RULE_COUNT) return "key";
    const Rule &r = RULES[i];

    char hex[2 * MAX_OTAURL + 2];
    if (!rp::str(body, "x", hex, sizeof hex)) return "long";
    size_t n = strlen(hex);
    if (n % 2) return "value";
    if (n / 2 > r.max) return "long";
    char v[MAX_OTAURL + 1];
    for (size_t k = 0; k < n / 2; k++) {
      int hi = nibble(hex[2 * k]), lo = nibble(hex[2 * k + 1]);
      if (hi < 0 || lo < 0) return "value";
      uint8_t c = (uint8_t)(hi << 4 | lo);
      if (c < 0x20 || c == 0x7f) return "value";                 // no line breaks: the flash backup stores one setting per line
      v[k] = (char)c;
    }
    v[n / 2] = 0;
    if (!valid(r, v)) return "value";
    memcpy(val_[i], v, n / 2 + 1);
    has_[i] = true;
    seen_ = now;
    return nullptr;
  }

  static bool valid(const Rule &r, const char *v) {
    switch (r.kind) {
      case REQUIRED:  return v[0] != 0;
      case HTTP_URL:  return !v[0] || !strncmp(v, "http://", 7) || !strncmp(v, "https://", 8);
      case HTTPS_URL: return !v[0] || !strncmp(v, "https://", 8);
      case PIN:
      case NUMBER: {
        if (!v[0]) return false;
        for (const char *c = v; *c; c++) if (*c < '0' || *c > '9') return false;
        if (r.kind == PIN) return strlen(v) == PIN_DIGITS;
        long x = strtol(v, nullptr, 10);
        return x >= r.lo && x <= r.hi;
      }
      default: return true;
    }
  }
};

}  // namespace prov
