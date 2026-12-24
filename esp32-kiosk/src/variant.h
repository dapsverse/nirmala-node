#pragma once
// Which firmware this build is. 0 = the production kiosk (the default). 1 = the presentation build: a sample QRIS with a "paid" button,
// a quick timer (1 second per minute), a "skip to done" button and the member question with a sample code. It never takes part in the
// update channel. Build it with the PlatformIO environment esp32-3248s035-demo (-DKIOSK_DEMO=1).
// The production build compiles none of the "#if KIOSK_DEMO" parts: the flasher page checks that its binary holds none of their texts.
#ifndef KIOSK_DEMO
#define KIOSK_DEMO 0
#endif
