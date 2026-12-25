// Host test of esp32-kiosk/src/cycle_abort.h: STOP planning, idempotence, and that a stored cycle that was ended is never resumed.
#include <stdio.h>
#include <string.h>
#include "cycle_abort.h"
using namespace cabort;

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// A tiny model of what the kiosk does with the NVS key of one machine and with the commands it has seen.
struct Model {
  bool running = false; unsigned long left = 0, total = 0; char id[40] = "", name[24] = ""; char nvs[96] = "";
  char seen[8][40] = {}; int nseen = 0; int acks_done = 0, acks_rej = 0, aborts = 0;
  void save() { jobEncode(nvs, sizeof nvs, running, left, total, id, name); }
  void start(const char *cmd, unsigned long mins) { running = true; total = left = mins * 60; strcpy(id, cmd); strcpy(name, "Reguler"); save(); }
  bool seenHas(const char *c) { for (int i = 0; i < nseen; i++) if (!strcmp(seen[i], c)) return true; return false; }
  void abort_() { running = false; id[0] = 0; save(); aborts++; }
  void stop(const char *cmd, bool expired) {                // the same decision as backendCommand()
    switch (stopPlan(running, seenHas(cmd), expired)) {
      case SP_REJECT_EXPIRED: acks_rej++; return;
      case SP_ABORT: abort_(); strcpy(seen[nseen++ % 8], cmd); break;
      default: break;
    }
    acks_done++;
  }
  bool restoredAfterReboot() { unsigned long l, t; char i[40], n[24]; return jobRestorable(nvs, &l, &t, i, sizeof i, n, sizeof n); }
};

int main() {
  // reasons
  CHECK(!strcmp(reasonText(R_MANUAL_LOCAL), "manual_local"));
  CHECK(!strcmp(reasonText(R_BACKEND_STOP), "backend_stop"));

  // stopPlan
  CHECK(stopPlan(true, false, false) == SP_ABORT);
  CHECK(stopPlan(false, false, false) == SP_ACK_ONLY);          // idle machine: done, no error
  CHECK(stopPlan(true, true, false) == SP_ACK_ONLY);            // delivered again: never ends a later cycle
  CHECK(stopPlan(true, false, true) == SP_REJECT_EXPIRED);
  CHECK(stopPlan(false, true, true) == SP_ACK_ONLY);

  // the stored form round-trips and is restorable while running
  { Model m; m.start("c1", 40); CHECK(!strcmp(m.nvs, "2|2400|2400|c1|Reguler")); CHECK(m.restoredAfterReboot());
    unsigned long l, t; char id[40], n[24]; CHECK(jobRestorable(m.nvs, &l, &t, id, sizeof id, n, sizeof n)); CHECK(l == 2400 && t == 2400 && !strcmp(id, "c1") && !strcmp(n, "Reguler")); }

  // an ended cycle stores "" and is NOT resumed after a restart
  { Model m; m.start("c1", 40); m.abort_(); CHECK(m.nvs[0] == 0); CHECK(!m.restoredAfterReboot()); }

  // STOP on a running machine: abort once, ack done, not restorable
  { Model m; m.start("c1", 40); m.stop("s1", false); CHECK(m.aborts == 1 && m.acks_done == 1 && !m.running && !m.restoredAfterReboot()); }

  // STOP twice (redelivered): the second does nothing, answers done again
  { Model m; m.start("c1", 40); m.stop("s1", false); m.stop("s1", false); CHECK(m.aborts == 1 && m.acks_done == 2); }

  // a redelivered STOP must not end a NEW cycle that began after it
  { Model m; m.start("c1", 40); m.stop("s1", false); m.start("c2", 30); m.stop("s1", false); CHECK(m.running && m.aborts == 1 && m.acks_done == 2 && m.restoredAfterReboot()); }

  // STOP for an idle machine: done, nothing aborted
  { Model m; m.stop("s2", false); CHECK(m.aborts == 0 && m.acks_done == 1 && m.acks_rej == 0); }

  // expired STOP: refused, the cycle keeps running
  { Model m; m.start("c1", 40); m.stop("s3", true); CHECK(m.running && m.acks_rej == 1 && m.acks_done == 0 && m.restoredAfterReboot()); }

  // unreadable or out-of-range stored values are never restored
  { unsigned long l, t; char id[40], n[24];
    CHECK(!jobRestorable("", &l, &t, id, sizeof id, n, sizeof n));
    CHECK(!jobRestorable("2|0|2400|c1|x", &l, &t, id, sizeof id, n, sizeof n));
    CHECK(!jobRestorable("2|90000|90000|c1|x", &l, &t, id, sizeof id, n, sizeof n));
    CHECK(!jobRestorable("2|100|50|c1|x", &l, &t, id, sizeof id, n, sizeof n));
    CHECK(!jobRestorable("1|100|200|c1|x", &l, &t, id, sizeof id, n, sizeof n));
    CHECK(!jobRestorable("2|100|200", &l, &t, id, sizeof id, n, sizeof n)); }

  // the id of the START command survives encode/parse (the heartbeat's "cmd"); an old stored job without an id still restores, with an empty id
  { unsigned long l, t; char id[40], n[24];
    char s[100]; jobEncode(s, sizeof s, true, 900, 2400, "cmd_0123456789abcdef", "Cuci hemat");
    CHECK(jobRestorable(s, &l, &t, id, sizeof id, n, sizeof n) && l == 900 && t == 2400 && !strcmp(id, "cmd_0123456789abcdef") && !strcmp(n, "Cuci hemat"));
    jobEncode(s, sizeof s, true, 900, 2400, "", "Cuci hemat");
    CHECK(jobRestorable(s, &l, &t, id, sizeof id, n, sizeof n) && id[0] == 0 && !strcmp(n, "Cuci hemat"));
    CHECK(jobRestorable("2|900|2400||Cuci", &l, &t, id, sizeof id, n, sizeof n) && id[0] == 0); }

  printf("cycle_abort_test: %d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
