// Host tests of the network task's decisions (esp32-kiosk/src/mapi_policy.h).
//   c++ -std=c++14 -I esp32-kiosk/src tests/policy_test.cpp -o /tmp/policy_test && /tmp/policy_test
#include <stdio.h>
#include "mapi_policy.h"

static int checks = 0, fails = 0;
#define CHECK(cond, what) do { checks++; if (!(cond)) { fails++; printf("  FAIL: %s  (line %d)\n", what, __LINE__); } } while (0)

int main() {
  // memory: judged by the free heap AND the largest block
  CHECK(mapiHeapOk(58000, 24500), "idle with Wi-Fi up (free 58 KB, block 24.5 KB) may open TLS (the old 60 KB limit refused this)");
  CHECK(mapiHeapOk(MAPI_HEAP_MIN_FREE, MAPI_HEAP_MIN_BLOCK), "exactly at the limits");
  CHECK(!mapiHeapOk(MAPI_HEAP_MIN_FREE - 1, 40000), "free heap one byte short");
  CHECK(!mapiHeapOk(90000, MAPI_HEAP_MIN_BLOCK - 1), "plenty free but fragmented: largest block too small");
  CHECK(!mapiHeapOk(44800, 24500), "the lowest free heap seen with TLS open (44.8 KB) is below the limit: not a time to open a second session");

  // stall: the signed difference
  CHECK(mapiStallMs(1000, 0) == 0, "no call: 0");
  CHECK(mapiStallMs(5000, 4000) == 1000, "1 s into a call");
  CHECK(mapiStallMs(4000, 4001) == 0, "the other core's stamp 1 ms ahead is 0, not 49 days (the false restart)");
  CHECK(mapiStallMs(4000, 4000) == 0, "same millisecond");
  CHECK(mapiStallMs(100, 0xFFFFFF00u) == 356, "across the 49-day wrap of millis()");
  CHECK(mapiStallMs(0xFFFFFFF0u, 0xFFFFFFF1u) == 0, "ahead by 1 ms at the wrap");

  // stall: what to do
  CHECK(mapiStallDecide(0) == MSA_NONE && mapiStallDecide(MAPI_STALL_RESTART_MS - 1) == MSA_NONE, "a slow call is left alone");
  CHECK(mapiStallDecide(MAPI_STALL_RESTART_MS) == MSA_RESTART_WORKER, "a hung call: replace the task only");
  CHECK(MAPI_STALL_RESTART_MS > MAPI_CONNECT_MS + 2000 && MAPI_STALL_RESTART_MS > 2 * 250, "the stall limit is longer than a normal connect and receive slice");

  // the whole kiosk restarts only as a last resort and never while something is at stake
  MapiRebootInput in = { MAPI_REBOOT_AFTER_RESTARTS, false, false, 3600000UL, 0 };
  CHECK(mapiRebootAllowed(in), "idle, many useless replacements, long uptime: allowed");
  in.restartsInARow = MAPI_REBOOT_AFTER_RESTARTS - 1; CHECK(!mapiRebootAllowed(in), "not enough replacements yet");
  in.restartsInARow = 200; in.cycleRunning = true; CHECK(!mapiRebootAllowed(in), "never during a cycle");
  in.cycleRunning = false; in.paymentOpen = true; CHECK(!mapiRebootAllowed(in), "never during a payment");
  in.paymentOpen = false; in.uptimeMs = 60000; CHECK(!mapiRebootAllowed(in), "not within 10 minutes of boot (no restart loop)");
  in.uptimeMs = 3600000UL; in.lastRebootAskMs = in.uptimeMs - 1000; CHECK(!mapiRebootAllowed(in), "not twice within 10 minutes");
  in.lastRebootAskMs = in.uptimeMs - MAPI_REBOOT_MIN_GAP_MS; CHECK(mapiRebootAllowed(in), "after the gap: allowed again");

  // retry on a fresh connection
  CHECK(mapiRetryFresh(0, true, 0), "a reused connection that fails at once: try a new one");
  CHECK(!mapiRetryFresh(0, true, 1), "only once");
  CHECK(!mapiRetryFresh(0, false, 0), "a new connection that fails is a real failure");
  CHECK(!mapiRetryFresh(500, true, 0) && !mapiRetryFresh(200, true, 0), "an answer is never repeated");

  // 409
  CHECK(mapiConflictKind("MACHINE_RESERVED") == MC_RESERVED && mapiConflictKind("MACHINE_BUSY") == MC_BUSY, "the two conflicts");
  CHECK(mapiConflictKind("INVALID_STATE") == MC_OTHER && mapiConflictKind("") == MC_OTHER && mapiConflictKind(NULL) == MC_OTHER, "others");
  CHECK(mapiCancelStaleAndRetry(MC_RESERVED, true, false), "reserved and an id of ours is known: cancel it and create again");
  CHECK(!mapiCancelStaleAndRetry(MC_RESERVED, false, false), "no id known: nothing to cancel");
  CHECK(!mapiCancelStaleAndRetry(MC_RESERVED, true, true), "only once");
  CHECK(!mapiCancelStaleAndRetry(MC_BUSY, true, false), "a machine that is running is not ours to cancel");

  printf("policy_test: %d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
