# wifiesp32 — your own ISP in a box, on exactly ONE ESP32

Build a **real WiFi network with your own SSID, DHCP, DNS, a captive portal
("sign in to WiFi", just like a hotel), a live NOC dashboard and status LCD** —
using one ESP32 board and some jumper wires.

> **The honest truth, up front:** no kit can create *free Internet* out of thin
> air. WiFi is a local radio link; the Internet is a global network you attach
> to via an uplink. This project builds everything an ISP's edge provides — and
> can share a real uplink you already pay for via NAPT. The full explanation
> (including why "free internet" videos are hoaxes) is in
> **[docs/GUIDE.md](docs/GUIDE.md)**.

## What's here

| Path | What it is |
|---|---|
| [`firmware/FreeFiPortal/FreeFiPortal.ino`](firmware/FreeFiPortal/FreeFiPortal.ino) | Self-contained Arduino sketch — **zero external libraries** |
| [`docs/GUIDE.md`](docs/GUIDE.md) | Build guide: wiring, flashing, physics, legality, real-Internet options |

## Features

* **Standalone mode (default):** the ESP32 is the whole network — captive portal
  with a sign-up page, `/dashboard` NOC (clients, uptime, heap, temperature),
  `/api/status` JSON, LCD status screen, "new customer" buzzer bell.
* **Uplink mode (optional):** scans the air, picks the **strongest network
  you're authorized to use** (from a gitignored `secrets.h` list — your home
  WiFi, your hotspot, any network whose owner gave you the password), shares it
  with NAT + auto-fallback (`WiFi.AP.enableNAPT`, core 3.x) — a one-room ISP.
  Or flash the battle-tested
  [esp32_nat_router](https://github.com/martin-ger/esp32_nat_router) instead.

## Quick start

1. Wire the optional kit parts (LCD on SDA 21 / SCL 22, buzzer 25, RGB 32/33/27,
   DHT11 26 — all skippable) — table in the guide.
2. Flash with Arduino IDE (**ESP32 Dev Module**) or:
   ```bash
   arduino-cli compile --fqbn esp32:esp32:esp32 firmware/FreeFiPortal
   arduino-cli upload  --fqbn esp32:esp32:esp32 -p /dev/ttyUSB0 firmware/FreeFiPortal
   ```
3. Join **JaipurFreeWiFi** on your phone → portal pops up → sign in →
   open http://192.168.4.1/dashboard.

To share real Internet, copy `firmware/FreeFiPortal/secrets.example.h` to
`secrets.h`, list networks you're allowed to use, and set `WIFI_PASS` — the
firmware auto-picks the strongest authorized one. See
[docs/GUIDE.md](docs/GUIDE.md).
