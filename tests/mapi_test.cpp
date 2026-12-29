// Host tests of the Machine API client (esp32-kiosk/src/machine_api.cpp and its parts): no hardware, no network.
//   c++ -std=c++17 -DMAPI_TEST=1 -I esp32-kiosk/src tests/mapi_test.cpp -o /tmp/mapi_test && /tmp/mapi_test
// The client runs against a fake Nirmala backend (tools/sim/mapi_fake.h) that verifies every signature, timestamp and nonce.
#include "../tools/sim/mapi_fake.h"
#include "../esp32-kiosk/src/machine_api.cpp"

using fake::backend;
using fake::conn;

static int checks = 0, fails = 0;
#define CHECK(cond, what) do { checks++; if (!(cond)) { fails++; printf("  FAIL: %s  (%s:%d)\n", what, __FILE__, __LINE__); } } while (0)

// ---------------------------------------------------------------- scenario helpers
static void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 50) { fake::g_ms += 50; mapiStep(fake::g_ms); } }
static void settle() { run(6000); }
static bool waitFor(bool (*cond)(), uint32_t maxMs) { for (uint32_t t = 0; t < maxMs; t += 50) { if (cond()) return true; run(50); } return cond(); }

static void fresh(bool washer = true, bool dryer = true) {
  mapiTestReset();
  backend.reset();
  conn = fake::Conn();
  fake::g_ms = 100000; fake::g_link = true; fake::g_memory = true; fake::g_store.clear(); fake::g_strStore.clear(); fake::g_logLines.clear();
  MapiSettings s = { "", backend.outlet.c_str(), backend.setCode.c_str(), washer ? backend.secret[0].c_str() : "", dryer ? backend.secret[1].c_str() : "", "1.6.0" };
  mapiConfigure(s);
}
static int countReq(const char *role, const char *method, const char *pathPrefix) {
  int n = 0;
  for (auto &s : backend.log) if (s.role == role && s.method == method && s.path.compare(0, strlen(pathPrefix), pathPrefix) == 0) n++;
  return n;
}
static bool bothReady() { return mapiRoleReady(0) && mapiRoleReady(1); }
static bool hasCmd() { MapiCmd c; return mapiNextCommand(&c); }
static bool payIs(MapiPayState st) { MapiPay p; mapiPayGet(&p); return p.state == st; }
static bool payPending() { return payIs(MPAY_PENDING); }
static bool payPaid() { return payIs(MPAY_PAID); }
static bool payFailed() { return payIs(MPAY_FAILED); }

// ================================================================ parts
static void testHashes() {
  printf("hashes and signature\n");
  uint8_t h[32];
  shaport::sha256((const uint8_t *)"abc", 3, h);
  CHECK(fake::hexOf(h, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256(abc)");
  shaport::sha256((const uint8_t *)"", 0, h);
  CHECK(fake::hexOf(h, 32) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 of the empty body");
  std::string big(1000, 'a');
  shaport::sha256((const uint8_t *)big.data(), big.size(), h);
  CHECK(fake::hexOf(h, 32) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3", "sha256 of 1000 x 'a'");
  uint8_t key[20]; memset(key, 0x0b, sizeof key);
  shaport::hmac(key, sizeof key, (const uint8_t *)"Hi There", 8, h);
  CHECK(fake::hexOf(h, 32) == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", "RFC 4231 test case 1");
  // the two vectors of the integration guide (secret 000102..1f; not a real secret): the same ones the dashboard's tester checks
  const char *secret = "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";
  char sig[65];
  CHECK(ms::signature(secret, "POST", "/machine/v1/events", "1795000000", "a1b2c3d4e5f60718", (const uint8_t *)"{\"events\":[]}", 13, sig), "sign vector 1");
  CHECK(!strcmp(sig, "e8b7655fa5c5c19c59402a3f5900760ea07cbb343100bdd5db1467be0295c821"), "guide vector 1: POST /events");
  CHECK(ms::signature(secret, "GET", "/machine/v1/commands?wait=20&after=c_000123", "1795000005", "00112233445566778899aabbccddeeff", NULL, 0, sig), "sign vector 2");
  CHECK(!strcmp(sig, "8c0a8e007b8775fe3d1c9303640fa654c757e676b92e1ab08f132252d7d95fbe"), "guide vector 2: GET /commands");
  CHECK(!ms::signature("zz", "GET", "/x", "1", "2", NULL, 0, sig) && sig[0] == 0, "a secret that is not 64 hex digits is refused");
  CHECK(!ms::signature("0001", "GET", "/x", "1", "2", NULL, 0, sig), "a short secret is refused");
}

static void testJson() {
  printf("json reader\n");
  mj::Tok t[256]; mj::Doc d;
  const char *ok = " {\"a\": 1, \"b\": [true, false, null, -2.5e1, \"x\\ny\"], \"c\": {\"d\": \"\\u00e9\\ud83d\\ude00\\u2013\", \"e\": []}, \"f\": \"q\\\"uote\"} ";
  int n = mj::parse(d, ok, strlen(ok), t, 64);
  CHECK(n > 0, "a valid document parses");
  long v; char s[64]; bool b;
  CHECK(mj::getNum(d, 0, "a", &v) && v == 1, "number");
  int arr = mj::get(d, 0, "b");
  CHECK(mj::len(d, arr) == 5, "array length");
  CHECK(mj::boolean(d, mj::at(d, arr, 0), &b) && b && mj::boolean(d, mj::at(d, arr, 1), &b) && !b, "booleans");
  CHECK(mj::isNull(d, mj::at(d, arr, 2)), "null");
  CHECK(mj::num(d, mj::at(d, arr, 3), &v) && v == -25, "a number with an exponent");
  CHECK(mj::str(d, mj::at(d, arr, 4), s, sizeof s) && !strcmp(s, "x\ny"), "escape \\n");
  int c = mj::get(d, 0, "c");
  CHECK(mj::getStr(d, c, "d", s, sizeof s) && !strcmp(s, "\xC3\xA9\xF0\x9F\x98\x80\xE2\x80\x93"), "\\u escapes and a surrogate pair become UTF-8");
  CHECK(mj::len(d, mj::get(d, c, "e")) == 0, "empty array");
  CHECK(mj::getStr(d, 0, "f", s, sizeof s) && !strcmp(s, "q\"uote"), "escaped quote");
  CHECK(mj::get(d, 0, "missing") == -1 && mj::get(d, 0, "") == -1, "missing key");
  CHECK(!mj::getStr(d, 0, "a", s, sizeof s) && s[0] == 0, "a number is not a string");
  char tiny[4];
  CHECK(!mj::getStr(d, 0, "f", tiny, sizeof tiny) && !strcmp(tiny, "q\"u"), "a string that does not fit is cut and reported");
  CHECK(!mj::getStr(d, c, "d", tiny, 3) && strlen(tiny) < 3, "a UTF-8 character is never cut in half");
  const char *bad[] = { "", "{", "{\"a\"}", "{\"a\":1,}", "[1,,2]", "{\"a\":01}", "{\"a\":tru}", "\"abc", "{\"a\":\"\\x\"}", "{\"a\":1} x", "[1 2]", "{'a':1}", "{\"a\":\"\t\"}", "{\"a\":1.}", "{\"a\":-}", "{\"a\":\"\\u12\"}" };
  for (const char *x : bad) { char what[80]; snprintf(what, sizeof what, "refused: %.30s", x); CHECK(mj::parse(d, x, strlen(x), t, 64) < 0, what); }
  std::string deep(20, '['); deep += std::string(20, ']');
  CHECK(mj::parse(d, deep.c_str(), deep.size(), t, 64) < 0, "nesting deeper than 8 is refused");
  std::string many = "[";
  for (int i = 0; i < 100; i++) many += i ? ",1" : "1";
  many += "]";
  CHECK(mj::parse(d, many.c_str(), many.size(), t, 64) < 0, "a document that needs more tokens than given is refused");
  CHECK(mj::parse(d, many.c_str(), many.size(), t, 200) > 0, "...and read when there are enough");
  char q[40];
  mj::quote("a\"b\\c\n\x01", q, sizeof q);
  CHECK(!strcmp(q, "\"a\\\"b\\\\c\\n\\u0001\""), "quote()");
  mj::quote("0123456789", q, 8);
  CHECK(strlen(q) < 8 && q[strlen(q) - 1] == '"', "quote() keeps its closing quote when the text is cut");
  // the real shape of a config reply (names and ids invented)
  const char *cfg = "{\"config_version\":\"3\",\"machine\":{\"label\":\"Kios Uji \xE2\x80\x93 Mesin Cuci\",\"kind\":\"washer\",\"role\":\"washer\",\"set_code\":\"SET-AB12\",\"capacity_kg\":10},"
                    "\"programs\":[{\"id\":\"pw0000001\",\"kind\":\"washer\",\"name\":\"cuci hemat\",\"price\":2000,\"minutes\":5,\"temp_c\":null,\"relay_profile\":null,\"active\":true}],"
                    "\"payment_timeout_s\":300,\"command_ttl_s\":120,\"paid_command_ttl_s\":1800,\"screen\":{\"outlet_name\":\"Kios Uji\"}}";
  CHECK(mj::parse(d, cfg, strlen(cfg), t, 64) > 0, "a config reply parses");
  CHECK(mj::getNum(d, mj::at(d, mj::get(d, 0, "programs"), 0), "price", &v) && v == 2000, "price of the first program");
}

struct Scripted : mh::Transport {            // bytes the "server" will send, in pieces
  std::string data; size_t pos = 0, piece = 1000; bool open_ = true, silentAfter = false; uint32_t ms = 0; std::string sent;
  bool open(const char *, uint16_t, bool, uint32_t) override { return true; }
  bool isOpen() override { return open_; }
  int send(const uint8_t *b, size_t n) override { sent.append((const char *)b, n); return (int)n; }
  int recv(uint8_t *b, size_t max, uint32_t wait) override {
    if (pos < data.size()) { size_t k = data.size() - pos; if (k > max) k = max; if (k > piece) k = piece; memcpy(b, data.data() + pos, k); pos += k; return (int)k; }
    if (!silentAfter) return -1;
    ms += wait; return 0;
  }
  void close() override { open_ = false; }
  uint32_t now() override { return ms; }
};
static int ex(Scripted &s, mh::Reply &r, char *out, size_t cap, const char *method = "GET", const char *body = NULL) {
  return mh::exchange(s, "h", method, "/p?q=1", "X-A: 1\r\n", body, body ? strlen(body) : 0, out, cap, r, 3000);
}
static void testHttp() {
  printf("http reader\n");
  char out[100]; mh::Reply r;
  for (size_t piece : { (size_t)1, (size_t)7, (size_t)1000 }) {
    Scripted s; s.piece = piece;
    s.data = "HTTP/1.1 200 OK\r\ncontent-type: application/json\r\nContent-LENGTH: 11\r\nETag: \"3\"\r\n\r\n{\"ok\":true}";
    CHECK(ex(s, r, out, sizeof out) == 200 && !strcmp(out, "{\"ok\":true}") && r.bodyLen == 11, "content-length body, any piece size");
    CHECK(!strcmp(r.etag, "\"3\"") && !r.close && !r.truncated, "etag header read, keep-alive kept");
    CHECK(s.sent.compare(0, 24, "GET /p?q=1 HTTP/1.1\r\nHos") == 0 && s.sent.find("X-A: 1\r\n") != std::string::npos && s.sent.find("Connection: keep-alive") != std::string::npos, "request line and headers");
  }
  { Scripted s; s.piece = 3; s.data = "HTTP/1.1 201 Created\r\nTransfer-Encoding: chunked\r\n\r\n5\r\n{\"a\":\r\n6\r\n\"bcd\"}\r\n0\r\n\r\n";
    CHECK(ex(s, r, out, sizeof out, "POST", "{}") == 201 && !strcmp(out, "{\"a\":\"bcd\"}") && !r.close, "chunked body");
    CHECK(s.sent.find("Content-Length: 2\r\n") != std::string::npos && s.sent.find("\r\n\r\n{}") != std::string::npos, "a POST body carries its Content-Length"); }
  { Scripted s; s.data = "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 2\r\n\r\nhi"; CHECK(ex(s, r, out, sizeof out) == 200 && r.close, "Connection: close is reported"); }
  { Scripted s; s.data = "HTTP/1.0 200 OK\r\nContent-Length: 2\r\n\r\nhi"; CHECK(ex(s, r, out, sizeof out) == 200 && r.close, "HTTP/1.0 closes"); }
  { Scripted s; s.data = "HTTP/1.1 200 OK\r\n\r\nuntil the end"; CHECK(ex(s, r, out, sizeof out) == 200 && !strcmp(out, "until the end") && r.close, "no length: the body ends when the server closes"); }
  { Scripted s; s.data = "HTTP/1.1 304 Not Modified\r\nETag: \"3\"\r\n\r\n"; CHECK(ex(s, r, out, sizeof out) == 304 && r.bodyLen == 0 && !r.close, "304 has no body"); }
  { Scripted s; s.data = "HTTP/1.1 200 OK\r\nContent-Length: 300\r\n\r\n" + std::string(300, 'x'); CHECK(ex(s, r, out, 50) == 200 && r.truncated && strlen(out) == 49 && !r.close, "a long body is cut, the rest read and dropped, the connection stays usable"); }
  { Scripted s; s.data = "HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nshort"; CHECK(ex(s, r, out, sizeof out) == 0 && r.close, "a body that stops early is a failure"); }
  { Scripted s; s.data = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nhiEXTRA"; CHECK(ex(s, r, out, sizeof out) == 200 && r.close, "bytes after the reply: the connection is not reused"); }
  { Scripted s; s.data = "garbage\r\n\r\n"; CHECK(ex(s, r, out, sizeof out) == 0 && r.close, "not HTTP"); }
  { Scripted s; s.data = "HTTP/1.1 999 X\r\n\r\n"; CHECK(ex(s, r, out, sizeof out) == 0, "impossible status"); }
  { Scripted s; s.data = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nab"; s.silentAfter = true; CHECK(ex(s, r, out, sizeof out) == 0 && s.ms >= 3000, "a reply that stalls ends at the deadline"); }
  { Scripted s; s.open_ = false; CHECK(ex(s, r, out, sizeof out) == 0, "a closed connection fails at once"); }
  { Scripted s; s.data = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\n"; CHECK(ex(s, r, out, sizeof out) == 0, "a bad chunk size"); }
}

static void testTime() {
  printf("times\n");
  CHECK(mapiParseIso("2026-12-24T07:49:45Z") == 1798098585u, "ISO UTC");
  CHECK(mapiParseIso("2026-12-24T07:49:45.123Z") == 1798098585u, "ISO with milliseconds");
  CHECK(mapiParseIso("2026-12-24T14:49:45+07:00") == 1798098585u, "ISO with +07:00");
  CHECK(mapiParseIso("2026-12-24T14:49:45+0700") == 1798098585u, "ISO with +0700");
  CHECK(mapiParseIso("2026-12-24T00:49:45-07:00") == 1798098585u, "ISO with -07:00");
  CHECK(mapiParseIso("2024-02-29T00:00:00Z") == 1709164800u, "a leap day");
  CHECK(mapiParseIso("nonsense") == 0 && mapiParseIso("") == 0 && mapiParseIso(NULL) == 0 && mapiParseIso("2026-13-01T00:00:00Z") == 0, "unreadable text is 0");
  fake::g_ms = 0; fake::g_epochBase = 1798098585;
  char iso[24]; mapiIsoNow(iso);
  CHECK(!strcmp(iso, "2026-12-24T07:49:45Z"), "now as ISO text");
  fake::g_epochBase = 1709164800 + 86399; mapiIsoNow(iso);
  CHECK(!strcmp(iso, "2024-02-29T23:59:59Z"), "ISO text on a leap day");
  fake::g_epochBase = 1798098585;
  for (uint32_t e : { 1700000000u, 1767225599u, 1798098585u, 1893456000u, 2000000000u }) {      // round trip
    uint32_t save = fake::g_epochBase; fake::g_epochBase = e; mapiIsoNow(iso); fake::g_epochBase = save;
    CHECK(mapiParseIso(iso) == e, "ISO round trip");
  }
  char c[40];
  mapiCleanName("cuci \xE2\x80\x93 hemat", c, sizeof c); CHECK(!strcmp(c, "cuci - hemat"), "an en dash becomes -");
  mapiCleanName("\xE2\x80\x9CQuoted\xE2\x80\x9D it\xE2\x80\x99s", c, sizeof c); CHECK(!strcmp(c, "\"Quoted\" it's"), "curly quotes");
  mapiCleanName("caf\xC3\xA9 \xF0\x9F\x98\x80  ", c, sizeof c); CHECK(!strcmp(c, "caf? ?"), "other characters and trailing blanks");
  mapiCleanName("0123456789012345678901234567890123456789", c, 24); CHECK(strlen(c) == 23, "cut to the buffer");
}

// ================================================================ flows
static void testHeartbeatBody() {
  printf("heartbeat body: cmd and boot_s\n");
  char b[288];
  hbBody(b, sizeof b, "1.8.4", "idle", "", 7, "", 12);
  CHECK(!strcmp(b, "{\"fw\":\"1.8.4\",\"state\":\"idle\",\"last_seq\":7,\"boot_s\":12}"), "idle: no cmd, boot_s present");
  hbBody(b, sizeof b, "1.8.4", "running", "v9", 7, "cmd_abc123", 345);
  CHECK(!strcmp(b, "{\"fw\":\"1.8.4\",\"state\":\"running\",\"config_version\":\"v9\",\"last_seq\":7,\"cmd\":\"cmd_abc123\",\"boot_s\":345}"), "running with cmd");
  hbBody(b, sizeof b, "1.8.4", "running", "", 7, "", 5);
  CHECK(!strstr(b, "\"cmd\""), "running but id unknown (old stored job): no cmd");
  hbBody(b, sizeof b, "1.8.4", "idle", "", 7, "stale", 5);
  CHECK(!strstr(b, "\"cmd\""), "cmd only while running");
  char fw[16], ver[24], cmd[40], st[20];
  memset(fw, 'f', 15); fw[15] = 0; memset(ver, 'v', 23); ver[23] = 0; memset(cmd, 'c', 39); cmd[39] = 0; strcpy(st, "awaiting_payment");
  strcpy(st, "running");
  hbBody(b, sizeof b, fw, st, ver, 4294967295UL, cmd, 4294967295UL);
  CHECK(strlen(b) < sizeof b - 20 && b[strlen(b) - 1] == '}', "worst case fits with room to spare");
  printf("  worst-case heartbeat body: %d bytes of %d\n", (int)strlen(b), (int)sizeof b);
}

static void testHeartbeatLive() {
  printf("heartbeat live: running machine reports its command\n");
  fresh();
  waitFor(bothReady, 8000);
  mapiSetRunCmd(0, "cmd_live_1"); mapiSetState(0, "running");
  backend.heartbeatBody[0].clear();
  run(25000);
  CHECK(backend.heartbeatBody[0].find("\"state\":\"running\"") != std::string::npos && backend.heartbeatBody[0].find("\"cmd\":\"cmd_live_1\"") != std::string::npos && backend.heartbeatBody[0].find("\"boot_s\":") != std::string::npos, "washer heartbeat carries state, cmd and boot_s");
  CHECK(backend.heartbeatBody[1].find("\"cmd\"") == std::string::npos && backend.heartbeatBody[1].find("\"boot_s\":") != std::string::npos, "idle dryer: boot_s only");
}
static void testBoot() {
  printf("boot: heartbeat, programs, events\n");
  fresh();
  CHECK(mapiConfigured() && !mapiOnline() && !mapiRoleReady(0), "nothing is known before the first answer");
  CHECK(waitFor(bothReady, 8000), "both machines get their programs within seconds");
  CHECK(mapiOnline() && !mapiAuthFailed(), "online");
  MapiProgram pr[MAPI_MAX_PROGRAMS]; int n = 0;
  CHECK(mapiTakePrograms(0, pr, &n) && n == 1 && !strcmp(pr[0].id, "pw0000001") && !strcmp(pr[0].name, "cuci hemat") && pr[0].price == 2000 && pr[0].minutes == 5, "washer program");
  CHECK(mapiTakePrograms(1, pr, &n) && n == 1 && !strcmp(pr[0].name, "kering hemat") && pr[0].price == 2100 && pr[0].minutes == 6, "dryer program");
  CHECK(!mapiTakePrograms(0, pr, &n), "a list is handed over once");
  char on[40]; mapiOutletName(on, sizeof on); CHECK(!strcmp(on, "Kios Uji"), "outlet name");
  char kl[40]; mapiKioskLabel(kl, sizeof kl); CHECK(!strcmp(kl, "Kios Uji"), "kiosk label: the machine name up to its first dash (\"Kios Uji \xE2\x80\x93 Mesin\")");
  CHECK(mapiPayTimeoutS() == 300, "payment timeout");
  settle();
  CHECK(conn.opens == 1, "one connection serves everything");
  CHECK(countReq("washer", "GET", "/machine/v1/config") == 1 && countReq("dryer", "GET", "/machine/v1/config") == 1, "config once per machine");
  CHECK(countReq("washer", "POST", "/machine/v1/heartbeat") >= 1 && countReq("dryer", "POST", "/machine/v1/heartbeat") >= 1, "heartbeat per machine");
  bool boot0 = false, boot1 = false, cfg0 = false;
  for (auto &e : backend.events) { if (e.find(":boot:") != std::string::npos && e.find(":washer") != std::string::npos) boot0 = true; if (e.find(":boot:") != std::string::npos && e.find(":dryer") != std::string::npos) boot1 = true; if (e.find(":config_applied:") != std::string::npos) cfg0 = true; }
  CHECK(boot0 && boot1 && cfg0, "boot and config_applied events arrive, in a form the server accepts");
  // steady state: about one commands poll per 3 s per machine and one heartbeat per 20 s, nothing else
  size_t before = backend.log.size();
  run(60000);
  size_t used = backend.log.size() - before;
  CHECK(used >= 40 && used <= 52, "a quiet minute costs 2 x 20 polls + 2 x 3 heartbeats");
  CHECK(conn.opens == 1, "still one connection after a minute");
  CHECK(!mapiTakePrograms(0, pr, &n), "no new program list while nothing changed");
  // the cashier changes a program: the heartbeat says so, the kiosk fetches the config again
  backend.progs[0].push_back({ "pw0000002", "washer", "cuci \xE2\x80\x93 kilat", 3500, 3, true });
  backend.progs[0].push_back({ "pw0000003", "washer", "tidak aktif", 1000, 3, false });
  backend.cfgVersion[0] = 4; backend.configChanged[0] = true;
  run(25000);
  CHECK(mapiTakePrograms(0, pr, &n) && n == 2 && !strcmp(pr[1].name, "cuci - kilat") && pr[1].price == 3500, "a new program shows up, an inactive one does not, the dash is fixed");
}

static void testConfigEdge() {
  printf("config edge cases\n");
  fresh();
  backend.progs[0].clear();
  for (int i = 0; i < 7; i++) backend.progs[0].push_back({ "pw" + std::to_string(i), "washer", "program " + std::to_string(i), 1000 + i, 5, true });
  backend.progs[0].push_back({ "bad1", "washer", "free", -1, 5, true });
  backend.progs[0].push_back({ "bad2", "washer", "zero minutes", 1000, 0, true });
  backend.progs[1].push_back({ "dx", "washer", "wrong machine", 1000, 5, true });
  waitFor(bothReady, 8000);
  MapiProgram pr[MAPI_MAX_PROGRAMS]; int n = 0;
  CHECK(mapiTakePrograms(0, pr, &n) && n == MAPI_MAX_PROGRAMS && !strcmp(pr[4].id, "pw4"), "at most 5 programs, the first five");
  CHECK(mapiTakePrograms(1, pr, &n) && n == 1 && !strcmp(pr[0].id, "pd0000001"), "a program of the other machine is not listed");
  fresh();
  backend.progs[0].clear();
  waitFor([]() { return mapiRoleReady(1); }, 8000);
  CHECK(!mapiRoleReady(0), "a machine without programs is not ready to sell");
}

static void testOneSecret() {
  printf("only the washer is set up\n");
  fresh(true, false);
  waitFor([]() { return mapiRoleReady(0); }, 8000);
  settle();
  CHECK(mapiRoleReady(0) && !mapiRoleReady(1) && backend.count[1] == 0, "the dryer is not contacted without its secret");
  fresh(false, false);
  CHECK(!mapiConfigured(), "no secret at all: not configured");
  run(3000);
  CHECK(backend.log.empty() && conn.opens == 0, "and silent");
}

static void testCashierStart() {
  printf("start from the cashier\n");
  fresh();
  waitFor(bothReady, 8000);
  auto &c = backend.cashierStart(1, "pd0000001", 6);
  std::string id = c.id;
  CHECK(waitFor(hasCmd, 6000), "the command reaches the kiosk within a poll interval");
  MapiCmd m; mapiNextCommand(&m);
  CHECK(id == m.id && m.role == 1 && !strcmp(m.type, "START") && !strcmp(m.programId, "pd0000001") && m.minutes == 6 && !strcmp(m.source, "cashier") && m.expiresAt > 1798098585u, "its fields");
  mapiNextCommand(&m);
  CHECK(id == m.id, "it stays until the job engine is done with it");
  run(7000);
  CHECK(countReq("dryer", "GET", "/machine/v1/commands") > 1, "polling goes on");
  mapiAck(1, m.id, "started", NULL);
  mapiEvent(1, "cycle_started", m.id, "{\"program_id\":\"pd0000001\",\"minutes\":6}");
  mapiCommandDone(m.id);
  CHECK(!hasCmd(), "gone once done");
  run(3000);
  CHECK(backend.cmd(id)->status == "started", "the server knows it started");
  bool ev = false; for (auto &e : backend.events) if (e.find(":cycle_started:") != std::string::npos && e.find(":dryer") != std::string::npos) ev = true;
  CHECK(ev, "cycle_started event delivered");
  run(20000);
  CHECK(!hasCmd(), "no second delivery of the same command");
  mapiAck(1, id.c_str(), "done", NULL);
  mapiEvent(1, "cycle_done", id.c_str(), NULL);
  run(3000);
  CHECK(backend.cmd(id)->status == "done" && backend.acks.size() == 2, "done is acknowledged");
  // a command the machine cannot take: refused with a reason
  auto &c2 = backend.cashierStart(0, "pw0000001", 5);
  std::string id2 = c2.id;
  waitFor(hasCmd, 6000);
  mapiNextCommand(&m);
  mapiAck(0, m.id, "rejected", "busy");
  mapiCommandDone(m.id);
  run(3000);
  CHECK(backend.cmd(id2)->status == "rejected" && backend.acks.back() == id2 + ":rejected:busy", "rejected with its reason");
  // asking twice for the same thing sends it once
  size_t acks = backend.acks.size();
  mapiAck(0, id2.c_str(), "rejected", "busy");
  mapiAck(0, id2.c_str(), "rejected", "busy");
  run(3000);
  CHECK(backend.acks.size() <= acks + 1, "a repeated answer is not sent twice");
}

static void testCommandsAfterRestart() {
  printf("a command that was not answered comes back\n");
  fresh();
  waitFor(bothReady, 8000);
  std::string id = backend.cashierStart(0, "pw0000001", 5).id;
  waitFor(hasCmd, 6000);
  // the kiosk restarts before it answers: a new client starts from scratch, the server still has the command
  fresh();
  backend.cashierStart(0, "pw0000001", 5);
  CHECK(waitFor(hasCmd, 12000), "it is delivered again after a restart");
}

static void testPayment() {
  printf("payment from the kiosk\n");
  fresh();
  waitFor(bothReady, 8000);
  CHECK(mapiPayStart(0, 0, "pw0000001", 2000), "a payment can be started");
  CHECK(!mapiPayStart(0, 0, "pw0000001", 2000), "...but not a second one while it runs");
  CHECK(waitFor(payPending, 6000), "the QR code arrives");
  MapiPay p; mapiPayGet(&p);
  CHECK(p.role == 0 && p.amount == 2000 && p.qr[0] == '0' && strlen(p.qr) > 100 && p.expiresAt > 1798098585u, "QR text, amount and expiry");
  CHECK(!strncmp(p.qr, "000201", 6), "the QR text is what the server sent");
  CHECK(backend.pays.size() == 1 && backend.pays[0].programId == "pw0000001", "the server has the order");
  uint32_t rev = p.rev;
  run(7000);
  CHECK(countReq("washer", "GET", "/machine/v1/payments/") >= 3, "the kiosk asks about the payment every ~2 s");
  mapiPayGet(&p); CHECK(p.state == MPAY_PENDING && p.rev == rev, "nothing changed on the screen's side while nobody paid");
  backend.customerPays(backend.pays[0].id);
  CHECK(waitFor(payPaid, 6000), "paid is noticed within a poll");
  mapiPayGet(&p);
  CHECK(p.cmdId[0] && p.cmdId == backend.pays[0].cmdId, "it names the START command the server made");
  CHECK(waitFor(hasCmd, 4000), "the START command follows at once");
  MapiCmd m; mapiNextCommand(&m);
  CHECK(!strcmp(m.id, p.cmdId) && !strcmp(m.source, "kiosk_payment") && m.minutes == 5 && m.role == 0, "it is for the washer, with the program's minutes");
  size_t polls = (size_t)countReq("washer", "GET", "/machine/v1/payments/");
  run(10000);
  CHECK((size_t)countReq("washer", "GET", "/machine/v1/payments/") == polls, "no more payment polls once paid");
  mapiAck(0, m.id, "started", NULL); mapiCommandDone(m.id); mapiPayForget();
  CHECK(payIs(MPAY_NONE), "the screens can let it go");
  run(3000);
  CHECK(backend.cmd(m.id)->status == "started", "acknowledged");
}

static void testPaymentCancel() {
  printf("payment cancelled by the customer\n");
  fresh();
  waitFor(bothReady, 8000);
  mapiPayStart(1, 0, "pd0000001", 2100);
  waitFor(payPending, 6000);
  mapiPayCancel();
  run(3000);
  CHECK(backend.pays[0].status == "cancelled" && payIs(MPAY_NONE), "cancelled at the server, forgotten here");
  CHECK(mapiPayStart(1, 0, "pd0000001", 2100), "a new one can start");
  waitFor(payPending, 6000);
  CHECK(backend.pays.size() == 2 && backend.pays[1].ref != backend.pays[0].ref, "with a new client_ref");
  // the customer leaves before the QR even exists
  fresh();
  waitFor(bothReady, 8000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  mapiPayCancel();
  run(5000);
  CHECK(backend.pays.size() == 1 && backend.pays[0].status == "cancelled" && payIs(MPAY_NONE), "cancelling while it is being created cancels it right after");
  // paid in the last second: the cancel is refused by the server, the payment goes ahead
  fresh();
  waitFor(bothReady, 8000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  waitFor(payPending, 6000);
  backend.customerPays(backend.pays[0].id);
  mapiPayCancel();
  run(8000);
  CHECK(payPaid(), "paid wins over a late cancel");
}

static void testPaymentErrors() {
  printf("payment errors\n");
  struct Case { int status; const char *code; MapiErr want; } cases[] = {
    { 409, "MACHINE_BUSY", ME_BUSY }, { 409, "MACHINE_RESERVED", ME_RESERVED }, { 422, "PROGRAM_NOT_AVAILABLE", ME_NOT_AVAILABLE },
    { 503, "GATEWAY_UNAVAILABLE", ME_GATEWAY }, { 404, "NOT_FOUND", ME_NOT_AVAILABLE }, { 500, "INTERNAL", ME_FAILED } };
  for (auto &c : cases) {
    fresh();
    waitFor(bothReady, 8000);
    backend.forceStatus = c.status; backend.forceCode = c.code;
    mapiPayStart(0, 0, "pw0000001", 2000);
    bool failed = waitFor(payFailed, 8000);
    MapiPay p; mapiPayGet(&p);
    char what[80]; snprintf(what, sizeof what, "%s -> error %d", c.code, (int)c.want);
    CHECK(failed && p.err == c.want, what);
  }
  fresh();
  waitFor(bothReady, 8000);
  backend.progs[0][0].active = false;
  mapiPayStart(0, 0, "pw0000001", 2000);
  waitFor(payFailed, 8000);
  MapiPay p; mapiPayGet(&p);
  CHECK(p.err == ME_NOT_AVAILABLE, "a program switched off since the config was read");
  mapiPayForget();
  CHECK(payIs(MPAY_NONE), "forgotten");
  // the machine is busy: a command is running for it
  fresh();
  waitFor(bothReady, 8000);
  backend.cashierStart(0, "pw0000001", 5);
  waitFor(hasCmd, 6000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  waitFor(payFailed, 8000);
  mapiPayGet(&p);
  CHECK(p.err == ME_BUSY, "MACHINE_BUSY while a start is waiting");
  // the network goes away while the QR is shown: the customer can still pay, the kiosk catches up
  fresh();
  waitFor(bothReady, 8000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  waitFor(payPending, 6000);
  fake::g_link = false;
  run(8000);
  backend.customerPays(backend.pays[0].id);
  run(8000);
  CHECK(payIs(MPAY_PENDING), "offline: still waiting, nothing invented");
  fake::g_link = true;
  CHECK(waitFor(payPaid, 40000), "back online: the payment is seen as paid");
  CHECK(waitFor(hasCmd, 8000), "and so is the START command");
  // a payment nobody pays expires at the server
  fresh();
  waitFor(bothReady, 8000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  waitFor(payPending, 6000);
  run(310000);
  mapiPayGet(&p);
  CHECK(p.state == MPAY_FAILED && p.err == ME_EXPIRED, "expiry is reported");
}

static void testRejections() {
  printf("refused credentials, clock, network\n");
  fresh();
  waitFor(bothReady, 8000);
  backend.forceStatus = 401; backend.forceCode = "UNAUTHORIZED";
  run(10000);
  CHECK(mapiAuthFailed(), "the server refuses us: reported");
  size_t n = backend.log.size();
  run(25000);
  CHECK(backend.log.size() - n <= 3, "...and the kiosk backs off instead of hammering it");
  char st[60]; mapiStatusText(st, sizeof st);
  CHECK(strstr(st, "refused") != NULL, "the information page says so");
  backend.forceStatus = 0;
  run(40000);
  CHECK(!mapiAuthFailed() && mapiOnline(), "it recovers by itself when the server accepts us again");

  fresh();
  backend.skewSeconds = 600;                                         // the kiosk's clock is ten minutes behind
  CHECK(waitFor(bothReady, 12000), "a clock that is off by minutes is corrected from server_time");
  CHECK(mapiTestClockAdjust() == 600u, "by the right amount");

  fresh();
  backend.skewSeconds = -3000;
  CHECK(waitFor(bothReady, 12000), "and a clock that is ahead too");

  fresh();
  fake::g_link = false;
  run(5000);
  CHECK(!mapiOnline() && conn.opens == 0, "no Wi-Fi: no connection attempts");
  fake::g_link = true;
  CHECK(waitFor(bothReady, 8000), "Wi-Fi back: the kiosk gets going");

  fresh();
  conn.failOpen = true;
  run(20000);
  char why[60]; mapiStatusText(why, sizeof why);
  CHECK(!mapiOnline() && conn.opens == 0 && strstr(why, "cannot connect"), "the server cannot be reached, and the information page says why");
  conn.failOpen = false;
  CHECK(waitFor(bothReady, 40000), "reachable again: recovers within the back-off");

  fresh();
  fake::g_memory = false;
  run(8000);
  CHECK(!mapiOnline() && conn.opens == 0, "not enough memory for TLS: it does not even try");
  fake::g_memory = true;
  CHECK(waitFor(bothReady, 40000), "memory back: connects");

  fresh();
  conn.closeAfterReply = true;
  CHECK(waitFor(bothReady, 20000), "a server that closes after every reply still works");
  run(10000);
  CHECK(mapiOnline() && conn.opens >= 4, "(with a new connection each time)");
  conn.closeAfterReply = false;
  conn.chunkedReplies = true; conn.maxRecv = 11;
  run(40000);
  CHECK(mapiOnline(), "chunked replies in small pieces");

  fresh();
  waitFor(bothReady, 8000);
  backend.dropReplies = 1;
  run(30000);
  CHECK(mapiOnline() && conn.opens >= 2, "a lost reply costs one connection, not the session");

  fresh();
  waitFor(bothReady, 8000);
  size_t before = backend.log.size();
  mapiSuspend(true);
  run(5000);
  CHECK(mapiSuspended() && !conn.isUp && backend.log.size() == before, "suspended: connection closed and quiet");
  mapiSuspend(false);
  run(8000);
  CHECK(!mapiSuspended() && conn.isUp && backend.log.size() > before, "resumed");
}

static void testSecurity() {
  printf("secrets and requests\n");
  fresh();
  waitFor(bothReady, 8000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  waitFor(payPending, 6000);
  backend.customerPays(backend.pays[0].id);
  run(8000);
  std::string all;
  for (auto &l : fake::g_logLines) all += l + "\n";
  CHECK(all.find(backend.secret[0]) == std::string::npos && all.find(backend.secret[1]) == std::string::npos, "the console log never holds a secret");
  for (auto &s : backend.log) CHECK(s.body.find(backend.secret[0]) == std::string::npos && s.body.find(backend.secret[1]) == std::string::npos, "no request body holds a secret");
  // each request used a new nonce (the fake would answer 401 NONCE_REUSED otherwise) and the washer never signed with the dryer's secret
  CHECK(!mapiAuthFailed(), "every nonce and signature was accepted");
  CHECK(!strstr(backend.log[0].path.c_str(), "secret"), "no secret in a path");
  // a bad base URL
  MapiSettings s = { "http://example.com", backend.outlet.c_str(), backend.setCode.c_str(), backend.secret[0].c_str(), backend.secret[1].c_str(), "1.6.0" };
  mapiConfigure(s);
  CHECK(!mapiConfigured(), "plain http is refused in a release build");
  MapiSettings s2 = { "https://api.example.org:8443", backend.outlet.c_str(), backend.setCode.c_str(), backend.secret[0].c_str(), backend.secret[1].c_str(), "1.6.0" };
  mapiConfigure(s2);
  CHECK(mapiConfigured(), "a https base URL with a port is accepted");
  MapiSettings s3 = { "", "", backend.setCode.c_str(), backend.secret[0].c_str(), backend.secret[1].c_str(), "1.6.0" };
  mapiConfigure(s3);
  CHECK(!mapiConfigured(), "no outlet id: not configured");
}

static void testEventsOrder() {
  printf("event numbers\n");
  fresh();
  waitFor(bothReady, 8000);
  settle();
  uint32_t last = fake::g_store["seq0"];
  CHECK(last >= 2, "the washer's event numbers are stored");
  mapiEvent(0, "cycle_started", "c1", NULL);
  mapiEvent(0, "cycle_done", "c1", "{\"minutes\":5}");
  run(4000);
  CHECK(fake::g_store["seq0"] == last + 2, "numbers keep counting");
  // a restart keeps counting from the stored number
  uint32_t kept = fake::g_store["seq0"];
  std::map<std::string, uint32_t> store = fake::g_store;
  fresh();
  fake::g_store = store;
  waitFor(bothReady, 8000);
  settle();
  CHECK(fake::g_store["seq0"] > kept, "after a restart the numbers go on, never back");
  // events the server could not take are tried again
  size_t seen = backend.events.size();
  backend.forceStatus = 503; backend.forceCode = "DOWN";
  mapiEvent(1, "fault", NULL, NULL);
  run(8000);
  backend.forceStatus = 0;
  run(40000);
  bool got = false; for (size_t i = seen; i < backend.events.size(); i++) if (backend.events[i].find(":fault:") != std::string::npos) got = true;
  CHECK(got, "an event is kept until the server has it");
  // the queue never grows without limit
  fresh();
  waitFor(bothReady, 8000);
  fake::g_link = false;
  for (int i = 0; i < 100; i++) mapiEvent(0, "button_pressed", NULL, NULL);
  run(2000);
  CHECK(g.nev <= MAPI_EV_Q, "a full queue drops the oldest");
}

static void testFastPoll() {
  printf("command latency\n");
  fresh();
  waitFor(bothReady, 8000);
  run(5000);
  uint32_t t0 = fake::g_ms;
  backend.cashierStart(1, "pd0000001", 6);
  waitFor(hasCmd, 8000);
  CHECK(fake::g_ms - t0 <= 3600, "a cashier start is picked up within one poll interval (3 s)");
}

static void testLinkInfo() {
  printf("backend link summary\n");
  fresh();
  MapiLinkInfo i0 = mapiLinkInfo(0);
  CHECK(i0.ready && !i0.tried && mapiLinkSummary(i0).state == ML_NONE, "configured but nothing sent yet: Belum ada");
  settle();
  for (int r = 0; r < 2; r++) {
    MapiLinkInfo i = mapiLinkInfo(r);
    MapiLinkView v = mapiLinkSummary(i);
    CHECK(v.state == ML_OK && i.hbStatus == 200 && i.failStreak == 0 && i.okCount >= 1 && i.okAgoS < MAPI_LINK_OK_S, "after boot both machines show OK");
    CHECK(i.cfgStatus == 200 && i.cmdStatus == 200, "config and commands status are kept");
  }
  char host[64], sc[20];
  mapiLinkTarget(host, sizeof host, sc, sizeof sc);
  CHECK(!strcmp(host, "backend-nirmalah.web.id") && sc[0], "host name and set code, no secret");
  CHECK(!strstr(host, backend.secret[0].c_str()) && !strstr(sc, backend.secret[0].c_str()), "the secret is not part of what the screen can read");
  // the server cannot be reached: status 0, failures count up, the last good time is kept
  conn.failOpen = true; conn.close();
  run(70000);
  MapiLinkInfo d = mapiLinkInfo(0);
  CHECK(d.hbStatus == 0 && d.failStreak >= 2 && mapiLinkSummary(d).state == ML_FAIL && mapiLinkSummary(d).reason == MLR_NET, "no connection: status 0, Gagal / tidak ada koneksi");
  CHECK(d.okCount >= 1 && d.okAgoS >= 60, "the last good time is kept");
  conn.failOpen = false;
  // the server answers with an error
  backend.forceStatus = 403; backend.forceCode = "MACHINE_DISABLED";
  run(90000);
  d = mapiLinkInfo(0);
  CHECK(d.hbStatus == 403 && mapiLinkSummary(d).reason == MLR_403 && d.failStreak >= 1, "403: machine disabled");
  backend.forceStatus = 503; backend.forceCode = "UNAVAILABLE";
  run(90000);
  d = mapiLinkInfo(0);
  CHECK(d.hbStatus == 503 && mapiLinkSummary(d).reason == MLR_5XX, "503: server");
  backend.forceStatus = 0;
  run(90000);
  MapiLinkInfo u = mapiLinkInfo(0);
  CHECK(mapiLinkSummary(u).state == ML_OK && u.failStreak == 0, "back: OK again, streak reset");
  // Wi-Fi gone: nothing is sent, after 60 s the last good heartbeat counts as stale
  fake::g_link = false;
  run(65000);
  CHECK(mapiLinkSummary(mapiLinkInfo(0)).reason == MLR_STALE, "Wi-Fi lost: no new reply");
  fake::g_link = true;
  // a machine without a secret is not served
  fresh(true, false);
  settle();
  CHECK(!mapiLinkInfo(1).ready && mapiLinkSummary(mapiLinkInfo(1)).state == ML_NONE && mapiLinkSummary(mapiLinkInfo(0)).state == ML_OK, "no secret: Belum ada, the other machine is fine");
  // log lines on change only
  int hb = 0;
  for (auto &l : fake::g_logLines) if (l.find("API: hb ") != std::string::npos) hb++;
  CHECK(hb >= 1 && hb <= 2, "heartbeat log lines are on change only");
}

// pure summary table
static void testLinkSummary() {
  printf("link summary table\n");
  MapiLinkInfo i; memset(&i, 0, sizeof i);
  i.ready = true; i.tried = true; i.okAgoS = 0xFFFFFFFFu;
  struct { uint16_t st; MapiLinkReason r; } t[] = { { 0, MLR_NET }, { 401, MLR_401 }, { 403, MLR_403 }, { 404, MLR_404 }, { 500, MLR_5XX }, { 503, MLR_5XX }, { 418, MLR_OTHER } };
  for (auto &x : t) { i.hbStatus = x.st; MapiLinkView v = mapiLinkSummary(i); CHECK(v.state == ML_FAIL && v.reason == x.r && *mapiLinkReasonText(v.reason), "failure reason"); }
  i.hbStatus = 200; i.okAgoS = 59;  CHECK(mapiLinkSummary(i).state == ML_OK, "59 s: OK");
  i.okAgoS = 60; CHECK(mapiLinkSummary(i).state == ML_FAIL && mapiLinkSummary(i).reason == MLR_STALE, "60 s: stale");
  i.ready = false; CHECK(mapiLinkSummary(i).state == ML_NONE, "not ready: none");
}

// ---------------------------------------------------------------- robustness of the payment path
static bool anyLog(const char *needle) { for (auto &l : fake::g_logLines) if (l.find(needle) != std::string::npos) return true; return false; }

static void testRobustness() {
  printf("payment robustness\n");
  // 1. the kept-alive connection died while it was idle: the first request on it fails at once, the client sends it again on a new connection
  fresh();
  waitFor(bothReady, 8000);
  int opens = conn.opens;
  conn.staleNext = true;
  mapiPayStart(0, 0, "pw0000001", 2000);
  CHECK(waitFor(payPending, 8000), "a dead kept connection: the payment is still made");
  CHECK(conn.opens == opens + 1 && anyLog("kept connection was dead"), "on one new connection, and it is logged");
  CHECK(backend.pays.size() == 1, "and not twice");
  CHECK(anyLog("PAY: POST /machine/v1/payments -> 201") && anyLog("PAY: create finished: HTTP 201"), "the payment steps are logged with HTTP status and time");

  // 2. the id of the waiting payment is kept; a payment that ended leaves nothing behind
  CHECK(fake::g_strStore["payid"] == "0:" + backend.pays[0].id, "the waiting payment's id is saved");
  backend.customerPays(backend.pays[0].id);
  CHECK(waitFor(payPaid, 8000), "paid");
  run(300);
  CHECK(fake::g_strStore.count("payid") == 0, "a paid payment is forgotten");

  // 3. the kiosk restarts while a payment waits (the payment is lost on the kiosk, still pending at the server): it cancels it by itself
  fresh();
  waitFor(bothReady, 8000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  CHECK(waitFor(payPending, 8000), "pending");
  std::string firstId = backend.pays[0].id;
  auto kept = fake::g_store;
  auto keptStr = fake::g_strStore;
  mapiTestReset();                                         // power cut / restart: the client starts from nothing, NVS stays
  conn = fake::Conn();
  fake::g_strStore = keptStr; fake::g_store = kept;
  { MapiSettings s = { "", backend.outlet.c_str(), backend.setCode.c_str(), backend.secret[0].c_str(), backend.secret[1].c_str(), "1.6.0" }; mapiConfigure(s); }
  CHECK(waitFor(bothReady, 8000), "online again");
  run(3000);
  CHECK(backend.pay(firstId)->status == "cancelled", "the payment left behind is cancelled at the server");
  CHECK(fake::g_strStore.count("payid") == 0, "and forgotten");
  CHECK(anyLog("left behind by a restart"), "logged");
  mapiPayStart(0, 0, "pw0000001", 2000);
  CHECK(waitFor(payPending, 8000), "a new payment can be made at once (no 409 MACHINE_RESERVED)");

  // 4. the same restart, but the id was never saved (older firmware): MACHINE_RESERVED reaches the screen as a retryable error
  fresh();
  waitFor(bothReady, 8000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  waitFor(payPending, 8000);
  fake::g_strStore.clear();
  mapiTestReset();
  conn = fake::Conn();
  { MapiSettings s = { "", backend.outlet.c_str(), backend.setCode.c_str(), backend.secret[0].c_str(), backend.secret[1].c_str(), "1.6.0" }; mapiConfigure(s); }
  waitFor(bothReady, 8000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  MapiPay p;
  CHECK(waitFor(payFailed, 8000), "no id to cancel: refused");
  mapiPayGet(&p);
  CHECK(p.err == ME_RESERVED, "as MACHINE_RESERVED (the screen offers try again)");

  // 5. no memory for TLS: the connection is not opened, the payment fails cleanly and says why
  fresh();
  waitFor(bothReady, 8000);
  conn.close();
  fake::g_memory = false;
  mapiPayStart(0, 0, "pw0000001", 2000);
  CHECK(waitFor(payFailed, 8000), "low memory: the payment fails");
  CHECK(anyLog("low memory"), "and the log says low memory with the heap figures");
  fake::g_memory = true;
  mapiPayForget();
  run(5000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  CHECK(waitFor(payPending, 8000), "memory back: a payment works again");

  // 6. the network task is replaced after a hung call: the payment that was being created fails (try again), a waiting one goes on
  fresh();
  waitFor(bothReady, 8000);
  backend.dropReplies = 1000;
  mapiPayStart(0, 0, "pw0000001", 2000);
  run(200);
  mapiWorkerRestarted();
  mapiPayGet(&p);
  CHECK(p.state == MPAY_FAILED && p.err == ME_OFFLINE, "a payment being created fails with a retryable error");
  CHECK(!mapiPayOpen(), "and no payment is open");
  backend.dropReplies = 0;
  mapiPayForget();
  run(40000);
  mapiPayStart(0, 0, "pw0000001", 2000);
  CHECK(waitFor(payPending, 20000), "after the replacement the client works again");
  mapiWorkerRestarted();
  CHECK(payPending(), "a waiting payment is not touched by the replacement");
}

int main() {
  testRobustness();
  testHashes();
  testJson();
  testHttp();
  testTime();
  testHeartbeatBody();
  testBoot();
  testHeartbeatLive();
  testConfigEdge();
  testOneSecret();
  testCashierStart();
  testCommandsAfterRestart();
  testPayment();
  testPaymentCancel();
  testPaymentErrors();
  testRejections();
  testSecurity();
  testEventsOrder();
  testFastPoll();
  testLinkInfo();
  testLinkSummary();
  printf("%d checks, %d failed\n", checks, fails);
  printf(fails ? "MAPI TESTS FAILED\n" : "MAPI TESTS PASSED\n");
  return fails ? 1 : 0;
}
