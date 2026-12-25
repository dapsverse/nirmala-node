# Production readiness review

Review of the ESP32 kiosk and the Arduino Pro Mini relay controller, what was fixed, and what is still open before putting machines in the field.
Status: **fixed** = in the code and built/tested here; **open** = needs a decision, hardware or an external service.

## Safety model (relays and money)

| Layer | Rule | Where | Status |
|---|---|---|---|
| Controller | All relays off at power-up and after every reset (pins are driven before anything else) | `promini-relay/src/main.cpp` | fixed (already) |
| Controller | Every `on` needs a `ttl` (max 2 h) and switches itself off | `ctrl_core.h` | fixed (already), host-tested |
| Controller | No valid frame for 3 s -> all relays off (failsafe) | `ctrl_core.h` | fixed (already), host-tested |
| Controller | Watchdog (2 s): a hung program drops the relays and restarts, without a chip reset | `main.cpp` | **fixed now**, simulator-tested only (item 7) |
| Controller | Reports why it restarted (`rst`: power / pin / iwdg / other) in the hello reply | `ctrl_core.h`, `relay_link.cpp` | **fixed now**, logged by the kiosk |
| ESP32 | A cycle presses the machines' power and play buttons with 1 s relay pulses (`ttl` 1): no relay is ever held, so a hung kiosk cannot leave a button pressed | `main.cpp` (`jobsTick`, `pulseTry`) | **changed in 1.8.0** |
| ESP32 | Cycle time only counts while the controller confirms the relays are on (link lost / controller reset = cycle pauses, resumes when the link is back) | `main.cpp` | **fixed now** |
| ESP32 | "Bayar QRIS" is disabled ("Mesin belum siap") while the controller does not answer, so the kiosk never takes money for a machine that cannot start (the production firmware has no demo mode: it always needs the controller) | `main.cpp` | **fixed now** |
| ESP32 | Task watchdog (20 s) on the main loop: a hung UI restarts the kiosk; the controller failsafe then drops the relays within 3 s | `main.cpp` | **fixed now** |
| ESP32 | A running cycle survives a power cut or restart: remaining time is stored in NVS once a minute and resumed at boot (the customer gets at most 60 s extra) | `main.cpp` (`jobSave/jobsRestore`) | **fixed now** |
| ESP32 | No OTA install while a cycle runs (even when forced); relays off before an update | `main.cpp` | fixed (already) |

## Security and robustness

| Topic | Finding | Status |
|---|---|---|
| Serial debug keys | `#x` lines on UART0 could jump screens, toggle relays or bypass the OTA gate; any noise or device on that UART could trigger them | **fixed**: compiled out (`DEBUG_KEYS=0`); enable only locally with `-DDEBUG_KEYS=1` |
| Settings | NVS plus checksummed flash mirror, verified before each OTA | fixed (already) |
| OTA | HTTPS with CA bundle, SHA-256, size check, install window and gate, rollback guard | fixed (already) |
| OTA signing | Firmware is **not signed**: a compromised GitHub account could push firmware to every kiosk | **open** (add ECDSA P-256 signature check; keep the private key outside GitHub) |
| Web form | HTTP Basic over plain HTTP, lockout after 5 tries, only while an admin page is open | acceptable on a trusted LAN; **open**: HTTPS if the network is shared |
| Admin PIN | Default `123456` (the settings page warns) | **open**: force a change on first use |
| Flash protection | Secrets (the two Machine API device secrets, Wi-Fi password, API key) are stored unencrypted in NVS and in its checksummed flash mirror | **open**: ESP32 flash encryption + secure boot v2 for machines in public places (irreversible eFuses: decide per fleet) |

## Open items that need your decision or external parts

1. **Dynamic QRIS and payment confirmation.** The production firmware has no sample QR, "paid" button or demo mode (kiosk 1.5.0: those parts are not compiled into it, and CI looks for their texts inside the committed binary), so it cannot take a payment on its own. **Since kiosk 1.6.0 the Machine API client creates the order** (`POST /payments` with a `client_ref` that makes it idempotent), shows the server's QR, follows the order by polling, cancels it when the customer leaves the page, and starts the cycle on the server's `START` command; the program list says "Pembayaran belum tersedia" while the kiosk is not connected. Still to decide: what happens to QRIS money when the machine refuses a paid command (the API refunds service points only, not QRIS), and a log of every cycle on the kiosk itself (the backend has the events).
2. **Machine button sequence.** The kiosk decides the wiring (`BTN_POWER_CH` / `BTN_PLAY_CH`): washer power = relay 3, play/pause = relay 1; dryer power = relay 4, play/pause = relay 2. The controller knows nothing of machines. A cycle presses power, waits `POWER_TO_PLAY_MS` (3 s), presses play, and when the time is up presses play/pause, waits `PAUSE_TO_POWER_MS` (3 s) and presses power (a program of 43 minutes or more, `PAUSE_BELOW_MS`, presses power only; `PULSE_S`, `POWER_TO_PLAY_MS` in `main.cpp`; check the waits against the real machines). Add machine interlocks (door switch, water level, over-temperature) as inputs; the Pro Mini has free pins for them (D2-D5, D10-D12, A2-A3). The kiosk does not read whether the machine really started (no feedback input yet; a power meter on the controller could tell).
3. **Hardware protection.** Relay board, fuses per load, a hardware emergency stop that cuts the loads independent of software, flyback/snubber on motor and valve coils, pull-down resistors (10 k) on the controller relay pins so relays stay off while the MCU resets, a TVS and polyfuse on the 5 V rail, and a conformal-coated enclosure. A mains-rated enclosure and electrical certification are your responsibility.
4. **Real time and logging.** Cycles are not logged. Add a persistent cycle log (start, program, price, result) and report it to the backend; NTP time is already available for timestamps.
5. **Fleet monitoring.** Report heartbeat, firmware versions, controller resets (`rst`) and free heap to the server so failures are noticed remotely.
6. **Field soak test.** Run 72 h with a dummy load, pull the power during a cycle, unplug the controller during a cycle, and confirm: relays off within 3 s, cycle resumes with the right time, no stuck "paused" state.
7. **Controller watchdog on hardware.** The restart works with the stock bootloader, but has only run on a simulated ATmega328P. A hang with interrupts disabled still ends in a chip reset, which the stock bootloader (ATmegaBOOT) never gets out of: relays off, machine out of service until the power is cycled. Optiboot removes that case (see [the controller README](../promini-relay/README.md#watchdog)).
8. **Power meters.** The two PZEM-014/016 readings only appear on the installer's *Tes relay* page: nothing logs them, reports them or checks that a paid machine really draws power. Tested with an emulated meter, not yet with a real one.
   - **Done on branch `feat/pzem-telemetry`:** the kiosk now logs the meters while a cycle runs (serial `PWR` lines, power fields in the cycle events, see [the kiosk README](../esp32-kiosk/README.md#power-telemetry-pzem)) and has an optional end-of-cycle detection, compiled out by default (`PZEM_END_DETECT`).
   - **TODO, start verification (not implemented):** a paid machine that never draws power after its START must not stay silent. After the play button is pressed, if the meter shows no load (below `PZEM_IDLE_W`) for a while with a fresh reading, the kiosk should answer the command with ack `rejected` (or `fault`) and raise a `fault` event, so the backend can refund or alert the operator. Needs measured idle/run currents first, and a decision on what the customer sees.

## How the cycle/relay logic behaves now

```
cycle starts -> wanted relay mask from the phase table (by % of the cycle)
  every 100 ms: if the controller does not confirm the wanted channels -> the cycle clock stands still
  every 5 s   : "relay on=[..] off=[the rest] ttl=20"  (1 s while the controller disagrees)
  every 60 s  : remaining time saved to NVS
  cycle ends  : "alloff" at once, green LED flash, "selesai" until the clothes are collected
power loss    : controller failsafe (<= 3 s) drops the relays; at boot the ESP32 resumes the saved cycle and re-asserts the relays
```

## Added in the second review round

- **Health check** (both directions, `docs/relay-protocol.md`): ESP32 -> controller ping, controller -> ESP32 self-test, controller counters. Visible on the kiosk (Settings > Kesehatan relay); host-tested and verified on the board with the relay simulator (tools/relay_sim.py). Not done yet: automatic periodic health checks reported to a server, and real MCU voltage/temperature (`vdd`/`temp` are 0 until the controller firmware reads the ATmega328P supply (bandgap) and temperature sensor).
- **Layout linter** in the PC renderer (text on cards, overflow, truncation); 5 overlaps fixed (in pages that no longer exist: the membership pages were removed in 1.5.0).
- **Scrolling lists** (Info perangkat, Settings, Wi-Fi) are now hit-testable, so a swipe that starts on a card scrolls (it only worked when the finger started on a button).
- **UI frame rate** about 2x (see the ESP32 README).
