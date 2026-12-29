#pragma once
/*
 * Power-meter (PZEM-014/016) settings of the kiosk. Every value can be overridden from platformio.ini (build_flags = -DPZEM_IDLE_W=12.0 ...).
 *
 * PART 1, telemetry (always on): the kiosk reads the meter of a running machine and reports power figures in the Machine API events
 * cycle_started / cycle_done / cycle_aborted and in a serial line "PWR ..." every PZEM_LOG_MS. It never changes when a cycle ends.
 *
 * PART 2, end-of-cycle detection (PZEM_END_DETECT, default 0 = OFF): ends a washer cycle early when the machine has stopped by itself (power
 * below PZEM_IDLE_W for PZEM_IDLE_MIN minutes in a row). DO NOT ENABLE before real currents are measured with the PWR lines: a washer
 * that soaks or waits between phases may draw less than PZEM_IDLE_W for minutes, and ending the cycle then would cut a paid wash short.
 * The program timer stays the hard upper limit, and any meter fault or stale reading falls back to the timer.
 */

#ifndef PZEM_END_DETECT
#define PZEM_END_DETECT 0              // 1 = end a cycle when the meter says the machine stopped (see above); 0 = timer only (default)
#endif
#ifndef PZEM_END_DETECT_DRYER
#define PZEM_END_DETECT_DRYER 0        // 1 = also for the dryer (dryers are timer based; only meaningful with PZEM_END_DETECT 1)
#endif
#ifndef PZEM_IDLE_W
#define PZEM_IDLE_W 8.0                // below this many watts the machine counts as stopped
#endif
#ifndef PZEM_IDLE_MIN
#define PZEM_IDLE_MIN 3                // ... continuously for this many minutes
#endif
#ifndef PZEM_MIN_RUN_MIN
#define PZEM_MIN_RUN_MIN 10            // never decide before the cycle has run this long
#endif

#ifndef PZEM_STALE_MS
#define PZEM_STALE_MS 5000UL           // a reading older than this (time the kiosk received it) is ignored
#endif
#ifndef PZEM_START_STALE_MS
#define PZEM_START_STALE_MS 15000UL    // for the "instant reading" at cycle_started (idle meters are polled slowly), a reading this old still counts
#endif
#ifndef PZEM_MAX_DW
#define PZEM_MAX_DW 250000UL           // 25 kW in 0.1 W: more than a PZEM-014/016 can measure = garbage, ignored
#endif
#ifndef PZEM_POLL_MS
#define PZEM_POLL_MS 1000UL            // while a cycle runs: one meter question per this time (alternating when both machines run)
#endif
#ifndef PZEM_IDLE_POLL_MS
#define PZEM_IDLE_POLL_MS 5000UL       // no cycle running: one question per this time (alternating meters), so cycle_started has a recent reading. 0 = do not poll when idle
#endif
#ifndef PZEM_LOG_MS
#define PZEM_LOG_MS 30000UL            // serial "PWR" line period while a cycle runs
#endif
