// Pause / resume of a running cycle. The machine's play button is pressed first; only then does the cycle clock freeze or run on.
// While paused the start time follows "now", so the elapsed and remaining time stay what they were (also what the NVS save stores).
#pragma once
#include <stdint.h>

namespace jpause {

constexpr uint32_t UNSET = 0xFFFFFFFFu;

struct State {
  bool want = false;        // asked for (button or backend)
  bool paused = false;      // the machine's button has been pressed for it
  uint32_t at = UNSET;      // elapsed ms the clock is frozen at
};

// Call on every tick of a running cycle. press(): press play/pause, false = not possible now (tried again next tick).
// Returns true when the state changed (to be saved).
template <class Press>
bool tick(State &s, uint32_t now, uint32_t &startMs, Press press) {
  bool changed = false;
  if (s.want != s.paused && press()) { s.paused = s.want; s.at = UNSET; changed = true; }
  if (s.paused) {
    if (s.at == UNSET) s.at = now - startMs;
    startMs = now - s.at;
  }
  return changed;
}

}  // namespace jpause
