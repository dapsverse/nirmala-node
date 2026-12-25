#pragma once
/*
 * What machine_api.cpp needs from the machine it runs on. The kiosk implements it in mapi_esp32.cpp (WiFiClientSecure, mbedtls, FreeRTOS,
 * NVS); the host tests and the screen simulator implement it with a scripted fake server (tests/mapi_host.h).
 */
#include <stdint.h>
#include <stddef.h>
#include "mapi_http.h"

namespace mp {

uint32_t millis();
uint32_t epoch();                       // seconds since 1970 (UTC); 0 until the clock has been set
uint32_t random32();                    // hardware random number
bool linkUp();                          // Wi-Fi is connected
bool memoryOk();                        // enough free memory to open a TLS connection
mh::Transport &transport();             // the one connection (it stays open between requests)
void log(const char *fmt, ...);         // one line of console text; never given a secret
uint32_t load(const char *key, uint32_t def);        // small numbers that survive a restart
void save(const char *key, uint32_t v);
bool loadStr(const char *key, char *out, size_t n);   // a short text that survives a restart ("" when there is none)
void saveStr(const char *key, const char *v);
void heap(uint32_t *freeBytes, uint32_t *largestBlock);   // for the log lines of the payment steps
void lock();                            // the worker and the screens share one small state
void unlock();

}  // namespace mp
