#pragma once
/*
 * End of a washer cycle by its door lock sensor. Portable code, tested by tests/lock_test.cpp.
 * The cycle counts as over only after the lock was seen ON and is then OFF, each without a break for LOCK_HOLD_MS.
 * A sensor that is not wired, never turns on or is not reported leaves the program timer in charge.
 */
#include <stdint.h>

#ifndef LOCK_HOLD_MS
#define LOCK_HOLD_MS 10000UL
#endif

namespace cyclock {
struct State { int8_t last = -1; uint32_t since = 0; bool armed = false; };

// in: 1 locked, 0 open, -1 unknown. Returns true when the machine has stopped.
inline bool stopped(State &s, int8_t in, uint32_t now) {
  if (in != s.last) { s.last = in; s.since = now; }
  if (in < 0 || now - s.since < LOCK_HOLD_MS) return false;
  if (in) { s.armed = true; return false; }
  return s.armed;
}
}  // namespace cyclock
