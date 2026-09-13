EchoMotion 🐹

A hamster wheel activity tracker I built for my girlfriend. Counts rotations, survives about a month on one battery, tells you about it over Bluetooth.

(started life as "ChomikKolo" — the old name is still stuck in a few file names)

## What it does

* Counts wheel rotations in real time using a magnet + reed switch
* Sends rotation count and battery level to a phone over Bluetooth (BLE)
* Deep-sleeps the ESP32 between runs so a battery lasts weeks, not days
* Keeps the rotation counter safe across battery swaps — saved to flash, not just RAM
* Web app shows daily/weekly/monthly activity, a GitHub-style calendar heatmap, live speed and distance estimates
* Auto-reconnects to the wheel — no need to re-pair every time you open the page
* Everything (history, settings) lives in the browser. No server, no account, no data leaving the phone

## Tech stack

* FireBeetle 2 ESP32-C6 microcontroller, reed switch + magnet mounted on the wheel
* NimBLE for Bluetooth — lighter on power than the stock BLE stack
* Deep sleep + a bit of flash storage (NVS) so the rotation counter survives both sleep cycles *and* battery changes
* Single `index.html` web app: vanilla JS, Web Bluetooth API, no build step, no framework, no backend — the browser talks straight to the ESP32
* 3D-printed enclosure (cloud-shaped, because the wheel deserved better than a project box), designed in Fusion 360 — `Casing.step` is in here if you want to print your own

## Heads up: built with a lot of AI help

I'm not doing embedded or BLE work for a living. The firmware and the web app came together through a lot of back-and-forth with AI (mostly Claude, some Gemini) — I'd describe what I wanted or paste a compiler error, and we'd sort it out from there. If something in here looks more complicated than it needs to be, that's probably why. Though it has been tested on real hardware, not just simulated.

## Web Bluetooth is the actual bottleneck here, not the firmware

The ESP32 side is in decent shape — deep sleep, a persisted counter, tuned connection intervals for battery life. The web app is limited by what browsers allow:

* **No iOS Safari support at all.** Web Bluetooth isn't implemented in Safari. On iPhone you need a third-party browser like Bluefy.
* **No real background operation.** The page has to be open (or recently active) for auto-reconnect to kick in — Web Bluetooth doesn't run as a background service the way a native app would.

If this ever needs to be rock solid regardless of platform, the real fix is a small native app or a central always-on hub (a Raspberry Pi or a second ESP32) that stays connected and syncs to the phone later — more effort than this project has needed so far.

## Setup (if you're building your own)

You'll need:

1. An ESP32-C6 board, a reed switch, a magnet, and a LiPo battery with a voltage divider for battery monitoring
2. Flash `EchoMotion.ino` with Arduino IDE (ESP32 board package + NimBLE-Arduino library installed)
3. Open `index.html` on your phone (Chrome/Edge on Android, Bluefy on iOS) — the Service/Characteristic UUIDs in Settings already match the firmware, no editing needed unless you change them on the ESP32 side too
4. (Optional) print `Casing.step` — renders are in `3D print` if you want to see it before committing to a print
5. I will also put real pictures there once i accualy print and assemble the whole thing

## License

Open source, do whatever you want with it.
