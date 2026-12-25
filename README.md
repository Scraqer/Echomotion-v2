# Echomotion v2

Echomotion is a first-semester student prototype for tracking a hamster's
wheel activity with a reed switch, an ESP32-C6 board, and a phone. The device
collects data locally; a person connects with a phone every few days to
synchronize it. The project is an educational prototype, not a production
or safety-critical system.

## What it does

- Counts wheel rotations and groups them into 15-minute history records.
- Exposes device status and history over BLE using protocol v3.
- Transfers history in bounded pages. The web app checks sequence continuity,
  saves pages in the browser, and can retry an interrupted page.
- Keeps the device history after transfer. The phone's copy is stored locally
  in that browser's IndexedDB; there is no server or cloud backup.

The device retains at most 10,000 10-byte records. When the history reaches
its limit, firmware compacts it by dropping the older half. Sequence numbers
are retained, so the app can identify older records that are no longer
available on the device.

## Repository layout

| Path | Purpose |
| --- | --- |
| `firmware_idf/` | ESP-IDF firmware for the ESP32-C6, using NimBLE, LittleFS, NVS, and automatic Light Sleep. |
| `firmware/kolo/` | Arduino firmware retained as a fallback and reference implementation. |
| `App/index.html` | Standalone browser application for connecting, viewing data, and synchronizing history. |
| `tests/` | Small host-side C++ tests for rotation windows, debounce, and journal logic in the Arduino implementation. |
| `SPEC.md`, `App/Plan.md`, `notatki/` | Development notes and planning documents; they may describe earlier or intended behavior rather than the current implementation. |

## Firmware behavior

The current ESP-IDF implementation targets the FireBeetle 2 ESP32-C6
(DFR1075). GPIO4 is configured for the wheel's reed switch. BLE advertises
continuously while disconnected; the firmware allows Light Sleep when idle and
keeps the device awake while a client is connected or history is being
transferred. An idle connected client is disconnected after 120 seconds
without GATT activity.

The BLE v3 history record is packed and 10 bytes long:
`seq (uint32), epoch (uint32), count (uint16)`. Page requests identify a
sequence range; the phone checks each page before requesting the next one.
This is a resumable transfer design, not a claim of loss-proof delivery under
all radio, power, storage, or browser failures.

## Build and flash the ESP-IDF firmware

Install and activate ESP-IDF 6.1.1 with the ESP32-C6 tools, then open an
ESP-IDF terminal at the repository root:

```powershell
cd firmware_idf
idf.py set-target esp32c6
idf.py build
idf.py -p COM3 flash monitor
```

Run `set-target` when configuring a fresh build directory; replace `COM3` with
the board's actual serial port. The project uses `partitions.csv` and a
LittleFS partition at offset `0x290000` with size `0x160000`. Do not use
`erase-flash` if you intend to preserve device data.

**Data migration warning:** matching partition offsets do not make every
existing history file compatible. The IDF firmware expects 10-byte v3 records;
older firmware notes describe a 6-byte record format, and no migration to v3
is implemented. The current IDF startup repair path may modify a truncated
file before validating its records. Back up and verify the on-device history
before the first IDF boot if that data matters. Flashing and startup behavior
have not been verified on the physical device.

## Run the web app

Serve `App/index.html` as a static page over HTTPS, then open it in a browser
that supports Web Bluetooth. No app build step or backend is required. Browser
storage is local to that browser profile and device; export a separate backup
if the data needs to be preserved. iOS/Bluefy behavior has not been verified
on hardware.

## Verification and limitations

Previously recorded software checks in this worktree: an ESP-IDF 6.1.1
firmware build completed, the app's JavaScript syntax check passed, and
`git diff --check` passed. The host test sources are present but are not wired
to a top-level test runner; they were not run in the last review because
`g++` was unavailable in that environment.

The ESP-IDF firmware in this branch has not been flashed to the physical
device; earlier manual sensor checks predate its last GPIO interrupt changes.
BLE connection and synchronization on target phones, rotation counting in
Light Sleep, long-running heap stability, power consumption, and recovery
after power loss therefore remain unverified for this firmware. The 2.9–3.8
mA figure is a design budget, not a measured result.
