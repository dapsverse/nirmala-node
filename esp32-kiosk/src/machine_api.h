#pragma once
/*
 * The kiosk's client of the Nirmala Machine API (OpenAPI "Washable Kiosk / IoT API", prefix /machine/v1, every request signed with
 * HMAC-SHA256 and the device secret of the machine's role; see docs/nirmala-integration-plan.md).
 *
 * One kiosk = one set = one washer + one dryer. Each role has its own secret, heartbeat and command queue; all requests share one
 * HTTPS connection (the server keeps it alive), one request at a time, from a single worker task (machine_api.cpp; mapi_esp32.cpp
 * starts it). The screens and the job engine in main.cpp never wait for the network: they read and write the small shared state below
 * (every function takes the lock for a moment) and the worker does the talking:
 *
 *   - config:    the programs (name, price, minutes) of each machine, replaced whenever the server says so
 *   - payments:  create a QRIS payment for a program, show its qr_string, poll until paid (the server then creates the START command)
 *   - commands:  START (from a paid kiosk payment or from the cashier) is handed to the job engine, which answers with an ACK
 *   - events:    boot, config_applied, cycle_started, cycle_done, in order, with a sequence number that survives restarts
 *   - heartbeat: every ~20 s per role, with the state the screens report
 */
#include <stddef.h>
#include <stdint.h>
#include "mapi_link.h"

#define MAPI_ROLES          2          // 0 = washer, 1 = dryer (the same numbers as the job engine's svc)
#define MAPI_MAX_PROGRAMS   5
#define MAPI_QR_MAX         512        // an EMV QR payload is at most 512 characters

struct MapiProgram { char id[40]; char name[24]; uint32_t price; uint16_t minutes; };

// ---- payments
enum MapiPayState : uint8_t { MPAY_NONE = 0, MPAY_CREATING, MPAY_PENDING, MPAY_PAID, MPAY_FAILED };
enum MapiErr : uint8_t {
  ME_NONE = 0,
  ME_OFFLINE,            // no answer from the server
  ME_BUSY,               // the machine is running or has a payment waiting (MACHINE_BUSY)
  ME_RESERVED,           // reserved for another customer (MACHINE_RESERVED)
  ME_NOT_AVAILABLE,      // the program was switched off or deleted (PROGRAM_NOT_AVAILABLE)
  ME_GATEWAY,            // the payment provider is down (GATEWAY_UNAVAILABLE)
  ME_AUTH,               // the server refuses this kiosk's credentials
  ME_EXPIRED,            // nobody paid in time
  ME_CANCELLED,
  ME_FAILED,             // anything else
};
struct MapiPay {
  uint8_t state;         // MapiPayState
  uint8_t err;           // MapiErr, with state FAILED
  uint8_t role;
  uint8_t prog;          // index of the program in the list the customer saw
  uint32_t amount;       // rupiah
  uint32_t expiresAt;    // epoch seconds, 0 = unknown
  uint32_t rev;          // grows with every change: the screen redraws when it differs
  char qr[MAPI_QR_MAX + 1];
  char cmdId[40];        // the START command the server made for this payment, once paid
};

// ---- commands
struct MapiCmd {
  char id[40];
  uint8_t role;
  char type[16];         // "START"
  char programId[40];
  uint16_t minutes;      // 0 = not given
  char source[20];       // who asked: "kiosk_payment", "cashier", ...
  uint32_t expiresAt;    // epoch seconds, 0 = unknown
};

// ---- settings: call at boot and again whenever the kiosk's settings change. The strings are copied. A secret may be "" (that machine is then not served).
// baseUrl "" = the production server. Plain http:// is only accepted by builds with MAPI_ALLOW_HTTP=1 (bench tests).
struct MapiSettings { const char *baseUrl, *outletId, *setCode, *secretWasher, *secretDryer, *fwVersion; };
void mapiConfigure(const MapiSettings &s);

void mapiBegin();                          // start the worker (device); the host tests call mapiStep() themselves
void mapiStep(uint32_t nowMs);             // one unit of work, at most one HTTP exchange; returns quickly when nothing is due
void mapiSuspend(bool on);                 // close the connection and stay quiet (the update download needs the memory)
bool mapiSuspended();                      // true once the connection is really closed

// ---- state for the screens
bool mapiConfigured();                     // outlet, set code and at least one secret are set
bool mapiOnline();                         // the server answered a signed request in the last 70 s
bool mapiRoleReady(int role);              // online, and the programs of that machine are loaded
bool mapiAuthFailed();                     // the server refuses the credentials (401 / 403)
void mapiStatusText(char *out, size_t n);  // one short line in English for the serial log, e.g. "online, 1+1 programs"
enum MapiStatus : uint8_t { MS_NOT_SET, MS_AUTH, MS_OFFLINE, MS_ONLINE };
MapiStatus mapiStatus();                   // what the information page says, in its own words
MapiLinkInfo mapiLinkInfo(int role);       // heartbeat health of one machine, for the information page (see mapi_link.h)
void mapiLinkTarget(char *host, size_t hn, char *setCode, size_t sn);   // host name (no secret, no path) and set code in use; "" when unknown
unsigned mapiProgramCount(int role);
uint32_t mapiEpoch();                      // epoch seconds as the server counts them (the clock plus what the server taught us), 0 while the clock is not set
bool mapiTakePrograms(int role, MapiProgram *out, int *n);   // true once after every change; copies the list
uint32_t mapiPayTimeoutS();                // payment_timeout_s of the config (300 until known)
void mapiOutletName(char *out, size_t n);  // screen.outlet_name of the config ("" until known)
void mapiKioskLabel(char *out, size_t n);  // the kiosk's name: machine.label of the config up to its first " - " ("Kiosk1 - Mesin Cuci" gives "Kiosk1"), "" until known
uint32_t mapiStalledMs();                  // device only: how long the worker task has been inside ONE network call (0 = it is between calls)
uint8_t mapiStalledOp();                   // device only: which call it is (1 connect, 2 send, 3 receive)
uint32_t mapiGoodCount();                  // requests the server has answered since boot (grows = the network task is alive and useful)
bool mapiPayOpen();                        // a payment is being created or waits to be paid
void mapiWorkerRestarted();                // device only: the network task was replaced after a hung call (fails a payment that was being created)
bool mapiRestartWorker();                  // device only: replace a hung network task; false when it could not be done safely
uint8_t mapiRestartsInARow();              // device only: replacements since the last request the server answered                   // device only: which call it is (1 connect, 2 send, 3 receive)
void mapiSetRunCmd(int role, const char *id);    // id of the START command of the cycle running on this machine ("" = none): sent as "cmd" in the heartbeat while running
void mapiSetState(int role, const char *state);   // "idle", "running", "awaiting_payment", "error": goes into the heartbeat

// ---- payments (one at a time)
bool mapiPayStart(int role, int progIndex, const char *programId, uint32_t amount);   // false when one is already running
void mapiPayGet(MapiPay *out);
void mapiPayCancel();                      // the customer left: cancel it at the server if it is still waiting
void mapiPayForget();                      // the screens have shown the result

// ---- commands and answers
bool mapiNextCommand(MapiCmd *out);        // the oldest command the job engine has not handled yet (it stays until mapiCommandDone)
void mapiCommandDone(const char *id);
void mapiAck(int role, const char *cmdId, const char *status, const char *reason);     // status "started", "rejected" or "done"
void mapiEvent(int role, const char *type, const char *cmdId, const char *dataJson);   // dataJson: a JSON object text or NULL

// ---- helpers shared with the screens and the tests
void mapiIsoNow(char out[24]);             // "2026-12-24T07:49:45Z", or "" while the clock is not set
uint32_t mapiParseIso(const char *s);      // epoch seconds of an ISO 8601 time with Z or an offset; 0 when it cannot be read
void mapiCleanName(const char *in, char *out, size_t cap);   // UTF-8 -> the characters the screen fonts have (dashes and quotes become - and ')
