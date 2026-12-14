# esp-rgbww-hue

Firmware for the [esp_rgbww_controller](https://github.com/patrickjahns/esp_rgbww_controller)
board (ESP8266, five PWM channels: R, G, B, warm white, cold white) that makes the LED stripe
discoverable and controllable as a Philips Hue light by Amazon Alexa.

It is an Arduino/PlatformIO port of [esp_rgbww_firmware](https://github.com/patrickjahns/esp_rgbww_firmware)
combined with [fauxmoESP](https://github.com/vintlabs/fauxmoESP). The original firmware is
built on the Sming framework, fauxmoESP on the Arduino core; the two cannot be linked into
one image, so the firmware's functionality was ported to Arduino. Background and design
decisions are documented in [DESIGN.md](DESIGN.md).

## What is kept from esp_rgbww_firmware

| Area | Behaviour |
|---|---|
| Hardware | Pins R=13, G=12, B=14, WW=5, CW=4, 339 Hz PWM, 10 bit resolution |
| Colour engine | RGBWWLed library (HSV + colour temperature, fades, queue, brightness/HSV correction, output modes RGB/RGBWW/RGBCW/RGBWWCW) |
| Startup | Fades in to the last colour (`color.startup_color`: `last` or `off`) |
| Reset | GPIO16 (CLR button) held low at boot resets config and WiFi credentials |
| Setup | Access point `RGBWW<chipid>` when no WiFi connection after 60 s (open by default, captive portal). While it is active, the stored network is retried only every 10 min (postponed while a client is connected to the AP), so the AP stays usable |
| JSON API | `/info`, `/color`, `/config`, `/networks`, `/scan_networks`, `/connect`, `/system`, `/update`, `/ping` |
| Security | Optional HTTP basic auth on the API (user `admin`), same config keys as the original |

Not ported: MQTT, TCP/UDP control, clock/colour sync and the SPIFFS web app. A small
control page is built in at `http://<device>/`.

## Hue / Alexa

- fauxmoESP answers SSDP discovery and the Hue REST API on **port 80**, shared with the
  JSON API (required by third generation Echo devices).
- Hue `on`, `bri`, `hue`/`sat`, `xy`, `ct` and `transitiontime` are applied as native
  HSV + colour temperature, so white uses the white channels instead of mixed RGB.
- The device name defaults to `LED Stripe`; change it on the control page or with
  `POST /config {"hue":{"name":"Kitchen"}}`, then ask Alexa to discover devices again.

Limitation: fauxmoESP emulates the part of the Hue bridge API that Alexa uses. The
Philips Hue app and a real Hue bridge cannot pair with it (no link button, bridge config
or HTTPS endpoints).

## Build and flash

Requires Python 3. PlatformIO is installed into a local virtualenv:

```sh
python3 -m venv .venv && .venv/bin/pip install platformio
.venv/bin/pio run                       # build
.venv/bin/pio run -t upload             # flash over USB (port auto-detected)
.venv/bin/pio device monitor            # serial log, 115200 baud
```

Over the air, once this firmware is running:

```sh
.venv/bin/pio run -e rgbww_ota -t upload --upload-port <ip>
# or upload .pio/build/rgbww/firmware.bin:
curl -F "firmware=@.pio/build/rgbww/firmware.bin" http://<ip>/update
```

For a USB flash, put the board into flash mode first: hold PROG, press and release RST,
release PROG. After flashing, press RST once to boot. The board has no auto-reset circuit.
Use 115200 baud; higher rates corrupted data on the test setup. Keep
`upload_resetmethod = nodemcu` in `platformio.ini`: other values can make esptool skip the
bootloader sync (see DESIGN.md, section 8). If the upload reports "Resource busy", close any
other serial monitor (e.g. the Arduino IDE's) that has the port open.

To check the boot mode, read the port at 74880 baud while pressing RST:
`boot mode:(1,x)` is flash mode, `(3,x)` is a normal boot.

### Versioning

**Bump `FW_VERSION` in `include/config.h` with every functional change** (semantic
versioning: patch for fixes, minor for new features). The git revision is added
automatically by `scripts/version.py` and shown as `git_version` in `/info`, on the control
page and in the boot log, e.g. `1.1.0 (d297d7c)`. A `-dirty` suffix means the firmware was
built from uncommitted changes; commit before flashing a build that should stay on the device.

### Serial console

`.venv/bin/pio device monitor` (115200 baud) accepts these commands:

| Command | Effect |
|---|---|
| `wifi <ssid> <password>` | Connect and store credentials (quote the SSID if it contains spaces) |
| `scan` | List networks in range with signal strength and channel |
| `status` | Connection state, stored SSID, IP address, last error |
| `forget` | Erase stored WiFi credentials |
| `restart` | Reboot |

Failed connections are logged as `[wifi] disconnected, reason N`: 201 = SSID not found
(check the stored SSID with `status`), 15/204 = wrong password or WPA3-only network,
2 = authentication expired (weak signal, MAC filter).

After the first flash, prefer OTA (`/update`) - it does not need the serial adapter.

WiFi credentials stored in the ESP8266 SDK area by the previous firmware are reused, so a
controller that was already on the network normally reconnects without setup.

The default hostname is `rgbww-<chip id>` (e.g. `rgbww-a1b2c3.local`, shown in `/info`); set
`general.device_name` in `/config` to change it (takes effect after a restart).

## JSON API examples

Raw channel values use 0..1023 like the original firmware (internally 8 bit).

```sh
curl http://<ip>/color
curl -X POST http://<ip>/color -H 'Content-Type: application/json' \
     -d '{"hsv":{"h":30,"s":100,"v":80},"t":1000}'          # fade to orange in 1 s
curl -X POST http://<ip>/color -d '{"hsv":{"s":0,"ct":2700,"v":60},"cmd":"solid"}'
curl -X POST http://<ip>/color -d '{"raw":{"r":0,"g":0,"b":0,"ww":1023,"cw":0}}'
curl -X POST http://<ip>/toggle                                # also /on, /off
curl -X POST http://<ip>/system -d '{"cmd":"test_channels"}'   # restart | reset | stop
curl -X POST http://<ip>/connect -d '{"ssid":"[SSID]","password":"[PASSWORD]"}'
```

## Project layout

```
include/config.h      pins, defaults, timings
src/main.cpp          setup/loop, OTA, reset pin
src/AppConfig.*       persistent configuration (LittleFS /config.json)
src/LedController.*   RGBWWLed wrapper, power, colour persistence, Hue unit conversions
src/Networking.*      station, setup AP, captive DNS, mDNS, scan
src/HueBridge.*       fauxmoESP integration
src/WebApi.*          HTTP API and routing
src/WebPage.h         built-in control page
lib/RGBWWLed          vendored RGBWWLed with Arduino fixes (see its README)
```

## Licences

esp_rgbww_firmware is GPL-3.0, RGBWWLed LGPL-3.0, fauxmoESP MIT. As a port of
esp_rgbww_firmware, this project is distributed under GPL-3.0.
