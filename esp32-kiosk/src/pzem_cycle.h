#pragma once
/*
 * Power figures of a running cycle: portable code (no Arduino), unit-tested on the host by tests/pzem_test.cpp.
 *   - Agg: running aggregates per machine (no per-sample arrays);
 *   - fresh(): the freshness rule for a meter reading;
 *   - startFrag / endFrag + appendFrag: the JSON fields of the Machine API events;
 *   - Idle + endDecision: the optional end-of-cycle detection (PZEM_END_DETECT).
 * Units as the meter reports them: deciwatts (0.1 W), milliamps, watt-hours. Every division is guarded.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "pzem_config.h"

namespace pzem {

struct Sample { uint32_t dw, ma, wh; };       // one valid reading

// Freshness rule: the meter answered ("live"), the kiosk received the answer at atMs (0 = never) at most maxAgeMs ago, and the value is possible.
// An old, dead, missing or absurd reading is simply "not fresh": nothing is recorded and no decision is based on it.
inline bool fresh(bool live, uint32_t atMs, uint32_t dw, uint32_t nowMs, uint32_t maxAgeMs) {
  return live && atMs != 0 && (uint32_t)(nowMs - atMs) <= maxAgeMs && dw <= PZEM_MAX_DW;
}

struct Agg {
  bool active;
  uint32_t n;                 // samples counted
  uint64_t sumDw;             // sum of the samples (deciwatts)
  uint32_t peakDw, lastDw, lastMa;
  uint32_t whLast, whAcc;     // meter's counter at the last sample; energy used since the first sample
  uint32_t lastAt;            // time stamp (kiosk clock) of the last sample counted: the same reading is never counted twice
  uint32_t startMs;
};
inline void reset(Agg &a, uint32_t nowMs) { memset(&a, 0, sizeof a); a.active = true; a.startMs = nowMs; }
// Count a reading received at atMs; false when it is the one counted already.
inline bool add(Agg &a, const Sample &s, uint32_t atMs) {
  if (!a.active || atMs == 0 || (a.n && atMs == a.lastAt)) return false;
  if (a.n) a.whAcc += s.wh >= a.whLast ? s.wh - a.whLast : s.wh;      // the meter's counter went down: it was reset, count from 0
  a.n++;
  a.sumDw += s.dw;
  if (s.dw > a.peakDw) a.peakDw = s.dw;
  a.lastDw = s.dw; a.lastMa = s.ma; a.whLast = s.wh; a.lastAt = atMs;
  return true;
}
inline uint32_t avgDw(const Agg &a) { return a.n ? (uint32_t)(a.sumDw / a.n) : 0; }      // guarded: no sample, no division

// "123.4" for 1234 deciwatts
inline int fmtDw(char *buf, size_t cap, uint32_t dw) { return snprintf(buf, cap, "%lu.%lu", (unsigned long)(dw / 10), (unsigned long)(dw % 10)); }

// Fields for cycle_started: "w":123.4,"ma":567,"wh":12  (false = nothing to report)
inline bool startFrag(char *buf, size_t cap, const Sample &s) {
  char w[16];
  fmtDw(w, sizeof w, s.dw);
  int n = snprintf(buf, cap, "\"w\":%s,\"ma\":%lu,\"wh\":%lu", w, (unsigned long)s.ma, (unsigned long)s.wh);
  return n > 0 && (size_t)n < cap;
}
// Fields for cycle_done / cycle_aborted: "avg_w":..,"peak_w":..,"end_w":..,"wh_used":..,"samples":..,"run_s":.. (false when no sample was taken)
inline bool endFrag(char *buf, size_t cap, const Agg &a, uint32_t runS) {
  if (!a.n) return false;
  char avg[16], peak[16], end[16];
  fmtDw(avg, sizeof avg, avgDw(a)); fmtDw(peak, sizeof peak, a.peakDw); fmtDw(end, sizeof end, a.lastDw);
  int n = snprintf(buf, cap, "\"avg_w\":%s,\"peak_w\":%s,\"end_w\":%s,\"wh_used\":%lu,\"samples\":%lu,\"run_s\":%lu",
                   avg, peak, end, (unsigned long)a.whAcc, (unsigned long)a.n, (unsigned long)runS);
  return n > 0 && (size_t)n < cap;
}
// Add fields to a JSON object text "{...}" held in buf (capacity cap). Unchanged (false) when it does not fit: the event goes out without power data.
inline bool appendFrag(char *buf, size_t cap, const char *frag) {
  size_t len = strlen(buf), fl = strlen(frag);
  if (!fl || len < 2 || buf[len - 1] != '}') return false;
  bool empty = buf[len - 2] == '{';
  if (len + fl + (empty ? 0 : 1) + 1 > cap) return false;
  size_t o = len - 1;
  if (!empty) buf[o++] = ',';
  memcpy(buf + o, frag, fl);
  o += fl;
  buf[o++] = '}';
  buf[o] = 0;
  return true;
}

// ---- end-of-cycle detection (only used when PZEM_END_DETECT is 1)
struct Idle { bool low; uint32_t lowSince; };
inline void idleReset(Idle &i) { i.low = false; i.lowSince = 0; }
// Call on every tick of a running cycle. valid = a fresh reading exists; dw = its power; runMs = time the cycle has run.
// true = the machine has stopped by itself: power under idleDw continuously for idleMs, and the cycle has run at least minRunMs.
// A tick without a fresh reading restarts the count (meter fault or stale data: the timer decides, silently).
inline bool endDecision(Idle &i, bool valid, uint32_t dw, uint32_t runMs, uint32_t nowMs, uint32_t idleDw, uint32_t idleMs, uint32_t minRunMs) {
  if (!valid || dw >= idleDw) { idleReset(i); return false; }
  if (!i.low) { i.low = true; i.lowSince = nowMs; }
  return runMs >= minRunMs && (uint32_t)(nowMs - i.lowSince) >= idleMs;
}
inline uint32_t idleDwDefault() { return (uint32_t)(PZEM_IDLE_W * 10.0 + 0.5); }

}  // namespace pzem
