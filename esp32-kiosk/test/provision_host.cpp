// Host stand-in for the kiosk's side of "settings over USB" (src/provision.h), used by web-flasher/test/provision.test.mjs.
// stdin:  "PIN <pin>" the PIN the kiosk has, "SAVE FAIL" make the next save fail, "T<ms> <line>" a line received on the serial port.
// stdout: "TX <frame>" what the kiosk sends, "SET <key>=<value>" each setting it saves.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <set>
#include <string>
#include "../src/provision.h"
#include "../src/version.h"

// The same four bits as credMask() in main.cpp: which dashboard credentials have been saved.
static uint8_t credMask(const std::set<std::string> &held) {
  return (held.count("outlet") ? 1 : 0) | (held.count("setcode") ? 2 : 0) | (held.count("secw") ? 4 : 0) | (held.count("secd") ? 8 : 0);
}

int main() {
  static prov::Session session;
  std::string pin = prov::DEFAULT_PIN, wifi = "off";
  std::set<std::string> held;
  bool failSave = false;
  char line[2 * prov::LINE_BYTES];
  while (fgets(line, sizeof line, stdin)) {
    size_t n = strlen(line);
    while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
    if (!strncmp(line, "PIN ", 4)) { pin = line + 4; continue; }
    if (!strcmp(line, "SAVE FAIL")) { failSave = true; continue; }
    char *space = strchr(line, ' ');
    if (line[0] != 'T' || !space) continue;
    uint32_t now = (uint32_t)strtoul(line + 1, nullptr, 10);
    char *frame = space + 1;
    if (strlen(frame) >= prov::LINE_BYTES) continue;              // the firmware drops a line that does not fit its buffer
    char *body = rp::check(frame, strlen(frame));
    if (!body) continue;

    char out[160];
    prov::Info info = { FW_VERSION, wifi.c_str(), credMask(held) };
    prov::Action a = session.handle(body, now, pin.c_str(), info, out, sizeof out);
    if (a == prov::APPLY) {
      bool saved = !failSave;
      failSave = false;
      if (saved) session.forEach([&](const char *key, const char *value) {
        printf("SET %s=%s\n", key, value);
        held.insert(key);
        if (!strcmp(key, "pin")) pin = value;
        if (!strcmp(key, "ssid")) wifi = strcmp(value, "no-such-network") ? "ok" : "wait";
      });
      session.done(saved, out, sizeof out);
      a = prov::REPLY;
    }
    if (a == prov::REPLY) {
      char framed[200];
      if (rp::frame(framed, sizeof framed, out)) printf("TX %s", framed);
    }
    fflush(stdout);
  }
}
