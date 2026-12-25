#pragma once
/*
 * Why did the kiosk restart? Before every restart the code knows about, the reason is written to NVS ("sys"/"rr"); the next boot prints it:
 *   BOOT: previous restart reason=<text>
 * A restart nobody asked for (power cut, brown-out, crash, watchdog) leaves no text: the line then says so and gives the ESP32's reset reason.
 * Also creates the NVS namespaces the firmware reads before it ever writes them, so the boot log has no "nvs_open failed: NOT_FOUND" lines.
 */
#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>

inline void sysNvsInit() {
  static const char *const NS[] = { "washable", "jobs", "ota", "mapi", "sys" };
  for (const char *ns : NS) { Preferences p; if (p.begin(ns, false)) p.end(); }       // read-write open creates the namespace
}

// Write the reason and restart. Never returns.
inline void sysRestart(const char *why) {
  Serial.printf("BOOT: restarting, reason=%s\n", why);
  { Preferences p; if (p.begin("sys", false)) { p.putString("rr", why); p.end(); } }
  Serial.flush();
  delay(50);
  ESP.restart();
}

inline const char *sysResetText(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic/crash";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "other watchdog";
    case ESP_RST_BROWNOUT: return "brown-out";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_EXT: return "external pin";
    default: return "unknown";
  }
}

// Print (once) and forget what sysRestart() stored.
inline void sysBootReport() {
  char why[48] = "";
  Preferences p;
  if (p.begin("sys", false)) {
    if (p.isKey("rr")) { p.getString("rr", why, sizeof why); p.remove("rr"); }
    p.end();
  }
  esp_reset_reason_t r = esp_reset_reason();
  if (why[0]) Serial.printf("BOOT: previous restart reason=%s (esp reset %d: %s)\n", why, (int)r, sysResetText(r));
  else Serial.printf("BOOT: previous restart reason=none recorded (esp reset %d: %s)\n", (int)r, sysResetText(r));
}
