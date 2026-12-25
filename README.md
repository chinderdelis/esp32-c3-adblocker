# ESP32-C3 AdBlocker

A network-wide DNS ad blocker on an ESP32-C3 SuperMini. No PSRAM, no SD card, no server:
the board downloads the block lists from their maintainers, merges them on its own and keeps
them up to date.

It is a fork of [9M2PJU/9M2PJU-ESP32-C3-AdBlocker](https://github.com/9M2PJU/9M2PJU-ESP32-C3-AdBlocker).

**Web flasher:** <https://c3-adblocker-flasher.pages.dev>

## What this fork adds

- **Self-updating lists.** The board downloads the text lists straight from their maintainers,
  merges them in flash and removes duplicates. No prebuilt list is published in this
  repository, and no computer or CI job is needed to refresh them.
- **WiFi setup without typing the network name.** The captive portal lists the networks found
  nearby, with a **Rescan networks** button. Pick one and type the password. Hidden networks
  can still be typed by hand.
- **Status LED.** You can tell at a glance what the board is doing (see the table below).
- **Larger lists.** 350,830 unique domains with the default sources on a 4 MB board.
- **Three list formats:** hosts, one domain per line, and Adblock `||domain^`.
- **Safer updates.** The current list is removed only after every source has answered; an
  empty board retries every 10 minutes.

| LED (blue, GPIO8) | Meaning |
|---|---|
| Fast blinking | Setup portal is active |
| Slow blinking | Connecting to WiFi |
| Flash of 0.75 s | DNS request, blocked or allowed |
| Double blink | Block list update in progress |
| Off | Idle |

From the original project it keeps the web dashboard (per-client counters, client ban, custom
blocked domains, pause/resume, upstream DNS choice, WiFi power settings), TCP and UDP DNS,
IPv6 (AAAA) blocking and the optional DHCP server.

## Screenshots

Sample data.

| Web flasher | WiFi setup portal |
|---|---|
| <img src="images/web-flasher.png" alt="Web flasher page" width="420"> | <img src="images/setup-portal.png" alt="WiFi setup portal with the list of networks" width="300"> |

**Dashboard**

<img src="images/dashboard.png" alt="Web dashboard with counters, clients and custom domains" width="100%">

## Hardware

- **ESP32-C3 SuperMini** with 4 MB flash.
- A stable USB power source (phone charger or router USB port).
- Optional 3D-printable case:
  [`hardware/esp32-c3-supermini-enclosure.stl`](hardware/esp32-c3-supermini-enclosure.stl)
  (0.2 mm layers, 15 % infill, no supports; keep the antenna end clear).

The LED uses GPIO8, active low. Boards with an RGB LED on that pin (such as DevKitM-1) work,
but show no status light. To use another pin, build with `-DSTATUS_LED_PIN=<n>`.

## Installation

### A. Web flasher

1. Open <https://c3-adblocker-flasher.pages.dev> in Chrome or Edge on a computer.
2. Connect the board with a USB **data** cable.
3. Click **Connect**, choose the serial port, then **Install**.

### B. Release binary with esptool

1. Download `c3-adblocker-<version>.bin` from the
   [releases page](https://github.com/chinderdelis/esp32-c3-adblocker/releases).
2. Install esptool: `pip install esptool`
3. Find the port: `ls /dev/ttyACM*` (Linux), `ls /dev/cu.usbmodem*` (macOS), Device Manager
   (Windows).
4. For a first install, erase and write:

   ```bash
   esptool.py --chip esp32c3 --port /dev/ttyACM0 erase_flash
   esptool.py --chip esp32c3 --port /dev/ttyACM0 --baud 460800 \
     write_flash 0x0 c3-adblocker-<version>.bin
   ```

   To update a board that already runs this firmware, skip `erase_flash`: WiFi settings,
   password and block list are kept.

### C. Build from source

Requires [PlatformIO](https://platformio.org/).

```bash
git clone https://github.com/chinderdelis/esp32-c3-adblocker.git
cd esp32-c3-adblocker
cp src/secrets.example.h src/secrets.h   # leave the placeholders to use the setup portal
pio run -e c3-single -t upload
```

`tools/build_release.sh` builds the single release binary and the web flasher folder.

### Troubleshooting

- **No serial port:** try another cable (many only charge). On Linux, stop ModemManager
  (`sudo systemctl stop ModemManager`) and check you are in the `dialout` group.
- **Flashing does not start:** hold **BOOT** while plugging the board in, then retry.

## First start

1. After about 40 seconds the LED blinks fast. Join the open WiFi network
   **C3AdBlock-Setup** with a phone or computer.
2. Open <http://192.168.4.1>, choose your network and enter the password.
3. The board restarts, joins your WiFi and downloads the lists. This takes **about
   6 minutes**: the LED double-blinks and the board does **not** answer DNS meanwhile.
   It restarts by itself and starts blocking.
4. Open the dashboard at <http://c3adblock.local>. User `admin`; the password is generated on
   first start and printed on the serial console (115200 baud), on a line starting with
   `[cfg] dashboard password:`.

If the saved network is not found, the setup portal opens again and new settings replace the
old ones. While nobody is connected to the portal, the board retries the saved network every
3 minutes. Holding **BOOT** right after power-on also clears the WiFi settings.

## Using it

Reserve a fixed address for the board in your router, then either:

- set that address as DNS on a single device (reconnect its WiFi afterwards), or
- set it as DNS in the router's DHCP settings for the whole network.

A second public DNS server alongside the board lets devices bypass the blocking.

Test:

```bash
dig @<board-ip> doubleclick.net   # 0.0.0.0, blocked
dig @<board-ip> example.com       # real address
```

The board is meant for your local network. Do not expose port 53 to the internet.

## Block lists

Default sources:

| List | Maintainer |
|---|---|
| [Hagezi Multi PRO](https://github.com/hagezi/dns-blocklists) (ads, trackers, malware) | Hagezi |
| [StevenBlack hosts, porn variant](https://github.com/StevenBlack/hosts) (includes the base list) | Steven Black |

The lists belong to their maintainers and are subject to their own licenses; they are not
redistributed here.

To change them, put one or more URLs, separated by spaces (up to 8), in the dashboard's remote
update field. Lists are refreshed every 168 hours of continuous running (a restart resets the
count), or immediately with the update button.

A list update needs about 6 minutes without DNS, and if it fails after the old list has been
removed, the board forwards requests without blocking until a retry succeeds.

## How it works

Each blocked domain is stored in flash as a sorted 40-bit hash and found by binary search, so
RAM use does not grow with the list. A query also matches parent domains: blocking
`example.com` blocks `ads.example.com`. Because of the short hashes, a rare unrelated domain
could be blocked by mistake; custom lists much larger than the default also leave less room
during updates.

The `c3-single` layout has one application slot and about 2.75 MB of storage, so the
**firmware is updated over USB only**. Lists and settings are updated over WiFi.

## Roadmap

- [ ] Variant for the ESP32-C3 SuperMini with OLED display (release and web flasher)
- [ ] Allowlist
- [ ] Query log export
- [ ] MQTT telemetry (optional)

## Tests

```bash
python3 tools/test_build_blocklist.py       # list builder
tools/test_list_core.sh <list files...>     # firmware parser against the Python one
```

## Credits

- [9M2PJU](https://github.com/9M2PJU/9M2PJU-ESP32-C3-AdBlocker): the firmware this fork is
  built on.
- [s60sc/ESP32_AdBlocker](https://github.com/s60sc/ESP32_AdBlocker): the idea that inspired
  the original project.
- [Hagezi](https://github.com/hagezi/dns-blocklists) and
  [Steven Black](https://github.com/StevenBlack/hosts): the block lists.
- [ESP Web Tools](https://esphome.github.io/esp-web-tools/),
  [Arduino-ESP32](https://github.com/espressif/arduino-esp32) and
  [PlatformIO](https://platformio.org/).

This fork is maintained by [Antonino Albanese (chinderdelis)](https://github.com/chinderdelis).

## License

MIT, see [LICENSE](LICENSE).
