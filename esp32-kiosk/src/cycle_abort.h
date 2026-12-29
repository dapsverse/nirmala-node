#pragma once
/*
 * Ending a cycle early ("Akhiri siklus" on the kiosk, or a STOP command from the backend) and the stored form of a running cycle.
 * Pure logic with no hardware, so the host tests (tests/cycle_abort_test.cpp) run the very same code as the kiosk.
 *
 * What an abort does NOT do: it never presses a machine button and never touches the relay controller. The kiosk cannot know the state
 * of the machine (it may be off already, and a press on the power button would then switch it ON). It only ends the cycle on its own side.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace cabort {

enum Reason : uint8_t { R_MANUAL_LOCAL, R_BACKEND_STOP };
inline const char *reasonText(Reason r) { return r == R_BACKEND_STOP ? "backend_stop" : "manual_local"; }

// What a STOP command for one machine makes the kiosk do. A STOP for a machine that is not running, or one it has handled before (the server may deliver a command
// again), is answered "done" and changes nothing: a repeated STOP never ends a LATER cycle. A STOP past its expiry is refused, again without touching a cycle.
enum StopPlan : uint8_t { SP_ACK_ONLY, SP_ABORT, SP_REJECT_EXPIRED };
inline StopPlan stopPlan(bool running, bool seenBefore, bool expired) {
  if (seenBefore) return SP_ACK_ONLY;
  if (expired) return SP_REJECT_EXPIRED;
  return running ? SP_ABORT : SP_ACK_ONLY;
}

// What is stored of a running cycle: "2|seconds left|seconds in all|id of the START command|program name" (the name comes last).
// A machine without a running cycle stores "" - and an empty (or any other unreadable) text is never restored as a cycle.
inline void jobEncode(char *out, size_t cap, bool running, unsigned long left, unsigned long total, const char *id, const char *name) {
  if (running) snprintf(out, cap, "2|%lu|%lu|%s|%s", left, total, id, name);
  else if (cap) out[0] = 0;
}
inline bool jobParse(const char *s, unsigned long *left, unsigned long *total, char *id, size_t idCap, char *name, size_t nameCap) {
  char *e;
  if (strncmp(s, "2|", 2)) return false;
  s += 2;
  *left = strtoul(s, &e, 10);
  if (e == s || *e != '|') return false;
  s = e + 1;
  *total = strtoul(s, &e, 10);
  if (e == s || *e != '|') return false;
  s = e + 1;
  const char *bar = strchr(s, '|');
  if (!bar || (size_t)(bar - s) >= idCap) return false;
  memcpy(id, s, (size_t)(bar - s));
  id[bar - s] = 0;
  size_t n = strlen(bar + 1);
  if (n >= nameCap) n = nameCap - 1;
  memcpy(name, bar + 1, n);
  name[n] = 0;
  return true;
}
// The same checks the kiosk makes before it resumes a stored cycle.
inline bool jobRestorable(const char *s, unsigned long *left, unsigned long *total, char *id, size_t idCap, char *name, size_t nameCap) {
  return jobParse(s, left, total, id, idCap, name, nameCap) && *left != 0 && *left <= 8UL * 3600 && *total >= *left && *total <= 8UL * 3600;
}

}  // namespace cabort
