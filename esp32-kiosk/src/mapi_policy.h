#pragma once
/*
 * The decisions behind the network task's robustness, as pure functions (no Arduino, no FreeRTOS) so the host tests can run them:
 *   - may a TLS connection be opened with this much heap?
 *   - how long a stall of one network call is (safe against the two cores reading the clock a millisecond apart)
 *   - what to do about a stalled call: wait, restart the network task only, or (last resort) restart the kiosk
 *   - which failures are worth one more try on a fresh connection
 *   - what to do when the backend answers 409 to "create payment"
 * See esp32-kiosk/README.md ("Robustness of the payment path").
 */
#include <stdint.h>
#include <string.h>

// ---- memory. A TLS session needs about 45 KB of heap, and its record buffers need LARGE BLOCKS: the total free heap alone says little
// once the heap is fragmented. Measured on a kiosk with Wi-Fi up: free 58-61 KB, lowest free 44.8 KB (TLS open), largest block 24.5 KB.
#define MAPI_HEAP_MIN_FREE   46000UL     // was 60000: with Wi-Fi up the idle heap hovers at 58-61 KB, so a closed connection could hardly be reopened
#define MAPI_HEAP_MIN_BLOCK  20000UL
inline bool mapiHeapOk(uint32_t freeBytes, uint32_t largestBlock) { return freeBytes >= MAPI_HEAP_MIN_FREE && largestBlock >= MAPI_HEAP_MIN_BLOCK; }

// ---- time limits of one network call
#define MAPI_CONNECT_MS      8000UL      // TCP connect + TLS handshake
#define MAPI_REPLY_MS        10000UL     // from the request sent until the whole reply is read
#define MAPI_STALL_RESTART_MS 20000UL    // ONE call (connect, send or a 250 ms receive slice) inside the library for this long: it is hung
#define MAPI_REBOOT_AFTER_RESTARTS 5     // the network task restarted this many times in a row without one good request: the kiosk may restart (if idle)
#define MAPI_REBOOT_MIN_GAP_MS 600000UL  // and at most once per 10 minutes of uptime

// Milliseconds the call has been running. start = the worker's millis() when the call began (0 = none), now = the reader's millis().
// The worker is on the other core: its stamp can be one millisecond AHEAD of the reader's clock, and an unsigned difference then reads
// as ~49 days (a false "no return for a minute" restart); the signed difference reads as 0.
inline uint32_t mapiStallMs(uint32_t now, uint32_t start) {
  if (!start) return 0;
  int32_t d = (int32_t)(now - start);
  return d > 0 ? (uint32_t)d : 0;
}

enum MapiStallAction : uint8_t { MSA_NONE = 0, MSA_RESTART_WORKER };
inline MapiStallAction mapiStallDecide(uint32_t stalledMs) { return stalledMs >= MAPI_STALL_RESTART_MS ? MSA_RESTART_WORKER : MSA_NONE; }

struct MapiRebootInput {
  uint8_t restartsInARow;      // network task restarts since the last good request
  bool cycleRunning;           // a wash or dry cycle is running
  bool paymentOpen;            // a payment is being created or waits to be paid (it is lost with a restart)
  uint32_t uptimeMs, lastRebootAskMs;   // lastRebootAskMs = 0: never
};
// The whole kiosk may restart only when the network task cannot be brought back AND nothing is at stake.
inline bool mapiRebootAllowed(const MapiRebootInput &in) {
  if (in.restartsInARow < MAPI_REBOOT_AFTER_RESTARTS) return false;
  if (in.cycleRunning || in.paymentOpen) return false;
  if (in.uptimeMs < MAPI_REBOOT_MIN_GAP_MS) return false;
  if (in.lastRebootAskMs && (uint32_t)(in.uptimeMs - in.lastRebootAskMs) < MAPI_REBOOT_MIN_GAP_MS) return false;
  return true;
}

// ---- retry on a fresh connection. A kept-alive TLS connection that the server (or a NAT) dropped fails on its first use: no reason to report an
// error, the request is sent again on a new connection (once). Only when the failure happened on a REUSED connection.
inline bool mapiRetryFresh(int status, bool wasReused, int attempt) { return status == 0 && wasReused && attempt == 0; }

// ---- "create payment" answered 409
enum MapiConflict : uint8_t { MC_OTHER = 0, MC_RESERVED, MC_BUSY };
inline MapiConflict mapiConflictKind(const char *errorCode) {
  if (!errorCode) return MC_OTHER;
  if (!strcmp(errorCode, "MACHINE_RESERVED")) return MC_RESERVED;
  if (!strcmp(errorCode, "MACHINE_BUSY")) return MC_BUSY;
  return MC_OTHER;
}
// MACHINE_RESERVED = "a payment of this machine is still pending" (the kiosk restarted and lost it). If this kiosk saved the id of the payment it
// left behind, it cancels that one and creates again (once).
inline bool mapiCancelStaleAndRetry(MapiConflict k, bool haveStaleId, bool alreadyRetried) { return k == MC_RESERVED && haveStaleId && !alreadyRetried; }
