#pragma once
// The backend of the screen simulators (sim_main.cpp, web_main.cpp): the kiosk's real Machine API client (esp32-kiosk/src/machine_api.cpp) talking to the
// fake Nirmala server of mapi_fake.h, on the simulator's own clock g_ms. So the production kiosk pages show what they show with a live backend: the
// programs from the server, the QR code of an order, a paid order that starts a cycle, a command of the cashier that starts one.
// Include it where g_ms is defined and before main.cpp. Not part of any firmware.
#define FAKE_MS g_ms
#include "mapi_fake.h"
#include "../../esp32-kiosk/src/machine_api.cpp"
#include "fake_qris.h"

void mapiBegin() {}                                         // the simulators call mapiStep() themselves, once per step
bool otaNetBusy() { return false; }
uint32_t mapiStalledMs() { return 0; } uint8_t mapiStalledOp() { return 0; }
bool mapiRestartWorker() { return false; } uint8_t mapiRestartsInARow() { return 0; }

// The server the pictures show: three programs on each machine, and the made-up QR of fake_qris.h for every order
static void backendProgramsReset() {
  fake::backend.reset();
  fake::backend.progs[0] = { { "pw-hemat", "washer", "Hemat", 12000, 35, true }, { "pw-reguler", "washer", "Reguler", 15000, 45, true },
                             { "pw-intensif", "washer", "Intensif", 20000, 60, true } };
  fake::backend.progs[1] = { { "pd-hangat", "dryer", "Hangat", 10000, 30, true }, { "pd-standar", "dryer", "Standar", 14000, 45, true },
                             { "pd-total", "dryer", "Kering total", 18000, 60, true } };
  fake::backend.qrOverride = FAKE_QRIS;
}
// Connect the kiosk to the fake server, or take its credentials away (then no package can be bought: "Pembayaran belum tersedia")
static void backendOn(bool on) {
  MapiSettings s = { "", fake::backend.outlet.c_str(), fake::backend.setCode.c_str(), on ? fake::backend.secret[0].c_str() : "", on ? fake::backend.secret[1].c_str() : "", "sim" };
  mapiConfigure(s);
}
