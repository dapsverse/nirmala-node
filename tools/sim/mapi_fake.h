#pragma once
/*
 * The kiosk's Machine API client on a PC: the machine it runs on (clock, link, memory, storage) and a fake Nirmala backend behind a fake
 * connection. Used by tests/mapi_test.cpp and by the screen simulators (sim_main.cpp, web_main.cpp, through sim_backend.h). Include it in ONE .cpp file.
 * A simulator that has its own clock defines FAKE_MS (the name of its millisecond counter) before including this file.
 *
 * The fake backend checks what the real one checks: the identity headers, the timestamp window (+-60 s, with TIMESTAMP_SKEW and
 * server_time), a nonce never seen in the last 5 minutes, and the HMAC-SHA256 signature of METHOD\nPATH\nts\nnonce\nsha256hex(body).
 * It serves heartbeat, config (ETag), commands (cursor), command ack, events, payments (create / status / cancel) as the OpenAPI spec
 * describes them, and has handles for the test to play the cashier and the customer's phone.
 */
#include <stdarg.h>
#include <time.h>
#include <stdio.h>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "sha256_portable.h"
#include "../../esp32-kiosk/src/mapi_platform.h"
#include "../../esp32-kiosk/src/mapi_sign.h"
#include "../../esp32-kiosk/src/mapi_json.h"

#ifndef FAKE_MS
namespace fake { inline uint32_t g_ms = 100000; }               // the kiosk's milliseconds
#define FAKE_MS fake::g_ms
#endif

// ---------------------------------------------------------------- hashes for the signer
namespace ms {
bool sha256(const uint8_t *d, size_t n, uint8_t out[32]) { shaport::sha256(d, n, out); return true; }
bool hmacSha256(const uint8_t *k, size_t kn, const uint8_t *m, size_t mn, uint8_t out[32]) { shaport::hmac(k, kn, m, mn, out); return true; }
}  // namespace ms

namespace fake {

inline std::string hexOf(const uint8_t *b, size_t n) { std::string s(2 * n, '0'); ms::toHex(b, n, &s[0]); return s; }
inline std::string sha256hex(const std::string &s) { uint8_t h[32]; shaport::sha256((const uint8_t *)s.data(), s.size(), h); return hexOf(h, 32); }
inline std::string jstr(const std::string &s) { std::string o = "\""; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; } return o + "\""; }

struct Req { std::string method, path, body; std::map<std::string, std::string> h; };

struct Backend {
  std::string outlet = "123e4567-e89b-12d3-a456-426614174000", setCode = "SET-AB12";
  std::string secret[2] = { std::string(32, '\0'), std::string(32, '\0') };   // hex, set by reset()
  int64_t skewSeconds = 0;                       // the server's clock minus the kiosk's clock
  bool checkSignatures = true;
  std::set<std::string> nonces;
  int forceStatus = 0; std::string forceCode;     // answer every request with this error (0 = off)
  int dropReplies = 0;                            // swallow this many replies (the connection just goes silent)
  // ---- programs
  struct Prog { std::string id, kind, name; long price, minutes; bool active; };
  std::vector<Prog> progs[2];
  int cfgVersion[2] = { 3, 2 };
  bool configChanged[2] = { false, false };
  std::string outletName = "Kios Uji";
  std::string qrOverride;                         // when set: every payment gets this QR text (the simulators' pictures)
  // ---- commands
  struct Cmd { std::string id, type, programId, source; int minutes; uint32_t seq; std::string status; int role; uint32_t expiresAt; std::string reason; };
  std::vector<Cmd> cmds;
  uint32_t nextSeq = 1;
  // ---- payments
  struct Pay { std::string id, ref, programId, status, qr, cmdId; int role; long amount; uint32_t expiresAt, paidAt; };
  std::vector<Pay> pays;
  // ---- what the server saw
  struct Seen { std::string role, method, path, body; };
  std::vector<Seen> log;
  std::vector<std::string> events, acks, heartbeatState[2];
  std::string heartbeatBody[2];
  int count[2] = { 0, 0 };                        // requests per role
  int idn = 1;

  uint32_t now();                                 // the server's clock (epoch seconds)
  void reset();
  std::string newId(const char *p) { char b[48]; snprintf(b, sizeof b, "%s-%04d", p, idn++); return b; }
  std::string cmdJson(const Cmd &c);
  std::string payJson(const Pay &p);
  std::string reply(int status, const std::string &body, const char *extra = "");
  std::string error(int status, const char *code, const char *msg) {
    return reply(status, "{\"error\":{\"code\":\"" + std::string(code) + "\",\"message\":\"" + msg + "\",\"request_id\":\"r1\"}}");
  }
  std::string handle(const Req &r);
  // ---- handles for the test
  Cmd &cashierStart(int role, const std::string &programId, int minutes, const char *source = "cashier") {
    Cmd c; c.id = newId("cmd"); c.type = "START"; c.programId = programId; c.source = source; c.minutes = minutes; c.seq = nextSeq++;
    c.status = "pending"; c.role = role; c.expiresAt = now() + 120;
    cmds.push_back(c);
    return cmds.back();
  }
  Pay *pay(const std::string &id) { for (auto &p : pays) if (p.id == id) return &p; return nullptr; }
  void customerPays(const std::string &id) {      // the phone scanned the QR and paid: the server makes the START command
    Pay *p = pay(id);
    if (!p || p->status != "pending") return;
    p->status = "paid"; p->paidAt = now();
    Cmd &c = cashierStart(p->role, p->programId, 0, "kiosk_payment");
    c.minutes = 0; c.expiresAt = now() + 1800;
    for (auto &pr : progs[p->role]) if (pr.id == p->programId) c.minutes = (int)pr.minutes;
    p->cmdId = c.id;
  }
  Cmd *cmd(const std::string &id) { for (auto &c : cmds) if (c.id == id) return &c; return nullptr; }
};

inline uint32_t g_epochBase = 1798098585;         // epoch seconds at g_ms == 0 (2026-12-24 07:49:45 UTC)
inline Backend backend;
inline bool g_link = true, g_memory = true, g_verbose = false;
inline std::map<std::string, uint32_t> g_store;
inline std::map<std::string, std::string> g_strStore;
inline std::vector<std::string> g_logLines;
inline uint32_t g_rng = 12345;

inline uint32_t Backend::now() { return (uint32_t)((int64_t)g_epochBase + FAKE_MS / 1000 + skewSeconds); }

inline void Backend::reset() {
  skewSeconds = 0; checkSignatures = true; nonces.clear(); forceStatus = 0; dropReplies = 0; cmds.clear(); pays.clear(); log.clear(); events.clear(); acks.clear();
  heartbeatState[0].clear(); heartbeatState[1].clear(); heartbeatBody[0].clear(); heartbeatBody[1].clear(); count[0] = count[1] = 0; nextSeq = 1; configChanged[0] = configChanged[1] = false; idn = 1;
  for (int r = 0; r < 2; r++) {
    secret[r] = std::string(r ? "fedcba9876543210" : "0123456789abcdef");
    secret[r] = secret[r] + secret[r] + secret[r] + secret[r];
  }
  progs[0] = { { "pw0000001", "washer", "cuci hemat", 2000, 5, true } };
  progs[1] = { { "pd0000001", "dryer", "kering hemat", 2100, 6, true } };
}

inline std::string Backend::reply(int status, const std::string &body, const char *extra) {
  const char *txt = status == 200 ? "OK" : status == 201 ? "Created" : status == 304 ? "Not Modified" : status == 401 ? "Unauthorized" : status == 404 ? "Not Found" : "Error";
  char h[300];
  if (status == 304) snprintf(h, sizeof h, "HTTP/1.1 304 Not Modified\r\n%s\r\n", extra);
  else snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: %zu\r\n%s\r\n", status, txt, body.size(), extra);
  return std::string(h) + (status == 304 ? "" : body);
}

inline std::string Backend::cmdJson(const Cmd &c) {
  char b[400];
  snprintf(b, sizeof b, "{\"id\":\"%s\",\"type\":\"%s\",\"issued_at\":\"2026-12-24T07:49:45Z\",\"expires_at\":\"%s\",\"payload\":{\"program_id\":%s,\"minutes\":%d,\"source\":\"%s\"}}",
           c.id.c_str(), c.type.c_str(), "2026-12-24T09:49:45.000Z", jstr(c.programId).c_str(), c.minutes, c.source.c_str());
  return b;
}
inline std::string Backend::payJson(const Pay &p) {
  char b[900];
  char exp[64], paid[64];
  // ISO text of an epoch value
  auto iso = [](uint32_t e, char *o) {
    time_t t = (time_t)e; struct tm tmv; gmtime_r(&t, &tmv);
    snprintf(o, 64, "%04d-%02d-%02dT%02d:%02d:%02d.000Z", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
  };
  iso(p.expiresAt, exp); iso(p.paidAt, paid);
  snprintf(b, sizeof b, "{\"payment_id\":\"%s\",\"order_id\":\"o-%s\",\"status\":\"%s\",\"amount\":%ld,\"list_price\":%ld,\"program_id\":%s,\"qr_string\":%s,\"expires_at\":\"%s\",\"paid_at\":%s,\"command_id\":%s}",
           p.id.c_str(), p.id.c_str(), p.status.c_str(), p.amount, p.amount, jstr(p.programId).c_str(), jstr(p.qr).c_str(), exp, p.paidAt ? (std::string("\"") + paid + "\"").c_str() : "null",
           p.cmdId.empty() ? "null" : jstr(p.cmdId).c_str());
  return b;
}

inline std::string Backend::handle(const Req &r) {
  auto H = [&](const char *k) { auto it = r.h.find(k); return it == r.h.end() ? std::string() : it->second; };
  std::string roleName = H("x-role");
  int role = roleName == "washer" ? 0 : roleName == "dryer" ? 1 : -1;
  log.push_back({ roleName, r.method, r.path, r.body });
  if (role < 0) return error(401, "UNAUTHORIZED", "no role");
  count[role]++;
  if (H("x-outlet-id") != outlet || H("x-set-code") != setCode) return error(403, "FORBIDDEN", "unknown machine");
  long ts = atol(H("x-timestamp").c_str());
  if (checkSignatures) {
    std::string nonce = H("x-nonce");
    bool nonceOk = nonce.size() >= 16 && nonce.size() <= 32 && nonce.find_first_not_of("0123456789abcdef") == std::string::npos;
    if (!nonceOk) return error(401, "BAD_NONCE", "nonce");
    if (labs(ts - (long)now()) > 60) {
      char b[200]; snprintf(b, sizeof b, "{\"error\":{\"code\":\"TIMESTAMP_SKEW\",\"message\":\"clock\",\"request_id\":\"r\"},\"server_time\":%u}", now());
      return reply(401, b);
    }
    if (nonces.count(nonce)) return error(401, "NONCE_REUSED", "nonce");
    nonces.insert(nonce);
    char sig[65];
    if (!ms::signature(secret[role].c_str(), r.method.c_str(), r.path.c_str(), H("x-timestamp").c_str(), nonce.c_str(), (const uint8_t *)r.body.data(), r.body.size(), sig) || H("x-signature") != sig)
      return error(401, "BAD_SIGNATURE", "signature");
  }
  if (forceStatus) return error(forceStatus, forceCode.c_str(), "forced");
  if (dropReplies > 0) { dropReplies--; return ""; }

  std::string path = r.path, query;
  size_t q = path.find('?');
  if (q != std::string::npos) { query = path.substr(q + 1); path = path.substr(0, q); }
  const std::string P = "/machine/v1";
  if (path.compare(0, P.size(), P) != 0) return error(404, "NOT_FOUND", "path");
  path = path.substr(P.size());

  mj::Tok tk[120]; mj::Doc d; bool hasBody = !r.body.empty() && mj::parse(d, r.body.c_str(), r.body.size(), tk, 120) > 0;
  auto bodyStr = [&](const char *k) { char b[600] = ""; if (hasBody) mj::getStr(d, 0, k, b, sizeof b); return std::string(b); };

  if (path == "/heartbeat" && r.method == "POST") {
    if (!hasBody) return error(400, "BAD_REQUEST", "body");
    heartbeatState[role].push_back(bodyStr("state"));
    heartbeatBody[role] = r.body;
    bool pending = false;
    for (auto &c : cmds) if (c.role == role && (c.status == "pending" || c.status == "delivered") && c.expiresAt > now()) pending = true;
    char b[300];
    snprintf(b, sizeof b, "{\"server_time\":%u,\"poll_interval_ms\":3000,\"heartbeat_interval_s\":20,\"commands_pending\":%s,\"config_changed\":%s,\"firmware_update\":false}", now(), pending ? "true" : "false", configChanged[role] ? "true" : "false");
    return reply(200, b);
  }
  if (path == "/config" && r.method == "GET") {
    std::string etag = "\"" + std::to_string(cfgVersion[role]) + "\"";
    if (H("if-none-match") == etag && !configChanged[role]) return reply(304, "", ("ETag: " + etag + "\r\n").c_str());
    configChanged[role] = false;
    std::string b = "{\"config_version\":\"" + std::to_string(cfgVersion[role]) + "\",\"machine\":{\"label\":\"Kios Uji \\u2013 Mesin\",\"kind\":\"" + roleName + "\",\"role\":\"" + roleName + "\",\"set_code\":\"" + setCode + "\",\"capacity_kg\":10},\"programs\":[";
    bool first = true;
    for (auto &p : progs[role]) {
      b += std::string(first ? "" : ",") + "{\"id\":" + jstr(p.id) + ",\"kind\":\"" + p.kind + "\",\"name\":" + jstr(p.name) + ",\"price\":" + std::to_string(p.price) + ",\"minutes\":" + std::to_string(p.minutes) +
           ",\"temp_c\":null,\"relay_profile\":null,\"active\":" + (p.active ? "true" : "false") + "}";
      first = false;
    }
    b += "],\"payment_timeout_s\":300,\"command_ttl_s\":120,\"paid_command_ttl_s\":1800,\"screen\":{\"outlet_name\":" + jstr(outletName) + "}}";
    return reply(200, b, ("ETag: " + etag + "\r\n").c_str());
  }
  if (path == "/commands" && r.method == "GET") {
    uint32_t after = 0;
    size_t a = query.find("after=c_");
    if (a != std::string::npos) after = (uint32_t)atol(query.c_str() + a + 8);
    std::string b = "{\"commands\":[";
    bool first = true;
    uint32_t last = after;
    for (auto &c : cmds) {
      if (c.role != role || c.seq <= after || c.expiresAt <= now() || (c.status != "pending" && c.status != "delivered")) continue;
      if (c.status == "pending") c.status = "delivered";
      b += (first ? "" : ",") + cmdJson(c);
      first = false;
      if (c.seq > last) last = c.seq;
    }
    char cur[40]; snprintf(cur, sizeof cur, "c_%06u", last);
    b += std::string("],\"next_cursor\":\"") + cur + "\",\"server_time\":" + std::to_string(now()) + "}";
    return reply(200, b);
  }
  if (path.compare(0, 10, "/commands/") == 0 && path.size() > 14 && path.compare(path.size() - 4, 4, "/ack") == 0 && r.method == "POST") {
    std::string id = path.substr(10, path.size() - 14);
    Cmd *c = cmd(id);
    if (!c || c->role != role) return error(404, "NOT_FOUND", "command");
    std::string st = bodyStr("status");
    if (st != "started" && st != "rejected" && st != "done") return error(400, "BAD_REQUEST", "status");
    acks.push_back(id + ":" + st + (bodyStr("reason").empty() ? "" : ":" + bodyStr("reason")));
    if (c->expiresAt <= now() && c->status != "started" && c->status != "done") return error(410, "COMMAND_EXPIRED", "expired");
    if ((c->status == "done" || c->status == "rejected") && c->status != st) return error(409, "ALREADY_ACKED", "final");
    c->status = st;
    return reply(200, "{\"command_id\":\"" + id + "\",\"status\":\"" + st + "\",\"refund\":\"none\"}");
  }
  if (path == "/events" && r.method == "POST") {
    int arr = mj::get(d, 0, "events");
    if (!hasBody || mj::type(d, arr) != mj::T_ARR) return error(400, "BAD_REQUEST", "events");
    int acc = 0, dup = 0;
    long lastSeq = 0;
    static const char *TYPES[] = { "cycle_started", "cycle_done", "cycle_aborted", "door_opened", "door_closed", "fault", "fault_cleared", "power_restored", "button_pressed", "config_applied", "secret_rotated", "boot" };
    for (int i = 0; i < mj::len(d, arr); i++) {
      int e = mj::at(d, arr, i);
      char id[48] = "", type[32] = "", at[40] = ""; long seq = 0;
      bool ok = mj::getStr(d, e, "event_id", id, sizeof id) && strlen(id) == 36 && mj::getNum(d, e, "seq", &seq) && mj::getStr(d, e, "type", type, sizeof type) && mj::getStr(d, e, "at", at, sizeof at) && at[10] == 'T';
      bool known = false;
      for (const char *t : TYPES) if (!strcmp(t, type)) known = true;
      if (!ok || !known) return error(400, "BAD_REQUEST", "event");
      bool seen = false;
      for (auto &s : events) if (s.compare(0, 36, id) == 0) seen = true;
      if (seen) dup++; else { acc++; events.push_back(std::string(id) + ":" + type + ":" + std::to_string(seq) + ":" + roleName); }
      if (seq > lastSeq) lastSeq = seq;
    }
    return reply(200, "{\"accepted\":" + std::to_string(acc) + ",\"duplicates\":" + std::to_string(dup) + ",\"last_seq\":" + std::to_string(lastSeq) + "}");
  }
  if (path == "/payments" && r.method == "POST") {
    std::string prog = bodyStr("program_id"), ref = bodyStr("client_ref");
    if (!hasBody || prog.empty() || ref.size() != 36) return error(400, "BAD_REQUEST", "body");
    for (auto &p : pays) if (p.ref == ref) return reply(200, payJson(p));
    const Prog *pr = nullptr;
    for (auto &x : progs[role]) if (x.id == prog) pr = &x;
    if (!pr || !pr->active) return error(422, "PROGRAM_NOT_AVAILABLE", "program");
    for (auto &p : pays) if (p.role == role && p.status == "pending") return error(409, "MACHINE_RESERVED", "Mesin sedang menunggu pembayaran lain");   // as the real backend (payment/service.ts)
    for (auto &c : cmds) if (c.role == role && (c.status == "started" || c.status == "delivered" || c.status == "pending") && c.expiresAt > now()) return error(409, "MACHINE_BUSY", "busy");
    Pay p; p.id = newId("pay"); p.ref = ref; p.programId = prog; p.status = "pending"; p.role = role; p.amount = pr->price; p.expiresAt = now() + 300; p.paidAt = 0;
    p.qr = !qrOverride.empty() ? qrOverride : "00020101021226590013ID.CO.EXAMPLE.WWW0118" + std::string(40, '9') + "5204581253033605405" + std::to_string(pr->price) + "5802ID5909KIOSUJI6007BANDUNG6304ABCD";
    pays.push_back(p);
    return reply(201, payJson(pays.back()));
  }
  if (path.compare(0, 10, "/payments/") == 0 && r.method == "GET") {
    Pay *p = pay(path.substr(10));
    if (!p || p->role != role) return error(404, "NOT_FOUND", "payment");
    if (p->status == "pending" && p->expiresAt <= now()) p->status = "expired";
    return reply(200, payJson(*p));
  }
  if (path.compare(0, 10, "/payments/") == 0 && path.size() > 17 && path.compare(path.size() - 7, 7, "/cancel") == 0 && r.method == "POST") {
    Pay *p = pay(path.substr(10, path.size() - 17));
    if (!p || p->role != role) return error(404, "NOT_FOUND", "payment");
    if (p->status != "pending") return error(409, "INVALID_STATE", "not pending");
    p->status = "cancelled";
    return reply(200, payJson(*p));
  }
  return error(404, "NOT_FOUND", "route");
}

// ---------------------------------------------------------------- the fake connection to it
struct Conn : mh::Transport {
  int opens = 0, requests = 0;
  bool staleNext = false;                   // the next request on an open connection finds it dead (a kept-alive socket the server or a NAT dropped)
  bool isUp = false, failOpen = false, closeAfterReply = false, chunkedReplies = false, closing = false;
  size_t maxRecv = 100000;                  // a reply arrives in pieces of at most this many bytes
  std::string in, out;
  size_t outPos = 0;

  bool open(const char *, uint16_t, bool, uint32_t) override {
    if (failOpen || !g_link) { FAKE_MS += 3000; return false; }
    isUp = true; closing = false; in.clear(); out.clear(); outPos = 0; opens++;
    FAKE_MS += 40;                              // a handshake takes a moment
    return true;
  }
  bool isOpen() override { return isUp; }
  void close() override { isUp = false; in.clear(); out.clear(); outPos = 0; }
  uint32_t now() override { return FAKE_MS; }
  int send(const uint8_t *b, size_t n) override {
    if (!isUp) return -1;
    if (staleNext) { staleNext = false; isUp = false; return -1; }
    in.append((const char *)b, n);
    size_t he = in.find("\r\n\r\n");
    if (he == std::string::npos) return (int)n;
    Req r;
    size_t le = in.find("\r\n");
    std::string first = in.substr(0, le);
    size_t s1 = first.find(' '), s2 = first.find(' ', s1 + 1);
    r.method = first.substr(0, s1); r.path = first.substr(s1 + 1, s2 - s1 - 1);
    size_t pos = le + 2;
    while (pos < he) {
      size_t e = in.find("\r\n", pos);
      std::string line = in.substr(pos, e - pos);
      size_t c = line.find(':');
      if (c != std::string::npos) {
        std::string k = line.substr(0, c), v = line.substr(c + 1);
        for (auto &ch : k) ch = (char)tolower(ch);
        while (!v.empty() && v[0] == ' ') v.erase(0, 1);
        r.h[k] = v;
      }
      pos = e + 2;
    }
    size_t want = r.h.count("content-length") ? (size_t)atol(r.h["content-length"].c_str()) : 0;
    if (in.size() < he + 4 + want) return (int)n;                      // the body is still coming
    r.body = in.substr(he + 4, want);
    in.clear();
    requests++;
    std::string rep = backend.handle(r);
    if (rep.empty()) return (int)n;                                    // swallowed: the kiosk gets no answer
    if (chunkedReplies) {                                              // same reply as a chunked body, cut in odd pieces
      size_t hb = rep.find("\r\n\r\n");
      std::string head = rep.substr(0, hb), body = rep.substr(hb + 4);
      size_t cl = head.find("Content-Length:");
      if (cl != std::string::npos) { size_t e = head.find("\r\n", cl); head.replace(cl, e == std::string::npos ? std::string::npos : e - cl, "Transfer-Encoding: chunked"); }
      std::string cb;
      for (size_t i = 0; i < body.size(); i += 37) { size_t k = body.size() - i < 37 ? body.size() - i : 37; char sz[16]; snprintf(sz, sizeof sz, "%zx\r\n", k); cb += sz + body.substr(i, k) + "\r\n"; }
      rep = head + "\r\n\r\n" + cb + "0\r\n\r\n";
    }
    if (closeAfterReply) { size_t hb = rep.find("\r\n\r\n"); rep.insert(hb, "\r\nConnection: close"); }
    out += rep;
    if (closeAfterReply) closing = true;
    return (int)n;
  }
  int recv(uint8_t *b, size_t max, uint32_t waitMs) override {
    if (!isUp) return -1;
    if (outPos < out.size()) {
      size_t k = out.size() - outPos;
      if (k > max) k = max;
      if (k > maxRecv) k = maxRecv;
      memcpy(b, out.data() + outPos, k);
      outPos += k;
      return (int)k;
    }
    if (closing) { isUp = false; return -1; }
    FAKE_MS += waitMs;                                                    // nothing came: the time passes
    return 0;
  }
};
inline Conn conn;

}  // namespace fake

// ---------------------------------------------------------------- the machine the client runs on
namespace mp {
uint32_t millis() { return FAKE_MS; }
uint32_t epoch() { return fake::g_epochBase + FAKE_MS / 1000; }
uint32_t random32() { fake::g_rng ^= fake::g_rng << 13; fake::g_rng ^= fake::g_rng >> 17; fake::g_rng ^= fake::g_rng << 5; return fake::g_rng; }
bool linkUp() { return fake::g_link; }
bool memoryOk() { return fake::g_memory; }
mh::Transport &transport() { return fake::conn; }
void log(const char *fmt, ...) {
  char b[200];
  va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
  fake::g_logLines.push_back(b);
  if (fake::g_verbose) printf("    [log] %s\n", b);
}
uint32_t load(const char *k, uint32_t def) { auto it = fake::g_store.find(k); return it == fake::g_store.end() ? def : it->second; }
void save(const char *k, uint32_t v) { fake::g_store[k] = v; }
bool loadStr(const char *k, char *out, size_t n) { auto it = fake::g_strStore.find(k); if (it == fake::g_strStore.end() || !n) { if (n) out[0] = 0; return false; } snprintf(out, n, "%s", it->second.c_str()); return true; }
void saveStr(const char *k, const char *v) { if (v && *v) fake::g_strStore[k] = v; else fake::g_strStore.erase(k); }
void heap(uint32_t *f, uint32_t *b) { *f = 100000; *b = 40000; }
void lock() {}
void unlock() {}
}  // namespace mp
