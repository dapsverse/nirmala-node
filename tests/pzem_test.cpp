// Host test of esp32-kiosk/src/pzem_cycle.h (power aggregates, event JSON, end-of-cycle decision).
//   c++ -std=c++14 -Wall -Wextra -I esp32-kiosk/src tests/pzem_test.cpp -o /tmp/pzem_test && /tmp/pzem_test
#include <cstdio>
#include <cstring>
#include "pzem_cycle.h"
using namespace pzem;

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define CHECK_STR(a, b) do { checks++; if (strcmp((a), (b))) { fails++; printf("FAIL line %d: \"%s\" != \"%s\"\n", __LINE__, (a), (b)); } } while (0)

int main() {
  // ---- freshness
  CHECK(fresh(true, 1000, 100, 2000, 5000));
  CHECK(!fresh(false, 1000, 100, 2000, 5000));            // meter does not answer
  CHECK(!fresh(true, 0, 100, 2000, 5000));                // never received
  CHECK(!fresh(true, 1000, 100, 6001, 5000));             // too old
  CHECK(fresh(true, 1000, 100, 6000, 5000));              // exactly the limit
  CHECK(!fresh(true, 3000, 100, 2000, 5000));             // time stamp "in the future" (wrap) = stale, never fresh
  CHECK(!fresh(true, 1000, PZEM_MAX_DW + 1, 2000, 5000)); // absurd value
  CHECK(fresh(true, 4294967000u, 100, 200, 5000));        // millis() wrapped between reading and now: 496 ms old

  // ---- aggregates: empty is safe
  Agg a;
  reset(a, 0);
  char buf[160];
  CHECK(avgDw(a) == 0);
  CHECK(!endFrag(buf, sizeof buf, a, 10));
  // samples
  CHECK(add(a, { 1000, 4500, 100 }, 10));
  CHECK(!add(a, { 1000, 4500, 100 }, 10));                // same reading again: not counted twice
  CHECK(!add(a, { 1000, 4500, 100 }, 0));                 // no time stamp: ignored
  CHECK(add(a, { 3000, 13000, 101 }, 20));
  CHECK(add(a, { 500, 2000, 103 }, 30));
  CHECK(a.n == 3 && a.peakDw == 3000 && a.lastDw == 500 && avgDw(a) == 1500 && a.whAcc == 3);
  CHECK(endFrag(buf, sizeof buf, a, 2700));
  CHECK_STR(buf, "\"avg_w\":150.0,\"peak_w\":300.0,\"end_w\":50.0,\"wh_used\":3,\"samples\":3,\"run_s\":2700");
  // meter counter reset in the middle
  CHECK(add(a, { 500, 2000, 1 }, 40));
  CHECK(a.whAcc == 4);
  // not active: nothing recorded
  Agg b = {};
  CHECK(!add(b, { 100, 1, 1 }, 5));
  // big sums do not overflow
  Agg c; reset(c, 0);
  for (uint32_t i = 1; i <= 100000; i++) add(c, { PZEM_MAX_DW, 1, 0 }, i);
  CHECK(c.n == 100000 && avgDw(c) == PZEM_MAX_DW);

  // ---- JSON
  Sample s = { 1234, 567, 12 };
  CHECK(startFrag(buf, sizeof buf, s));
  CHECK_STR(buf, "\"w\":123.4,\"ma\":567,\"wh\":12");
  char d[112] = "{\"program_id\":\"quick\",\"minutes\":45}";
  CHECK(appendFrag(d, sizeof d, buf));
  CHECK_STR(d, "{\"program_id\":\"quick\",\"minutes\":45,\"w\":123.4,\"ma\":567,\"wh\":12}");
  char e[8] = "{}";
  CHECK(appendFrag(e, sizeof e, "\"a\":1"));
  CHECK_STR(e, "{\"a\":1}");
  char tiny[16] = "{\"minutes\":45}";
  CHECK(!appendFrag(tiny, sizeof tiny, buf));              // does not fit: unchanged
  CHECK_STR(tiny, "{\"minutes\":45}");
  char bad[16] = "";
  CHECK(!appendFrag(bad, sizeof bad, buf));
  // worst case sizes fit the event's data field (112 bytes in machine_api.cpp)
  Agg w; reset(w, 0);
  add(w, { PZEM_MAX_DW, 4294967295u, 4294967295u }, 1);
  w.n = 99999; w.whAcc = 99999999;
  char big[112] = "{\"minutes\":480}";
  CHECK(endFrag(buf, sizeof buf, w, 28800));
  CHECK(appendFrag(big, sizeof big, buf));
  printf("worst case cycle_done data (%zu bytes): %s\n", strlen(big), big);
  CHECK(strlen(big) < 112);

  // ---- end-of-cycle decision (8.0 W = 80 dw, 3 min = 180000 ms, min run 10 min = 600000 ms)
  const uint32_t IDLE = 80, MS = 180000, MIN = 600000;
  Idle i; idleReset(i);
  CHECK(idleDwDefault() == 80);
  // low power from t=700 s on, run time is past the minimum: decides after 3 minutes
  CHECK(!endDecision(i, true, 20, 700000, 700000, IDLE, MS, MIN));
  CHECK(!endDecision(i, true, 20, 800000, 800000, IDLE, MS, MIN));
  CHECK(!endDecision(i, true, 20, 879999, 879999, IDLE, MS, MIN));
  CHECK(endDecision(i, true, 20, 880000, 880000, IDLE, MS, MIN));
  // a spike resets the count
  idleReset(i);
  endDecision(i, true, 20, 700000, 700000, IDLE, MS, MIN);
  CHECK(!endDecision(i, true, 500, 800000, 800000, IDLE, MS, MIN));
  CHECK(!endDecision(i, true, 20, 900000, 900000, IDLE, MS, MIN));
  CHECK(!endDecision(i, true, 20, 1079999, 1079999, IDLE, MS, MIN));
  CHECK(endDecision(i, true, 20, 1080000, 1080000, IDLE, MS, MIN));
  // exactly at the threshold is NOT idle
  idleReset(i);
  CHECK(!endDecision(i, true, 80, 700000, 700000, IDLE, MS, MIN));
  CHECK(!endDecision(i, true, 80, 900000, 900000, IDLE, MS, MIN));
  // a stale/invalid tick resets the count: fall back to the timer
  idleReset(i);
  endDecision(i, true, 20, 700000, 700000, IDLE, MS, MIN);
  CHECK(!endDecision(i, false, 0, 800000, 800000, IDLE, MS, MIN));
  CHECK(!endDecision(i, true, 20, 900000, 900000, IDLE, MS, MIN));
  CHECK(!endDecision(i, true, 20, 1079999, 1079999, IDLE, MS, MIN));
  CHECK(endDecision(i, true, 20, 1080000, 1080000, IDLE, MS, MIN));
  // never before the minimum run time, even after a long low period; decides as soon as the minimum has passed
  idleReset(i);
  CHECK(!endDecision(i, true, 20, 100000, 100000, IDLE, MS, MIN));
  CHECK(!endDecision(i, true, 20, 500000, 500000, IDLE, MS, MIN));
  CHECK(!endDecision(i, true, 20, 599999, 599999, IDLE, MS, MIN));
  CHECK(endDecision(i, true, 20, 600000, 600000, IDLE, MS, MIN));
  // millis() wrap-around inside the low period
  idleReset(i);
  CHECK(!endDecision(i, true, 20, 700000, 4294867296u, IDLE, MS, MIN));
  CHECK(endDecision(i, true, 20, 880000, 4294867296u + 180000u, IDLE, MS, MIN));
  // zero length thresholds do not divide or loop
  idleReset(i);
  CHECK(endDecision(i, true, 0, 0, 5, 80, 0, 0));

  printf("pzem_test: %d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
