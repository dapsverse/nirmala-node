#include <assert.h>
#include <stdio.h>
#include "../esp32-kiosk/src/job_pause.h"

int main() {
  jpause::State s;
  uint32_t start = 1000;
  int presses = 0;
  auto ok = [&] { presses++; return true; };
  auto busy = [] { return false; };

  s.want = true;
  assert(!jpause::tick(s, 6000, start, busy) && !s.paused && start == 1000);   // the press could not be made: still running
  assert(jpause::tick(s, 11000, start, ok) && s.paused);                       // 10 s had passed
  jpause::tick(s, 70000, start, ok);
  assert(70000 - start == 10000 && presses == 1);                              // frozen, and not pressed again
  s.want = false;
  assert(jpause::tick(s, 71000, start, ok) && !s.paused && presses == 2);
  assert(75000 - start == 15000);                                              // runs on from 10 s
  puts("pause_test: ok");
}
