# Echomotion v3

Echomotion is a student-built project for keeping an eye on a hamster's wheel
activity. A small ESP32-C6 board counts rotations, and a phone picks up the
saved history over Bluetooth every few days. I built it as a first-semester
project and kept the setup intentionally simple: the device collects the
data, and the phone is the long-term copy.

I've tested the physical board, and it's working very well. This is still a
student prototype, not a production or safety-critical device.

## How it works

- A reed switch on GPIO4 counts wheel rotations; firmware groups activity
  into 15-minute records.
- The ESP32-C6 sends history using BLE protocol v3 in small, sequence-checked
  pages. The phone can retry an interrupted page.
- The web app stores the phone's copy in that browser's IndexedDB. There is
  no account, server, or automatic cloud backup.
- Device history is limited to about 10,000 records. When it fills up,
  firmware removes the older half; the app can flag history that's no longer
  available on the device.
- When disconnected, the board advertises continuously and can use Light
  Sleep while idle. An inactive BLE connection is closed after 120 seconds.

## Try the app

[Open Echomotion on GitHub Pages](https://scraqer.github.io/Echomotion/).
The app is the root `index.html`; it needs a browser with Web Bluetooth.
Your local history stays in that browser profile, so export a backup if you
want to keep a separate copy.

## Build the firmware

The current firmware project is `firmware_idf/` and targets the FireBeetle 2
ESP32-C6 (DFR1075). With ESP-IDF 6.1.1 activated in a terminal:

```powershell
cd firmware_idf
idf.py set-target esp32c6
idf.py build
idf.py -p COM3 flash monitor
```

Use the board's actual serial port instead of `COM3`. The project uses a
custom partition table with a LittleFS history partition. Don't run
`erase-flash` if you want to keep device data. There is no converter from the
older 6-byte history format to v3's 10-byte records, so back up and verify
existing history before switching firmware.

`firmware/kolo/` contains the Arduino fallback/reference. The physical board
has been tested, but I have not measured battery endurance or claimed a
particular runtime.
