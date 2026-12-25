// Client of the Nirmala Machine API: see machine_api.h. Platform-independent: everything that touches the machine it runs on
// (Wi-Fi, TLS, clock, memory, storage, tasks) comes from mapi_platform.h, so the host tests drive this same code with a fake server.
#include "variant.h"
#if !KIOSK_DEMO
#include "machine_api.h"
#include "mapi_platform.h"
#include "mapi_json.h"
#include "mapi_sign.h"
#include "mapi_policy.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MAPI_ALLOW_HTTP
#define MAPI_ALLOW_HTTP 0               // 1 only for bench tests against a laptop: plain HTTP carries the payment data in the clear
#endif
#define MAPI_DEFAULT_URL    "https://backend-nirmalah.web.id"
#define MAPI_PREFIX         "/machine/v1"
#define MAPI_ONLINE_MS      70000UL     // "online" = a signed request was answered within this time
#define MAPI_CMD_Q          4
#define MAPI_ACK_Q          8
#define MAPI_EV_Q           12
#define MAPI_RX_MAX         6144        // the longest reply we keep (a config with 5 programs is about 1.2 KB)
#define MAPI_TOKENS         220
#define MAPI_PAY_POLL_MS    2000UL

namespace {

struct Lock { Lock() { mp::lock(); } ~Lock() { mp::unlock(); } };

struct Ack { char id[40]; uint8_t role; char status[10]; char reason[24]; char at[24]; uint8_t tries; uint32_t due; };
struct Ev { char id[37]; uint32_t seq; char type[20]; char cmd[40]; char data[112]; char at[24]; uint8_t role; };

// ---- state shared with the screens (guarded by Lock)
struct Shared {
  bool configured, suspend, suspended, reset;
  char host[64]; uint16_t port; bool tls;
  char outlet[40], setCode[20], fw[16];
  char secret[MAPI_ROLES][68];
  uint32_t okAt[MAPI_ROLES]; bool okEver; bool authBad; char err[40];
  MapiProgram prog[MAPI_ROLES][MAPI_MAX_PROGRAMS]; uint8_t nprog[MAPI_ROLES]; bool progNew[MAPI_ROLES], loaded[MAPI_ROLES];
  char cfgVer[MAPI_ROLES][24];
  char outletName[40];
  char kioskLabel[24];
  uint16_t payTimeoutS;
  char state[MAPI_ROLES][20];
  char runCmd[MAPI_ROLES][40];   // id of the START command of the running cycle ("" = none / unknown): goes into the heartbeat while running
  MapiPay pay; char payRef[40], payProg[40], payId[40]; bool payCreate, payCancel; uint32_t payPollAt, payGiveUp;
  MapiCmd cmd[MAPI_CMD_Q]; uint8_t ncmd;
  Ack ack[MAPI_ACK_Q]; uint8_t nack;
  Ev ev[MAPI_EV_Q]; uint8_t nev; uint32_t evDue;
  uint32_t evSeq[MAPI_ROLES];
  struct Link { uint32_t okAt, okCount; uint16_t hb, cfg, cmd, streak; bool tried, okSeen; } link[MAPI_ROLES];   // heartbeat health, for mapiLinkInfo
};
Shared g;

// ---- state of the worker alone (no lock needed)
struct RoleW {
  uint32_t hbAt, pollAt, cfgAt, hbEvery, pollEvery, fastUntil;
  char cursor[24];
  bool cfgWanted, bootSent;
};
RoleW R[MAPI_ROLES];
char rx[MAPI_RX_MAX];
mj::Tok tk[MAPI_TOKENS];
mj::Doc doc;
bool docOk;
uint32_t backoffMs, nextTryMs;
int32_t clockAdj;
uint8_t rr;
uint32_t goodCount;                                  // requests the server answered (for the restart escalation in mapi_esp32.cpp)
char staleRef[48];                                   // "<role>:<payment id>" of a payment left behind by a restart (loaded at start); "" = none
char savedRef[48];                                   // what is in NVS now
bool staleLoaded;

const char *ROLE_NAME[MAPI_ROLES] = { "washer", "dryer" };

bool due(uint32_t now, uint32_t at) { return (int32_t)(now - at) >= 0; }
uint32_t clampU(long v, uint32_t lo, uint32_t hi) { return v < (long)lo ? lo : (v > (long)hi ? hi : (uint32_t)v); }
void copy(char *d, size_t n, const char *s) { if (!n) return; size_t l = strlen(s); if (l >= n) l = n - 1; memcpy(d, s, l); d[l] = 0; }

uint32_t nowEpoch() { uint32_t e = mp::epoch(); return e < 1700000000UL ? 0 : (uint32_t)((int32_t)e + clockAdj); }

void uuid4(char out[37]) {
  uint32_t w[4];
  for (int i = 0; i < 4; i++) w[i] = mp::random32();
  w[1] = (w[1] & 0xFFFF0FFFu) | 0x00004000u;                       // version 4
  w[2] = (w[2] & 0x3FFFFFFFu) | 0x80000000u;                       // variant 10
  snprintf(out, 37, "%08x-%04x-%04x-%04x-%04x%08x", (unsigned)w[0], (unsigned)(w[1] >> 16), (unsigned)(w[1] & 0xFFFF), (unsigned)(w[2] >> 16),
           (unsigned)(w[2] & 0xFFFF), (unsigned)w[3]);
}

void setErr(const char *m) { Lock l; copy(g.err, sizeof g.err, m); }

// ---- days since 1970-01-01 of a civil date (Howard Hinnant's algorithm), so no time zone or libc state is involved
int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

}  // namespace

// ======================================================================= helpers shared with the screens
uint32_t mapiParseIso(const char *s) {
  int y, mo, d, h, mi, se;
  if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &se) != 6) return 0;
  if (y < 2020 || y > 2100 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59 || se < 0 || se > 60) return 0;
  const char *p = strchr(s, 'T');
  p = p ? p + 9 : s;                                                  // after hh:mm:ss
  if (*p == '.') { p++; while (*p >= '0' && *p <= '9') p++; }
  long off = 0;
  if (*p == '+' || *p == '-') {
    int oh = 0, om = 0;
    char d4[5] = "";
    if (sscanf(p + 1, "%2d:%2d", &oh, &om) < 1) return 0;
    if (strchr(p, ':') == NULL && sscanf(p + 1, "%4[0-9]", d4) == 1 && strlen(d4) == 4) { oh = (d4[0] - '0') * 10 + (d4[1] - '0'); om = (d4[2] - '0') * 10 + (d4[3] - '0'); }
    if (oh > 14 || om > 59) return 0;
    off = (long)(oh * 3600 + om * 60) * (*p == '-' ? -1 : 1);
  } else if (*p && *p != 'Z' && *p != 'z') return 0;
  int64_t t = daysFromCivil(y, (unsigned)mo, (unsigned)d) * 86400 + h * 3600 + mi * 60 + se - off;
  return t > 0 && t < 4102444800LL ? (uint32_t)t : 0;
}

void mapiIsoNow(char out[24]) {
  uint32_t e = nowEpoch();
  if (!e) { out[0] = 0; return; }
  uint32_t secs = e % 86400, days = e / 86400;
  // civil date from days since 1970 (inverse of daysFromCivil)
  int64_t z = (int64_t)days + 719468;
  int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  unsigned doe = (unsigned)(z - era * 146097);
  unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t y = (int64_t)yoe + era * 400;
  unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  unsigned mp_ = (5 * doy + 2) / 153;
  unsigned d = doy - (153 * mp_ + 2) / 5 + 1;
  unsigned m = mp_ < 10 ? mp_ + 3 : mp_ - 9;
  y += m <= 2;
  char tmp[48];                                                        // (bounded values, but the compiler cannot see it)
  snprintf(tmp, sizeof tmp, "%04d-%02u-%02uT%02u:%02u:%02uZ", (int)(y % 10000), m % 100, d % 100, (secs / 3600) % 100, (secs % 3600 / 60) % 100, (secs % 60) % 100);
  copy(out, 24, tmp);
}

void mapiCleanName(const char *in, char *out, size_t cap) {
  size_t o = 0;
  for (const unsigned char *p = (const unsigned char *)in; *p && o + 1 < cap;) {
    if (*p < 0x80) { out[o++] = (*p < 0x20) ? ' ' : (char)*p; p++; continue; }
    // multi-byte character: dashes and quotes have an ASCII twin, everything else becomes "?"
    int len = (*p >= 0xF0) ? 4 : (*p >= 0xE0) ? 3 : (*p >= 0xC0) ? 2 : 1;
    uint32_t cp = len == 4 ? (*p & 7u) : len == 3 ? (*p & 15u) : len == 2 ? (*p & 31u) : 0xFFFD;
    int k = 1;
    for (; k < len && (p[k] & 0xC0) == 0x80; k++) cp = (cp << 6) | (p[k] & 0x3Fu);
    if (k < len) len = k;                                              // cut short or malformed
    char c = '?';
    if (cp == 0xA0 || cp == 0x2009 || cp == 0x200A) c = ' ';
    else if (cp >= 0x2010 && cp <= 0x2015) c = '-';
    else if (cp == 0x2018 || cp == 0x2019 || cp == 0x2032) c = '\'';
    else if (cp == 0x201C || cp == 0x201D) c = '"';
    else if (cp == 0x2026) c = '.';
    out[o++] = c;
    p += len;
  }
  while (o > 0 && out[o - 1] == ' ') o--;                              // no trailing blank
  out[o] = 0;
}

// ======================================================================= settings
namespace {
bool parseBase(const char *url, char *host, size_t hn, uint16_t *port, bool *tls) {
  if (!url || !*url) url = MAPI_DEFAULT_URL;
  const char *p;
  if (!strncmp(url, "https://", 8)) { *tls = true; p = url + 8; *port = 443; }
  else if (MAPI_ALLOW_HTTP && !strncmp(url, "http://", 7)) { *tls = false; p = url + 7; *port = 80; }
  else return false;
  size_t n = strcspn(p, ":/");
  if (n == 0 || n >= hn) return false;
  memcpy(host, p, n);
  host[n] = 0;
  if (p[n] == ':') { long v = atol(p + n + 1); if (v < 1 || v > 65535) return false; *port = (uint16_t)v; }
  return true;
}
void resetWorker(uint32_t now) {
  for (int r = 0; r < MAPI_ROLES; r++) {
    R[r].hbAt = now + 200 * (uint32_t)r;
    R[r].pollAt = now + 1000 + 200 * (uint32_t)r;
    R[r].cfgAt = now + 100 * (uint32_t)r;
    R[r].hbEvery = 20000; R[r].pollEvery = 3000; R[r].fastUntil = 0;
    R[r].cursor[0] = 0;
    R[r].cfgWanted = true;
    R[r].bootSent = false;
  }
  backoffMs = 0; nextTryMs = 0; clockAdj = 0;
}
}  // namespace

void mapiConfigure(const MapiSettings &s) {
  Lock l;
  char host[64]; uint16_t port; bool tls;
  bool urlOk = parseBase(s.baseUrl, host, sizeof host, &port, &tls);
  g.configured = urlOk && s.outletId && *s.outletId && s.setCode && *s.setCode &&
                 ((s.secretWasher && strlen(s.secretWasher) == 64) || (s.secretDryer && strlen(s.secretDryer) == 64));
  if (urlOk) { copy(g.host, sizeof g.host, host); g.port = port; g.tls = tls; }
  copy(g.outlet, sizeof g.outlet, s.outletId ? s.outletId : "");
  copy(g.setCode, sizeof g.setCode, s.setCode ? s.setCode : "");
  copy(g.fw, sizeof g.fw, s.fwVersion ? s.fwVersion : "");
  copy(g.secret[0], sizeof g.secret[0], s.secretWasher && strlen(s.secretWasher) == 64 ? s.secretWasher : "");
  copy(g.secret[1], sizeof g.secret[1], s.secretDryer && strlen(s.secretDryer) == 64 ? s.secretDryer : "");
  g.authBad = false; g.err[0] = 0;
  memset(g.link, 0, sizeof g.link);
  g.reset = true;                                                      // the worker starts over with the new credentials
}

bool mapiConfigured() { Lock l; return g.configured; }
bool mapiAuthFailed() { Lock l; return g.authBad; }
bool mapiOnline() {
  Lock l;
  uint32_t now = mp::millis();
  for (int r = 0; r < MAPI_ROLES; r++) if (g.okAt[r] && now - g.okAt[r] < MAPI_ONLINE_MS) return true;
  return false;
}
bool mapiRoleReady(int role) {
  if (role < 0 || role >= MAPI_ROLES) return false;
  Lock l;
  return g.configured && g.loaded[role] && g.nprog[role] > 0 && g.okAt[role] && mp::millis() - g.okAt[role] < MAPI_ONLINE_MS;
}
void mapiStatusText(char *out, size_t n) {
  Lock l;
  if (!g.configured) { copy(out, n, "not set up"); return; }
  if (g.authBad) { copy(out, n, "credentials refused"); return; }
  bool on = false;
  uint32_t now = mp::millis();
  for (int r = 0; r < MAPI_ROLES; r++) if (g.okAt[r] && now - g.okAt[r] < MAPI_ONLINE_MS) on = true;
  if (!on) { snprintf(out, n, "offline%s%s", g.err[0] ? ": " : "", g.err); return; }
  snprintf(out, n, "online, %u+%u programs", (unsigned)g.nprog[0], (unsigned)g.nprog[1]);
}
MapiLinkInfo mapiLinkInfo(int role) {
  MapiLinkInfo o;
  memset(&o, 0, sizeof o);
  o.okAgoS = 0xFFFFFFFFu;
  if (role < 0 || role >= MAPI_ROLES) return o;
  Lock l;
  const Shared::Link &k = g.link[role];
  o.ready = g.configured && g.secret[role][0];
  o.tried = k.tried;
  if (k.okSeen) o.okAgoS = (mp::millis() - k.okAt) / 1000UL;
  o.hbStatus = k.hb; o.cfgStatus = k.cfg; o.cmdStatus = k.cmd; o.failStreak = k.streak; o.okCount = k.okCount;
  return o;
}
void mapiLinkTarget(char *host, size_t hn, char *setCode, size_t sn) {
  Lock l;
  if (host && hn) copy(host, hn, g.host);
  if (setCode && sn) copy(setCode, sn, g.setCode);
}
MapiStatus mapiStatus() {
  Lock l;
  if (!g.configured) return MS_NOT_SET;
  if (g.authBad) return MS_AUTH;
  uint32_t now = mp::millis();
  for (int r = 0; r < MAPI_ROLES; r++) if (g.okAt[r] && now - g.okAt[r] < MAPI_ONLINE_MS) return MS_ONLINE;
  return MS_OFFLINE;
}
unsigned mapiProgramCount(int role) {
  if (role < 0 || role >= MAPI_ROLES) return 0;
  Lock l;
  return g.nprog[role];
}
uint32_t mapiGoodCount() { Lock l; return goodCount; }
bool mapiPayOpen() { Lock l; return g.pay.state == MPAY_CREATING || g.pay.state == MPAY_PENDING; }
// The network task was replaced because one call hung: whatever it was doing is gone. A payment that was being created is reported as failed
// (the screen offers "try again"); a waiting one is polled again by the new task.
void mapiWorkerRestarted() {
  Lock l;
  docOk = false;
  if (g.pay.state == MPAY_CREATING) { g.pay.state = MPAY_FAILED; g.pay.err = ME_OFFLINE; g.pay.rev++; }
  g.payCreate = false;
  g.suspended = false;
}
uint32_t mapiEpoch() { Lock l; return nowEpoch(); }
bool mapiTakePrograms(int role, MapiProgram *out, int *n) {
  if (role < 0 || role >= MAPI_ROLES) return false;
  Lock l;
  if (!g.progNew[role]) return false;
  g.progNew[role] = false;
  *n = g.nprog[role];
  for (int i = 0; i < g.nprog[role]; i++) out[i] = g.prog[role][i];
  return true;
}
uint32_t mapiPayTimeoutS() { Lock l; return g.payTimeoutS ? g.payTimeoutS : 300; }
void mapiOutletName(char *out, size_t n) { Lock l; copy(out, n, g.outletName); }
void mapiKioskLabel(char *out, size_t n) { Lock l; copy(out, n, g.kioskLabel); }
void mapiSetState(int role, const char *state) {
  if (role < 0 || role >= MAPI_ROLES) return;
  Lock l;
  if (strcmp(g.state[role], state)) copy(g.state[role], sizeof g.state[role], state);
}
void mapiSetRunCmd(int role, const char *id) {
  if (role < 0 || role >= MAPI_ROLES) return;
  Lock l;
  if (!id) id = "";
  if (strcmp(g.runCmd[role], id)) copy(g.runCmd[role], sizeof g.runCmd[role], id);
}
void mapiSuspend(bool on) { Lock l; g.suspend = on; if (!on) g.suspended = false; }
bool mapiSuspended() { Lock l; return g.suspended; }

// ======================================================================= payments (screen side)
bool mapiPayStart(int role, int progIndex, const char *programId, uint32_t amount) {
  if (role < 0 || role >= MAPI_ROLES || !programId || !*programId) return false;
  Lock l;
  if (!g.configured || g.pay.state == MPAY_CREATING || g.pay.state == MPAY_PENDING) return false;
  uint32_t rev = g.pay.rev + 1;
  memset(&g.pay, 0, sizeof g.pay);
  g.pay.rev = rev;
  g.pay.state = MPAY_CREATING;
  g.pay.role = (uint8_t)role;
  g.pay.prog = (uint8_t)progIndex;
  g.pay.amount = amount;
  copy(g.payProg, sizeof g.payProg, programId);
  g.payId[0] = 0;
  uuid4(g.payRef);
  g.payCreate = true;
  g.payCancel = false;
  return true;
}
void mapiPayGet(MapiPay *out) { Lock l; *out = g.pay; }
void mapiPayCancel() {
  Lock l;
  if (g.pay.state == MPAY_CREATING || g.pay.state == MPAY_PENDING) { g.payCancel = true; return; }
  if (g.pay.state != MPAY_NONE) { g.pay.state = MPAY_NONE; g.pay.rev++; }
}
void mapiPayForget() {
  Lock l;
  if (g.pay.state == MPAY_PAID || g.pay.state == MPAY_FAILED) { g.pay.state = MPAY_NONE; g.pay.rev++; }
}

// ======================================================================= commands, acknowledgements, events (screen side)
bool mapiNextCommand(MapiCmd *out) {
  Lock l;
  if (!g.ncmd) return false;
  *out = g.cmd[0];
  return true;
}
void mapiCommandDone(const char *id) {
  Lock l;
  for (int i = 0; i < g.ncmd; i++)
    if (!strcmp(g.cmd[i].id, id)) {
      for (int k = i; k + 1 < g.ncmd; k++) g.cmd[k] = g.cmd[k + 1];
      g.ncmd--;
      return;
    }
}
void mapiAck(int role, const char *cmdId, const char *status, const char *reason) {
  if (role < 0 || role >= MAPI_ROLES || !cmdId || !*cmdId) return;
  Lock l;
  for (int i = 0; i < g.nack; i++)                                      // the same answer twice is one answer
    if (!strcmp(g.ack[i].id, cmdId) && !strcmp(g.ack[i].status, status)) return;
  if (g.nack >= MAPI_ACK_Q) { for (int k = 0; k + 1 < g.nack; k++) g.ack[k] = g.ack[k + 1]; g.nack--; }   // never happens in practice: drop the oldest
  Ack &a = g.ack[g.nack++];
  memset(&a, 0, sizeof a);
  copy(a.id, sizeof a.id, cmdId);
  a.role = (uint8_t)role;
  copy(a.status, sizeof a.status, status);
  copy(a.reason, sizeof a.reason, reason ? reason : "");
  mapiIsoNow(a.at);
  a.due = mp::millis();
}
static void pushEvent(int role, const char *type, const char *cmdId, const char *dataJson) {   // caller holds the lock
  if (g.nev >= MAPI_EV_Q) { for (int k = 0; k + 1 < g.nev; k++) g.ev[k] = g.ev[k + 1]; g.nev--; }
  Ev &e = g.ev[g.nev++];
  memset(&e, 0, sizeof e);
  uuid4(e.id);
  if (!g.evSeq[role]) g.evSeq[role] = mp::load(role ? "seq1" : "seq0", 0);
  e.seq = ++g.evSeq[role];
  mp::save(role ? "seq1" : "seq0", e.seq);
  copy(e.type, sizeof e.type, type);
  copy(e.cmd, sizeof e.cmd, cmdId ? cmdId : "");
  if (dataJson && strlen(dataJson) < sizeof e.data) copy(e.data, sizeof e.data, dataJson);
  mapiIsoNow(e.at);
  e.role = (uint8_t)role;
  if (!g.evDue) g.evDue = mp::millis() + 800;
}
void mapiEvent(int role, const char *type, const char *cmdId, const char *dataJson) {
  if (role < 0 || role >= MAPI_ROLES) return;
  Lock l;
  if (!g.configured) return;
  pushEvent(role, type, cmdId, dataJson);
}

// ======================================================================= the worker
namespace {

// One signed request and its whole reply (in rx / doc). Returns the HTTP status; 0 = no usable reply.
int call(int role, const char *method, const char *path, const char *body, const char *ifNoneMatch, mh::Reply *outReply = NULL) {
  mh::Transport &t = mp::transport();
  char host[64], outlet[40], setCode[20], fw[16], secret[68];
  uint16_t port; bool tls;
  {
    Lock l;
    copy(host, sizeof host, g.host); port = g.port; tls = g.tls;
    copy(outlet, sizeof outlet, g.outlet); copy(setCode, sizeof setCode, g.setCode); copy(fw, sizeof fw, g.fw);
    copy(secret, sizeof secret, g.secret[role]);
  }
  docOk = false;
  if (!nowEpoch()) { setErr("clock not set"); ms::wipe(secret, sizeof secret); return 0; }      // before a TLS session: the certificate's dates cannot be checked against 1970
  docOk = false;
  size_t bodyLen = body ? strlen(body) : 0;
  int status = 0;
  bool skewTried = false, freshTried = false;
  const bool trace = strstr(path, "/payments") != NULL;                // the payment steps are logged with their duration and the heap
  const uint32_t tCall = mp::millis();
  for (int attempt = 0; attempt < 3; attempt++) {
    const bool reused = t.isOpen();
    if (!reused) {
      uint32_t hf, hb;
      mp::heap(&hf, &hb);
      if (!mp::memoryOk()) {
        setErr("low memory");
        mp::log("API: not opening TLS: low memory (free %lu, largest block %lu)", (unsigned long)hf, (unsigned long)hb);
        ms::wipe(secret, sizeof secret);
        return 0;
      }
      uint32_t t0 = mp::millis();
      if (!t.open(host, port, tls, MAPI_CONNECT_MS)) { setErr("cannot connect"); ms::wipe(secret, sizeof secret); return 0; }
      mp::heap(&hf, &hb);
      mp::log("API: connected to %s in %lu ms (heap free %lu, blk %lu)", host, (unsigned long)(mp::millis() - t0), (unsigned long)hf, (unsigned long)hb);
    }
    uint32_t e = nowEpoch();
    if (!e) { setErr("clock not set"); t.close(); ms::wipe(secret, sizeof secret); return 0; }
    char ts[16], nonce[20], sig[65];
    snprintf(ts, sizeof ts, "%lu", (unsigned long)e);
    snprintf(nonce, sizeof nonce, "%08x%08x", (unsigned)mp::random32(), (unsigned)mp::random32());      // new for every request, retries included
    if (!ms::signature(secret, method, path, ts, nonce, (const uint8_t *)body, bodyLen, sig)) { setErr("bad secret"); ms::wipe(secret, sizeof secret); return 0; }
    char hdr[520];
    int hl = snprintf(hdr, sizeof hdr, "X-Outlet-Id: %s\r\nX-Set-Code: %s\r\nX-Role: %s\r\nX-Timestamp: %s\r\nX-Nonce: %s\r\nX-Signature: %s\r\nUser-Agent: nirmala-kiosk/%s\r\n%s%s%s",
                      outlet, setCode, ROLE_NAME[role], ts, nonce, sig, fw, ifNoneMatch ? "If-None-Match: " : "", ifNoneMatch ? ifNoneMatch : "", ifNoneMatch ? "\r\n" : "");
    ms::wipe(sig, sizeof sig);
    if (hl <= 0 || hl >= (int)sizeof hdr) { setErr("request too long"); ms::wipe(secret, sizeof secret); return 0; }
    mh::Reply r;
    const uint32_t tReq = mp::millis();
    status = mh::exchange(t, host, method, path, hdr, body, bodyLen, rx, sizeof rx, r, MAPI_REPLY_MS);
    if (outReply) *outReply = r;
    if (trace) {
      uint32_t hf, hb;
      mp::heap(&hf, &hb);
      mp::log("PAY: %s %s -> %d in %lu ms (heap free %lu, blk %lu)", method, path, status, (unsigned long)(mp::millis() - tReq), (unsigned long)hf, (unsigned long)hb);
    }
    if (status == 0 || r.close) t.close();
    if (status == 0) {
      // A kept-alive connection the server or a NAT dropped fails at once on its first use: send the same request again on a new connection
      // (every request is safe to repeat: payments carry client_ref, events event_id). A slow failure is a timeout: no second try, the caller's backoff applies.
      if (!freshTried && mapiRetryFresh(0, reused, 0) && (uint32_t)(mp::millis() - tCall) < 3000UL) {
        freshTried = true;
        mp::log("API: the kept connection was dead (%s), trying a new one", path);
        continue;
      }
      setErr("no reply");
      break;
    }
    int n = (status == 304 || r.truncated || !r.bodyLen) ? -1 : mj::parse(doc, rx, r.bodyLen, tk, MAPI_TOKENS);
    docOk = n > 0;
    if (status == 401 && docOk) {                                      // clock more than 60 s off: take the server's time once and sign again
      char code[24] = "";
      int er = mj::get(doc, 0, "error");
      mj::getStr(doc, er, "code", code, sizeof code);
      long st = 0;
      if (!strcmp(code, "TIMESTAMP_SKEW") && !skewTried && (mj::getNum(doc, 0, "server_time", &st) || mj::getNum(doc, er, "server_time", &st)) && st > 1700000000L) {
        skewTried = true;
        uint32_t raw = mp::epoch();
        clockAdj = (int32_t)((int64_t)st - (int64_t)raw);
        mp::log("API: clock was %ld s off, corrected", (long)clockAdj);
        continue;
      }
    }
    break;
  }
  ms::wipe(secret, sizeof secret);
  return status;
}

// error.code of the last reply ("" when it had none)
void errCode(char *out, size_t n) {
  out[0] = 0;
  if (!docOk) return;
  int er = mj::get(doc, 0, "error");
  mj::getStr(doc, er, "code", out, n);
}

// A request that worked or failed: keep the connection health in one place.
void markOk(int role) {
  Lock l;
  goodCount++;
  g.okAt[role] = mp::millis();
  g.okEver = true;
  g.err[0] = 0;
  g.authBad = false;
  backoffMs = 0;
}
void markFail(uint32_t now, int status) {
  if (status == 401 || status == 403) {
    Lock l;
    g.authBad = true;
    copy(g.err, sizeof g.err, "credentials refused");
    backoffMs = 30000;
  } else {
    backoffMs = backoffMs ? (backoffMs * 2 > 30000 ? 30000 : backoffMs * 2) : 1000;
  }
  nextTryMs = now + backoffMs + (mp::random32() % 500);
}

// Remember how the last heartbeat / config / commands request went (kind 0 hb, 1 cfg, 2 cmd). A line in the log only when the
// outcome changes, never one per request.
void linkNote(int kind, int role, int st, bool good) {
  bool say = false, ok = false; int streak = 0;
  {
    Lock l;
    Shared::Link &k = g.link[role];
    k.tried = true;
    if (kind == 1) k.cfg = (uint16_t)st;
    if (kind == 2) k.cmd = (uint16_t)st;
    // After a failure the worker waits (up to 30 s) and the config / commands requests come first, so during an outage they are what
    // finds out; any request that failed in the way a heartbeat fails counts as the heartbeat's failure. A good one only counts for a heartbeat.
    if (kind != 0 && !(st == 0 || st >= 500 || st == 401 || st == 403)) return;
    uint16_t before = k.hb; bool had = k.okSeen || k.streak;
    k.hb = (uint16_t)st;
    if (good) { k.okAt = mp::millis(); k.okSeen = true; k.okCount++; k.streak = 0; ok = true; say = !(had && before == 200); }
    else { if (k.streak < 65535) k.streak++; say = !had || before != (uint16_t)st; }
    streak = k.streak;
  }
  if (!say) return;
  const char *nm = role ? "dry" : "wash";
  if (ok) mp::log("API: hb %s ok", nm);
  else mp::log("API: hb %s FAIL %d (n=%d)", nm, st, streak);
}

// ---- config
void applyConfig(int role) {
  int pr = mj::get(doc, 0, "programs");
  if (pr < 0 || mj::type(doc, pr) != mj::T_ARR) { mp::log("API: config of %s has no programs list", ROLE_NAME[role]); return; }
  MapiProgram list[MAPI_MAX_PROGRAMS];
  int n = 0, skipped = 0;
  for (int i = 0; i < mj::len(doc, pr); i++) {
    int p = mj::at(doc, pr, i);
    bool active = true;
    mj::getBool(doc, p, "active", &active);
    char id[40], name[40], kind[12] = "";
    long price = -1, minutes = 0;
    bool ok = mj::getStr(doc, p, "id", id, sizeof id) && id[0] && mj::getStr(doc, p, "name", name, sizeof name) &&
              mj::getNum(doc, p, "price", &price) && mj::getNum(doc, p, "minutes", &minutes);
    mj::getStr(doc, p, "kind", kind, sizeof kind);
    if (kind[0] && strcmp(kind, ROLE_NAME[role])) ok = false;           // a program of the other machine in this machine's list
    if (!active) continue;
    if (!ok || price < 0 || price > 100000000L || minutes < 1 || minutes > 600) { skipped++; continue; }
    if (n >= MAPI_MAX_PROGRAMS) { skipped++; continue; }
    MapiProgram &o = list[n++];
    memset(&o, 0, sizeof o);
    copy(o.id, sizeof o.id, id);
    mapiCleanName(name, o.name, sizeof o.name);
    if (!o.name[0]) copy(o.name, sizeof o.name, "Program");
    o.price = (uint32_t)price;
    o.minutes = (uint16_t)minutes;
  }
  char ver[24] = "";
  if (!mj::getStr(doc, 0, "config_version", ver, sizeof ver)) { long v; if (mj::getNum(doc, 0, "config_version", &v)) snprintf(ver, sizeof ver, "%ld", v); }
  char oname[40] = "", cleaned[40];
  mj::getStr(doc, mj::get(doc, 0, "screen"), "outlet_name", oname, sizeof oname);
  mapiCleanName(oname, cleaned, sizeof cleaned);
  long pt = 0;
  mj::getNum(doc, 0, "payment_timeout_s", &pt);
  // the machine's name is "<kiosk> – <machine>" ("Kiosk1 – Mesin Cuci"): the kiosk is what comes before the first dash that has a space on each side
  char label[24] = "";
  {
    char raw[48] = "";
    mj::getStr(doc, mj::get(doc, 0, "machine"), "label", raw, sizeof raw);
    size_t cut = strlen(raw);
    for (size_t i = 0; raw[i]; i++) {
      if (raw[i] != ' ') continue;
      const char *q = raw + i + 1;
      if (!strncmp(q, "\xE2\x80\x93 ", 4) || !strncmp(q, "\xE2\x80\x94 ", 4) || !strncmp(q, "- ", 2)) { cut = i; break; }
    }
    raw[cut] = 0;
    mapiCleanName(raw, label, sizeof label);
  }
  {
    Lock l;
    if (label[0]) copy(g.kioskLabel, sizeof g.kioskLabel, label);
    bool same = g.loaded[role] && g.nprog[role] == n && !memcmp(g.prog[role], list, sizeof(MapiProgram) * (size_t)n);
    for (int i = 0; i < n; i++) g.prog[role][i] = list[i];
    g.nprog[role] = (uint8_t)n;
    g.loaded[role] = true;
    if (!same) g.progNew[role] = true;
    copy(g.cfgVer[role], sizeof g.cfgVer[role], ver);
    if (cleaned[0]) copy(g.outletName, sizeof g.outletName, cleaned);
    if (pt >= 30 && pt <= 3600) g.payTimeoutS = (uint16_t)pt;
    char data[48];
    snprintf(data, sizeof data, "{\"config_version\":\"%s\"}", ver);
    pushEvent(role, "config_applied", NULL, data);
  }
  mp::log("API: %s config v%s: %d program(s)%s", ROLE_NAME[role], ver, n, skipped ? ", some skipped" : "");
}

void doConfig(int role, uint32_t now) {
  char ver[24], inm[32] = "";
  { Lock l; copy(ver, sizeof ver, g.cfgVer[role]); }
  if (ver[0]) snprintf(inm, sizeof inm, "\"%s\"", ver);
  int st = call(role, "GET", MAPI_PREFIX "/config", NULL, inm[0] ? inm : NULL);
  linkNote(1, role, st, false);
  if (st == 200 && docOk) { markOk(role); applyConfig(role); R[role].cfgWanted = false; R[role].cfgAt = now + 600000UL; }
  else if (st == 304) { markOk(role); R[role].cfgWanted = false; R[role].cfgAt = now + 600000UL; }
  else if (st == 0 || st >= 500 || st == 401 || st == 403) { markFail(now, st); R[role].cfgAt = now + 5000; }
  else { markOk(role); mp::log("API: config of %s refused (HTTP %d)", ROLE_NAME[role], st); R[role].cfgAt = now + 30000; }
}

// ---- heartbeat
// Body: fw, state, [config_version], last_seq, then (new, optional for the backend) "cmd" = id of the START command being run (only while state is "running" and the id is known)
// and "boot_s" = seconds since boot. Worst case: ~60 fixed + fw 15 + state 19 + ver 23 + seq 10 + cmd 39 + boot_s 10 = ~176 bytes, well under 288.
static void hbBody(char *body, size_t cap, const char *fw, const char *state, const char *ver, uint32_t seq, const char *cmd, uint32_t bootS) {
  size_t n = (size_t)snprintf(body, cap, "{\"fw\":\"%s\",\"state\":\"%s\"", fw, state);
  if (ver[0] && n < cap) n += (size_t)snprintf(body + n, cap - n, ",\"config_version\":\"%s\"", ver);
  if (n < cap) n += (size_t)snprintf(body + n, cap - n, ",\"last_seq\":%lu", (unsigned long)seq);
  if (cmd[0] && !strcmp(state, "running") && n < cap) n += (size_t)snprintf(body + n, cap - n, ",\"cmd\":\"%s\"", cmd);
  if (n < cap) n += (size_t)snprintf(body + n, cap - n, ",\"boot_s\":%lu}", (unsigned long)bootS);
}
void doHeartbeat(int role, uint32_t now) {
  char state[20], ver[24], fw[16], cmd[40];
  uint32_t seq;
  { Lock l; copy(state, sizeof state, g.state[role][0] ? g.state[role] : "idle"); copy(ver, sizeof ver, g.cfgVer[role]); copy(fw, sizeof fw, g.fw); seq = g.evSeq[role]; copy(cmd, sizeof cmd, g.runCmd[role]); }
  char body[288];
  hbBody(body, sizeof body, fw, state, ver, seq, cmd, mp::millis() / 1000UL);
  int st = call(role, "POST", MAPI_PREFIX "/heartbeat", body, NULL);
  linkNote(0, role, st, st == 200 && docOk);
  if (st == 200 && docOk) {
    markOk(role);
    long v;
    if (mj::getNum(doc, 0, "poll_interval_ms", &v)) R[role].pollEvery = clampU(v, 1000, 60000);
    if (mj::getNum(doc, 0, "heartbeat_interval_s", &v)) R[role].hbEvery = clampU(v, 5, 120) * 1000UL;
    bool b = false;
    if (mj::getBool(doc, 0, "commands_pending", &b) && b) R[role].pollAt = now;
    if (mj::getBool(doc, 0, "config_changed", &b) && b) { R[role].cfgWanted = true; R[role].cfgAt = now; }
    if (!R[role].bootSent) {
      R[role].bootSent = true;
      Lock l;
      pushEvent(role, "boot", NULL, NULL);
    }
  } else if (st == 0 || st >= 500 || st == 401 || st == 403) markFail(now, st);
  else markOk(role);
  R[role].hbAt = now + R[role].hbEvery;
}

// ---- commands
void doPoll(int role, uint32_t now) {
  char path[96];
  if (R[role].cursor[0]) snprintf(path, sizeof path, MAPI_PREFIX "/commands?wait=0&after=%s", R[role].cursor);
  else snprintf(path, sizeof path, MAPI_PREFIX "/commands?wait=0");
  int st = call(role, "GET", path, NULL, NULL);
  linkNote(2, role, st, false);
  if (R[role].fastUntil && due(now, R[role].fastUntil)) R[role].fastUntil = 0;
  R[role].pollAt = now + (R[role].fastUntil ? 1000UL : R[role].pollEvery);       // faster for a minute after a payment: the START command is on its way
  if (st != 200 || !docOk) {
    if (st == 0 || st >= 500 || st == 401 || st == 403) markFail(now, st); else markOk(role);
    return;
  }
  markOk(role);
  int arr = mj::get(doc, 0, "commands");
  bool all = true;
  int got = 0;
  for (int i = 0; i < mj::len(doc, arr); i++) {
    int c = mj::at(doc, arr, i);
    MapiCmd m;
    memset(&m, 0, sizeof m);
    m.role = (uint8_t)role;
    if (!mj::getStr(doc, c, "id", m.id, sizeof m.id) || !m.id[0]) continue;
    mj::getStr(doc, c, "type", m.type, sizeof m.type);
    char exp[40] = "";
    if (mj::getStr(doc, c, "expires_at", exp, sizeof exp)) m.expiresAt = mapiParseIso(exp);
    int pl = mj::get(doc, c, "payload");
    mj::getStr(doc, pl, "program_id", m.programId, sizeof m.programId);
    mj::getStr(doc, pl, "source", m.source, sizeof m.source);
    long mins = 0;
    if (mj::getNum(doc, pl, "minutes", &mins) && mins > 0 && mins <= 600) m.minutes = (uint16_t)mins;
    Lock l;
    bool have = false;
    for (int k = 0; k < g.ncmd; k++) if (!strcmp(g.cmd[k].id, m.id)) have = true;
    if (have) continue;
    if (g.ncmd >= MAPI_CMD_Q) { all = false; continue; }
    g.cmd[g.ncmd++] = m;
    got++;
  }
  char cur[24] = "";
  if (all && mj::getStr(doc, 0, "next_cursor", cur, sizeof cur) && cur[0]) copy(R[role].cursor, sizeof R[role].cursor, cur);
  if (got) mp::log("API: %d command(s) for the %s", got, ROLE_NAME[role]);
}

// ---- payments
MapiErr errFrom(int st) {
  char code[32];
  errCode(code, sizeof code);
  if (!strcmp(code, "MACHINE_BUSY")) return ME_BUSY;
  if (!strcmp(code, "MACHINE_RESERVED")) return ME_RESERVED;
  if (!strcmp(code, "PROGRAM_NOT_AVAILABLE")) return ME_NOT_AVAILABLE;
  if (!strcmp(code, "GATEWAY_UNAVAILABLE") || st == 503) return ME_GATEWAY;
  if (st == 401 || st == 403) return ME_AUTH;
  if (st == 404) return ME_NOT_AVAILABLE;
  if (st == 0) return ME_OFFLINE;
  return ME_FAILED;
}

// What the server said about the payment, into g.pay (caller holds the lock). Returns true when the reply could be read.
bool readPayment(const char *what) {
  char status[20] = "", id[40] = "", qr[MAPI_QR_MAX + 8] = "", exp[40] = "", paidAt[40] = "", cmd[40] = "";
  long amount = 0;
  mj::getStr(doc, 0, "status", status, sizeof status);
  mj::getStr(doc, 0, "payment_id", id, sizeof id);
  mj::getStr(doc, 0, "qr_string", qr, sizeof qr);
  mj::getStr(doc, 0, "expires_at", exp, sizeof exp);
  mj::getStr(doc, 0, "paid_at", paidAt, sizeof paidAt);
  mj::getStr(doc, 0, "command_id", cmd, sizeof cmd);
  mj::getNum(doc, 0, "amount", &amount);
  if (!status[0] && !paidAt[0]) return false;
  for (char *c = status; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32);
  if (id[0]) copy(g.payId, sizeof g.payId, id);
  if (strlen(qr) <= MAPI_QR_MAX && qr[0]) copy(g.pay.qr, sizeof g.pay.qr, qr);
  if (exp[0]) g.pay.expiresAt = mapiParseIso(exp);
  if (amount > 0) g.pay.amount = (uint32_t)amount;
  if (cmd[0]) copy(g.pay.cmdId, sizeof g.pay.cmdId, cmd);
  uint8_t was = g.pay.state;
  bool paid = paidAt[0] || !strcmp(status, "paid") || !strcmp(status, "settled") || !strcmp(status, "success") || !strcmp(status, "succeeded") || !strcmp(status, "completed");
  if (paid) g.pay.state = MPAY_PAID;
  else if (!strcmp(status, "expired")) { g.pay.state = MPAY_FAILED; g.pay.err = ME_EXPIRED; }
  else if (!strcmp(status, "cancelled") || !strcmp(status, "canceled")) { g.pay.state = MPAY_FAILED; g.pay.err = ME_CANCELLED; }
  else if (!strcmp(status, "failed") || !strcmp(status, "error") || !strcmp(status, "rejected")) { g.pay.state = MPAY_FAILED; g.pay.err = ME_FAILED; }
  else g.pay.state = g.pay.qr[0] ? MPAY_PENDING : MPAY_CREATING;
  if (was != g.pay.state) g.pay.rev++;
  mp::log("API: payment %s: %s", what, status);
  return true;
}

void payFail(MapiErr e) {
  Lock l;
  g.pay.state = MPAY_FAILED;
  g.pay.err = e;
  g.pay.rev++;
  g.payCreate = false;
}

// The id of a payment that is waiting is kept in NVS, so that after a restart (which loses the payment) the kiosk can cancel it at the server
// instead of running into 409 MACHINE_RESERVED until it expires. Called from the worker, outside the lock.
void persistPayId() {
  char want[48] = "";
  {
    Lock l;
    if (g.pay.state == MPAY_PENDING && g.payId[0]) snprintf(want, sizeof want, "%d:%s", (int)g.pay.role, g.payId);
  }
  if (strcmp(want, savedRef)) { mp::saveStr("payid", want); copy(savedRef, sizeof savedRef, want); }
}
bool splitRef(const char *ref, int *role, char *id, size_t n) {
  if (!ref[0] || ref[1] != ':' || (ref[0] != '0' && ref[0] != '1') || !ref[2]) return false;
  *role = ref[0] - '0';
  copy(id, n, ref + 2);
  return true;
}
// Cancel the payment named by staleRef. Returns true when it is settled one way or the other (no need to try again).
bool cancelStale(uint32_t now) {
  int role; char id[40];
  if (!splitRef(staleRef, &role, id, sizeof id)) { staleRef[0] = 0; mp::saveStr("payid", ""); savedRef[0] = 0; return true; }
  char path[110];
  snprintf(path, sizeof path, MAPI_PREFIX "/payments/%s/cancel", id);
  int st = call(role, "POST", path, NULL, NULL);
  if (st == 0 || st >= 500 || st == 401 || st == 403) { markFail(now, st); return false; }
  markOk(role);
  mp::log("PAY: payment %s left behind by a restart: cancel answered HTTP %d", id, st);     // 200 cancelled, 409 already paid or ended, 404 unknown: all final
  staleRef[0] = 0;
  mp::saveStr("payid", "");
  savedRef[0] = 0;
  return true;
}

void doPayCreate(uint32_t now) {
  char ref[40], prog[40], q1[48], q2[48], body[200];
  int role;
  { Lock l; copy(ref, sizeof ref, g.payRef); copy(prog, sizeof prog, g.payProg); role = g.pay.role; g.payCreate = false; }
  mj::quote(prog, q1, sizeof q1);
  mj::quote(ref, q2, sizeof q2);
  snprintf(body, sizeof body, "{\"program_id\":%s,\"client_ref\":%s}", q1, q2);
  const uint32_t tPay = mp::millis();
  int st = call(role, "POST", MAPI_PREFIX "/payments", body, NULL);
  if (st == 409 && docOk) {
    char code[32];
    errCode(code, sizeof code);
    if (mapiCancelStaleAndRetry(mapiConflictKind(code), staleRef[0] != 0, false)) {
      mp::log("PAY: 409 %s: cancelling the payment left behind by a restart, then creating again", code);
      if (cancelStale(now)) st = call(role, "POST", MAPI_PREFIX "/payments", body, NULL);
    }
  }
  mp::log("PAY: create finished: HTTP %d after %lu ms", st, (unsigned long)(mp::millis() - tPay));
  if ((st == 200 || st == 201) && docOk) {
    markOk(role);
    Lock l;
    if (!readPayment("created") || ((g.pay.state == MPAY_PENDING || g.pay.state == MPAY_CREATING) && !g.pay.qr[0])) {
      g.pay.state = MPAY_FAILED; g.pay.err = ME_FAILED; g.pay.rev++;                    // a payment without a QR code cannot be paid
    } else if (g.pay.state == MPAY_PENDING) {
      g.pay.rev++;
      g.payPollAt = now + MAPI_PAY_POLL_MS;
      int32_t span = g.pay.expiresAt ? (int32_t)(g.pay.expiresAt - nowEpoch()) : (int32_t)(g.payTimeoutS ? g.payTimeoutS : 300);
      if (span < 30) span = 30;
      g.payGiveUp = now + (uint32_t)(span > 3600 ? 3600 : span) * 1000UL + 60000UL;     // the server reports expiry itself; this only ends a silent one
    }
  } else if (st == 0) {
    markFail(now, 0);
    payFail(ME_OFFLINE);
  } else {
    MapiErr e = errFrom(st);
    if (st >= 500 || st == 401 || st == 403) markFail(now, st); else markOk(role);
    mp::log("API: payment refused (HTTP %d, %d)", st, (int)e);
    payFail(e);
  }
}

void doPayPoll(uint32_t now) {
  char id[40];
  int role;
  { Lock l; copy(id, sizeof id, g.payId); role = g.pay.role; g.payPollAt = now + MAPI_PAY_POLL_MS; }
  if (!id[0]) { Lock l; g.payPollAt = now + 500; return; }
  char path[96];
  snprintf(path, sizeof path, MAPI_PREFIX "/payments/%s", id);
  int st = call(role, "GET", path, NULL, NULL);
  if (st == 200 && docOk) {
    markOk(role);
    Lock l;
    readPayment("status");
    if (g.pay.state == MPAY_PAID) { R[role].pollAt = now; R[role].fastUntil = now + 60000UL; }          // the START command comes next: fetch it at once
  } else if (st == 404) {
    markOk(role);
    payFail(ME_FAILED);
  } else if (st == 0 || st >= 500 || st == 401 || st == 403) markFail(now, st);
  Lock l;
  if (g.pay.state == MPAY_PENDING && due(now, g.payGiveUp)) { g.pay.state = MPAY_FAILED; g.pay.err = ME_EXPIRED; g.pay.rev++; }
}

void doPayCancel(uint32_t now) {
  char id[40];
  int role;
  { Lock l; copy(id, sizeof id, g.payId); role = g.pay.role; }
  if (!id[0]) { Lock l; g.payCancel = false; g.pay.state = MPAY_NONE; g.pay.rev++; return; }          // never reached the server
  char path[110];
  snprintf(path, sizeof path, MAPI_PREFIX "/payments/%s/cancel", id);
  int st = call(role, "POST", path, NULL, NULL);
  if (st == 0 || st >= 500) { markFail(now, st); return; }                                         // try again
  markOk(role);
  Lock l;
  g.payCancel = false;
  if (st == 200 && docOk && readPayment("cancel") && g.pay.state == MPAY_PAID) return;               // paid in the last second: it goes ahead
  if (st == 409) { g.payPollAt = now; return; }                                                      // not pending any more (paid or ended): the next poll tells which
  g.pay.state = MPAY_NONE;
  g.pay.rev++;
}

// ---- acknowledgements and events
void doAck(uint32_t now) {
  Ack a;
  { Lock l; a = g.ack[0]; }
  char path[120], body[120], q[48];
  snprintf(path, sizeof path, MAPI_PREFIX "/commands/%s/ack", a.id);
  int n = snprintf(body, sizeof body, "{\"status\":\"%s\"", a.status);
  if (a.at[0]) n += snprintf(body + n, sizeof body - (size_t)n, ",\"at\":\"%s\"", a.at);
  if (a.reason[0]) { mj::quote(a.reason, q, sizeof q); n += snprintf(body + n, sizeof body - (size_t)n, ",\"reason\":%s", q); }
  snprintf(body + n, sizeof body - (size_t)n, "}");
  int st = call(a.role, "POST", path, body, NULL);
  bool drop = false;
  if (st == 200) { markOk(a.role); drop = true; mp::log("API: ack %s ok", a.status); }
  else if (st == 404 || st == 409 || st == 410 || st == 400) { markOk(a.role); drop = true; mp::log("API: ack %s answered HTTP %d, dropped", a.status, st); }
  else markFail(now, st);
  Lock l;
  if (g.nack && !strcmp(g.ack[0].id, a.id) && !strcmp(g.ack[0].status, a.status)) {
    if (drop || ++g.ack[0].tries >= 30) { for (int k = 0; k + 1 < g.nack; k++) g.ack[k] = g.ack[k + 1]; g.nack--; }
    else { Ack keep = g.ack[0]; keep.due = now + 5000; for (int k = 0; k + 1 < g.nack; k++) g.ack[k] = g.ack[k + 1]; g.ack[g.nack - 1] = keep; }       // others go first
  }
}

void doEvents(uint32_t now) {
  Ev batch[10];
  int n = 0, role;
  {
    Lock l;
    role = g.ev[0].role;
    for (int i = 0; i < g.nev && n < 10; i++) if (g.ev[i].role == role) batch[n++] = g.ev[i];
  }
  static char body[1800];
  char sentAt[24];
  mapiIsoNow(sentAt);
  int o = snprintf(body, sizeof body, "{\"events\":[");
  for (int i = 0; i < n; i++) {
    o += snprintf(body + o, sizeof body - (size_t)o, "%s{\"event_id\":\"%s\",\"seq\":%lu,\"type\":\"%s\",\"at\":\"%s\"", i ? "," : "", batch[i].id, (unsigned long)batch[i].seq, batch[i].type,
                  batch[i].at[0] ? batch[i].at : sentAt);
    if (batch[i].cmd[0]) o += snprintf(body + o, sizeof body - (size_t)o, ",\"command_id\":\"%s\"", batch[i].cmd);
    if (batch[i].data[0]) o += snprintf(body + o, sizeof body - (size_t)o, ",\"data\":%s", batch[i].data);
    o += snprintf(body + o, sizeof body - (size_t)o, "}");
    if (o > (int)sizeof body - 330) { n = i + 1; break; }
  }
  snprintf(body + o, sizeof body - (size_t)o, "]}");
  int st = call(role, "POST", MAPI_PREFIX "/events", body, NULL);
  bool drop = st == 200 || st == 400;
  if (st == 0 || st >= 500 || st == 401 || st == 403) markFail(now, st); else markOk(role);
  Lock l;
  if (drop) {
    for (int i = 0; i < n; i++)
      for (int k = 0; k < g.nev; k++)
        if (!strcmp(g.ev[k].id, batch[i].id)) { for (int m = k; m + 1 < g.nev; m++) g.ev[m] = g.ev[m + 1]; g.nev--; break; }
    g.evDue = g.nev ? now + 800 : 0;
    mp::log("API: %d event(s) sent (HTTP %d)", n, st);
  } else g.evDue = now + 5000;
}

}  // namespace

// ======================================================================= one unit of work
void mapiStep(uint32_t now) {
  bool reset, suspend;
  {
    Lock l;
    reset = g.reset; g.reset = false;
    suspend = g.suspend;
    if (!g.configured) return;
  }
  mh::Transport &t = mp::transport();
  if (reset) { t.close(); resetWorker(now); }
  if (suspend) {                                                       // the update download needs the memory: let go of the connection
    if (t.isOpen()) t.close();
    Lock l;
    g.suspended = true;
    return;
  }
  if (!mp::linkUp()) { if (t.isOpen()) t.close(); return; }
  if (!nowEpoch()) { setErr("waiting for the clock"); return; }
  if (backoffMs && !due(now, nextTryMs)) return;                       // waiting after a failure (nextTryMs is only meaningful then)

  // 0. a payment this kiosk left behind when it restarted: cancel it at the server (once online), so the machine is not "reserved" until it expires
  if (!staleLoaded) {
    staleLoaded = true;
    mp::loadStr("payid", staleRef, sizeof staleRef);
    copy(savedRef, sizeof savedRef, staleRef);
    if (staleRef[0]) mp::log("PAY: a payment was waiting when the kiosk restarted (%s): cancelling it", staleRef);
  }
  if (staleRef[0]) { bool busy; { Lock l; busy = g.payCreate; } if (!busy) { cancelStale(now); return; } }
  // 1. the customer's payment
  bool create, cancel;
  { Lock l; create = g.payCreate; cancel = g.payCancel && !g.payCreate; }
  if (create) { doPayCreate(now); persistPayId(); return; }
  if (cancel) { doPayCancel(now); persistPayId(); return; }
  // 2. answers to the server
  bool ack;
  { Lock l; ack = g.nack > 0 && due(now, g.ack[0].due); }
  if (ack) { doAck(now); return; }
  // 3. waiting for the customer to pay
  bool pollPay;
  { Lock l; pollPay = g.pay.state == MPAY_PENDING && due(now, g.payPollAt); }
  if (pollPay) { doPayPoll(now); persistPayId(); return; }
  // 4. each machine in turn: its config, its commands, its heartbeat
  for (int k = 0; k < MAPI_ROLES; k++) {
    int r = (rr + k) % MAPI_ROLES;
    bool served;
    { Lock l; served = g.secret[r][0] != 0; }
    if (!served) continue;
    if (R[r].cfgWanted && due(now, R[r].cfgAt)) { rr = (uint8_t)(r + 1); doConfig(r, now); return; }
    if (due(now, R[r].pollAt)) { rr = (uint8_t)(r + 1); doPoll(r, now); return; }
    if (due(now, R[r].hbAt)) { rr = (uint8_t)(r + 1); doHeartbeat(r, now); return; }
  }
  // 5. events
  bool ev;
  { Lock l; ev = g.nev > 0 && g.evDue && due(now, g.evDue); }
  if (ev) doEvents(now);
}

#ifdef MAPI_TEST
// Tests and the screen simulator start every scenario from a blank client.
void mapiTestReset() {
  memset(&g, 0, sizeof g);
  memset(R, 0, sizeof R);
  backoffMs = nextTryMs = 0; clockAdj = 0; rr = 0; docOk = false;
  goodCount = 0; staleRef[0] = savedRef[0] = 0; staleLoaded = false;
}
uint32_t mapiTestClockAdjust() { return (uint32_t)clockAdj; }
#endif

#endif
