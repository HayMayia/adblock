# Make Your Own Internet Provider — the honest build guide

**TL;DR:** You cannot create *free Internet* out of electronics — no one can.
"WiFi" is just a local radio link; "the Internet" is a global network you must
**attach to** through an uplink (fiber / xDSL / LTE / a link to another network).
What you *can* build with exactly **1× ESP32 + jumper wires** is everything else
an ISP's edge provides — **your own SSID, DHCP, DNS, a captive portal with
sign-in page, and a live NOC dashboard** — and then optionally plug in an uplink
you already pay for and share it with NAT. That is a genuine, working mini-ISP.
The firmware for it is in [`firmware/FreeFiPortal/`](../firmware/FreeFiPortal/).

---

## Part 1 — Why "free Internet from scratch" is impossible

This is the part most YouTube "free internet" videos skip, so it's worth two
minutes of honesty:

1. **WiFi ≠ Internet.** The ESP32's radio can run a WiFi access point: phones
   associate, get an IP via DHCP, and reach the ESP32. That is a *local network*.
   The Internet is *networks interconnected globally* via undersea fiber, IXPs
   and paid transit. A radio wave carries your packets to the access point —
   it does not carry the Internet to you.
2. **An ISP's product is a link, not a box.** Router hardware is the cheap part.
   The expensive part is the **backhaul**: a fiber/DSL/LTE/microwave link to an
   upstream provider. Your kit (sensors, motors, wheels, an RFID reader and a
   433 MHz module) contains **zero backhaul hardware** — no GSM/LTE modem, no
   fiber port, no licensed microwave dish. The 433 MHz pair can trickle a few
   kbps across a room; it is not an uplink.
3. **There is no physics trick.** You cannot "harvest" Internet from radio
   noise, magnets, antennas, or a TV signal. Free Internet from jumper cables is
   a myth; treat any such video as a hoax.
4. **Running a real ISP is regulated.** In India, providing Internet service to
   others commercially requires a DOT Unified License (ISP category), spectrum
   compliance (WPC) for wireless links, IP transit contracts and usually an ASN.
   Sharing your own home connection with friends is a normal personal use;
   *reselling* it is a business and needs the license.

So: you can't conjure the Internet. But you can build **the entire ISP
equipment stack** for free with the kit — and that's exactly what this project
does.

---

## Part 2 — What you'll build: "JaipurFreeWiFi" on one ESP32

| Layer | Real ISP | This build (1× ESP32) |
|---|---|---|
| Wireless access | AP / CPE radios | ESP32 SoftAP (2.4 GHz, up to `MAX_CLIENTS`) |
| Addressing | DHCP server | lwIP DHCP server built into the core |
| Naming | DNS resolver | captive wildcard (portal) or DNS forwarder |
| "Sign in to WiFi" page | Captive portal | ✔ served from flash (`/`, `/join`) |
| NOC / monitoring | SNMP dashboards | `/dashboard` + `/api/status` (JSON) |
| Customer records | RADIUS / billing | demo counter + "new customer" buzzer bell |
| Internet connectivity | **paid backhaul** | **needs an uplink (Part 5)** |

**Mode 1 — Standalone (default):** the ESP32 *is* the whole network. Join
`JaipurFreeWiFi`, a captive portal pops up exactly like hotel WiFi, you "sign
in", browse the dashboard, and devices on the network can reach each other and
everything the ESP32 hosts. There is deliberately no Internet here — it's a
complete, self-contained mini-ISP for learning and demos.

**Mode 2 — Uplink (real Internet):** the ESP32 scans the air and picks the
**strongest network you're authorized to use** (your home router, your phone
hotspot, any network whose owner gave you the password — listed in
`secrets.h`), *and* runs its own network, with **NAPT** (network address & port
 translation) in between. Devices on `JaipurFreeWiFi` reach the real Internet
through the best available authorized uplink, with automatic fallback and
roaming. Congratulations — you're a one-room ISP. (Two caveats: it's still not
*free* — the uplink is — and your ISP's terms may restrict reselling.)

---

## Part 3 — Your kit's parts and their roles (from your three photos)

| Part in the photos | Role in this build |
|---|---|
| **ESP32 dev board** (black board, metal RF shield) | The core router: AP + DNS + portal + NAPT. The only *required* part. |
| **Jumper wires + mini breadboard** | "Jumper cables, of course" — interconnect. |
| **LCD1602 + blue I2C backpack** (the board with the blue potentiometer) | The NOC screen: SSID, client count, uptime, temperature. |
| **KY-012 / KY-006 buzzer** | "New customer" bell (rings when a device joins). |
| **KY-016 RGB LED** | Status beacon: green = standalone, blue = uplink online, red blink = uplink down. |
| **KY-015 DHT11** | "Server room temperature" on the dashboard. |
| **Remote + KY-022 IR receiver** | Optional: future channel/plan control. |
| **SG90 servo** | Optional: a rotating "satellite dish". It rotates. That's it. Real satellite dishes also mostly just sit there. |
| **HC-SR04 ×2** | Optional: data-center door intrusion alarm (dashboard easter egg). |
| **RC522 RFID + blue tag** | Optional: admin badge for the NOC. |
| **433 MHz module** | Optional: a link to a second site — except it needs a second board, and you said **1 ESP32**. |
| **Arduino UNO** | The backup router (i.e., leave it in the box). |
| **Wheels, DC motor, battery box** | The mobile data center. 🙃 |

An honest note: an ISP build can't physically involve *all* the parts — wheels
and flame sensors don't have a job in networking. The table above uses the ones
that do and gives the rest a dignified retirement.

---

## Part 4 — Wiring (1× ESP32, jumper wires, nothing else required)

Everything below is **optional except the ESP32 itself** — the firmware runs
headless with no peripherals attached. Set `USE_LCD/USE_BUZZER/USE_RGB/USE_DHT`
to `0` in the sketch for any part you skip.

| Peripheral | Module pin | ESP32 pin | Notes |
|---|---|---|---|
| LCD1602 + I2C backpack | SDA / SCL | **GPIO 21 / 22** | I2C address usually `0x27` (some are `0x3F`) |
| " | VCC | **3V3** | Keep I2C at 3.3 V logic — ESP32 pins are **not** 5 V tolerant |
| " | GND | GND | Contrast = blue potentiometer on the backpack |
| Buzzer (KY-012, active) | I/O | **GPIO 25** | VCC→3V3, GND→GND |
| RGB LED (KY-016) | R / G / B | **GPIO 32 / 33 / 27** | 4th pin → GND (common-cathode module) |
| DHT11 (KY-015) | S (signal) | **GPIO 26** | Middle pin → 3V3, "−" → GND |

Power the whole rig from the ESP32's USB port (a phone charger or power bank is
fine). No soldering needed if the I2C backpack is already on the LCD.

---

## Part 5 — Flash the firmware

### Arduino IDE
1. Install the **esp32 by Espressif Systems** boards package (Boards Manager).
2. Select **Board: "ESP32 Dev Module"**, the serial port of your board.
3. Open `firmware/FreeFiPortal/FreeFiPortal.ino`, adjust the `USER CONFIG` block
   (at minimum: nothing — the defaults work), click **Upload**.

### arduino-cli
```bash
arduino-cli core install esp32:esp32
arduino-cli compile --fqbn esp32:esp32:esp32 firmware/FreeFiPortal
arduino-cli upload  --fqbn esp32:esp32:esp32 -p /dev/ttyUSB0 firmware/FreeFiPortal
```

### What you should see
1. Serial monitor (115200): `FreeFiPortal — DIY mini ISP on 1x ESP32` and
   `[AP] 'JaipurFreeWiFi' started at 192.168.4.1`.
2. On your phone: a network named **JaipurFreeWiFi** appears. Join it and the
   captive portal pops up automatically (if it doesn't, open
   **http://192.168.4.1**).
3. Sign in → you're "customer #1" → open **http://192.168.4.1/dashboard** for
   the live NOC.
4. If the LCD is wired: `JaipurFreeWiFi *` on line 1, `C:1 Up:0:00` on line 2.

---

## Part 6 — Real Internet through your "ISP" (the honest way)

Both options share one uplink you already pay for. Nothing is free here except
the equipment you already own.

### Option A — battle-tested NAT router firmware (works on every core)
The open-source project **[martin-ger/esp32_nat_router](https://github.com/martin-ger/esp32_nat_router)**
(actively maintained; v2.5.0 ships prebuilt binaries for ESP32, S3, C3, C5, C6…)
turns the same board into a full NAT router with web UI and SSH. Download the
ESP32 binary from its Releases page and flash per *its* README with `esptool.py`.
Use this if you just want reliable shared Internet and don't need the portal.

### Option B — this firmware's UPLINK mode: best-network auto-selector (core 3.x)
Copy `firmware/FreeFiPortal/secrets.example.h` to `secrets.h` and list the
networks **you own or were given the password for**:
```cpp
const KnownNet KNOWN_NETS[] = {
  {"MyHomeWiFi",     "home-wifi-password"},
  {"MyPhoneHotspot", "hotspot-password"},
  // {"NeighboursWiFi", "password-they-gave-me"},  // only with the owner's blessing
};
```
Reflash. The ESP32 now **scans the air and picks the strongest authorized
network**, joins it, broadcasts `JaipurFreeWiFi`, enables **NAPT**
(`WiFi.AP.enableNAPT(true)`) and forwards DNS. If that network vanishes it
falls back to the next best; if the current one gets weak it roams to a
stronger one. Devices on your WiFi browse the real Internet through the best
available authorized uplink. Notes:

* **The auto-selector only ever uses credentials from `secrets.h`.** It does
  not scan for, guess or crack passwords — connecting to a network without the
  owner's permission is illegal (India: IT Act 2000, ss. 43 & 66) and is not
  part of this project. A password *given to you* by the owner is authorization.
* `secrets.h` is in `.gitignore` — never push real passwords to GitHub.
* The captive portal **switches itself off** in uplink mode — a wildcard DNS
  would hijack every domain name and break browsing.
* Arduino-ESP32 **core 2.x has no NAPT API**; the sketch prints instructions to
  use Option A in that case. Core 3.x is required for Option B.
* One radio means both links share one channel (the uplink's channel wins);
  expect **~2–5 Mbps** of real throughput and keep client count modest.
* **Set `WIFI_PASS`** — an open AP with NAT shares your Internet with anyone
  in range.

### Specs & safety
* SoftAP limit: `MAX_CLIENTS` (default 8; 4 is the core default, ~10 is the
  silicon's ceiling). 2.4 GHz only — no 5 GHz on a classic ESP32.
* Captive portal ≠ authentication: it's cosmetic. Use WPA2 (`WIFI_PASS`) for
  anything real.
* The "sign-up" form stores names in RAM on the ESP32 and nowhere else.

---

## Part 7 — If you truly want free *Internet* (legally)

Without a backhaul there is no Internet — so "free" means someone else's
backhaul, used legitimately:

* **Public hotspots**: railway stations (RailWire), airports, malls, cafes,
  college campuses, libraries — many offer free, legal WiFi.
* **Community networks / mesh**: the [guifi.net](https://guifi.net) model —
  neighbours share links and build a commons network. Usually needs real
  point-to-point gear (not in the kit), but the *idea* is the "free ISP".
* **Municipal / campus WiFi** programs in some cities.

And the truly honest footnote: someone always pays for the fiber — the trick
is sharing it fairly, not physics.

---

## FAQ

**Can the ESP32 create Internet from radio waves / a TV antenna / a magnet?**
No. It creates a WiFi network. Networks need a link to *the* network.

**It sees so many networks — can it pick the best one and "find" its password?**
It picks the best one **that you have permission to use** — scanning and
ranking networks by signal is completely legal, and the selector connects only
to networks listed in `secrets.h` with credentials you already hold. "Finding"
a password for a network nobody gave you one for is cracking — unauthorized
access, illegal under India's IT Act 2000 (ss. 43 & 66) — and this project
will not do it. If a neighbour wants to share, they can simply give you their
password; that's the whole trick.

**What does the 433 MHz module buy me?**
A slow serial-style link to another radio in ~100 m. With a second board you
could chain "sites"; with one board it's a paperweight with an antenna.

**My phone says "connected, no internet".**
In standalone mode that message is *correct* — that's exactly what a WiFi
network without an uplink looks like. Tell the phone to stay connected anyway to
use the portal.

**Is any of this illegal?**
Building and running your own WiFi network: no. Sharing your home connection
with friends: normally fine (check your ISP's terms). Selling Internet service
to others in India: needs a DOT Unified License. Connecting to networks without
permission: illegal (IT Act 2000) — and this project never does that.

**Why does the dashboard say "Internet: no"?**
Because in standalone mode there is none. It flips to **YES — via uplink** when
Mode 2 is active. The dashboard tells the truth. So does this guide.
