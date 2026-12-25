// Host test of esp32-kiosk/src/cycle_lock.h
#include <assert.h>
#include <stdio.h>
#include "cycle_lock.h"

int main() {
  cyclock::State s;
  for (uint32_t t = 0; t <= 60000; t += 1000) assert(!cyclock::stopped(s, 0, t));      // never locked: timer only
  assert(!cyclock::stopped(s, 1, 61000) && !cyclock::stopped(s, 0, 65000));            // a short blip does not arm
  assert(!cyclock::stopped(s, 0, 90000));
  assert(!cyclock::stopped(s, 1, 100000) && !cyclock::stopped(s, 1, 110000) && s.armed);
  assert(!cyclock::stopped(s, 0, 150000) && !cyclock::stopped(s, 0, 200000));          // off for under a minute: the machine carries on
  assert(!cyclock::stopped(s, 1, 200001));
  assert(!cyclock::stopped(s, 0, 200002) && !cyclock::stopped(s, 0, 209999));          // open, but not long enough
  assert(!cyclock::stopped(s, 1, 210000) && !cyclock::stopped(s, 0, 211000));          // flicker starts the wait again
  assert(!cyclock::stopped(s, -1, 230000) && !cyclock::stopped(s, 0, 231000));         // unknown breaks the run
  assert(!cyclock::stopped(s, 0, 350999));
  assert(cyclock::stopped(s, 0, 351000));                                              // off for two minutes
  puts("lock_test: ok");
}
