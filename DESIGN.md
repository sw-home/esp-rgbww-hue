# Design memo: firmware port and Hue integration

Status: implemented and running on the controller (firmware 1.0.0).
Scope: why the firmware was ported, how fauxmoESP and RGBWWLed are integrated, and the
design decisions taken along the way. Build and usage instructions are in [README.md](README.md).

## 1. Background and goal

The esp_rgbww_controller board (ESP8266, five PWM channels) ran esp_rgbww_firmware, in
its verybadsoldier fork (Sming 3.5.1, RGBWWLed 0.8.1). The goal was to make the LED stripe
controllable by Amazon Alexa as a Philips Hue light using
[fauxmoESP](https://github.com/vintlabs/fauxmoESP).

## 2. Port instead of merge

esp_rgbww_firmware is built on the Sming framework. fauxmoESP depends on the Arduino core
(`ESP8266WiFi`, `WiFiUdp`, `MD5Builder`) and on ESPAsyncTCP. The two frameworks bring their
own SDK wrappers, network stacks and startup code and cannot be linked into one image.

Options considered:

| Option | Assessment |
|---|---|
| Re-implement the Hue protocol inside the Sming firmware | Does not use fauxmoESP; requires an obsolete Sming toolchain (NONOS SDK, esp-open-sdk) that is hard to build on current macOS |
| Port fauxmoESP to Sming | Rewrites most of the library (async TCP, UDP, WiFi events); ongoing divergence from upstream |
| **Port the firmware to Arduino/PlatformIO and use fauxmoESP unchanged** | Chosen. The firmware's own logic is small (about 1,800 lines), and its colour engine RGBWWLed already has an Arduino build path |

Result: an Arduino/PlatformIO project (`espressif8266@4.2.1`, Arduino core 3.1.2) that keeps
the hardware behaviour and the JSON API of the original and adds Hue emulation.

## 3. Architecture

```
main.cpp          setup/loop, OTA (ArduinoOTA + HTTP upload), GPIO16 reset
AppConfig         configuration in LittleFS (/config.json), JSON layout of the original /config
LedController     wraps RGBWWLed: target state, power on/off, persistence, Hue unit conversion
Networking        station mode, setup AP with captive DNS, mDNS, WiFi scan
WebApi            HTTP API on port 80 (ESPAsyncWebServer), catch-all forwards to HueBridge
HueBridge         fauxmoESP integration and the Hue light endpoints
WebPage.h         built-in control page (served from flash)
```

Everything runs in one cooperative `loop()`; there is no RTOS task separation. The web
server and fauxmoESP's UDP handling are asynchronous (ESPAsyncTCP) or polled from `loop()`.

## 4. fauxmoESP integration

### 4.1 Shared web server on port 80

Third-generation Echo devices only talk to Hue bridges on port 80, which the JSON API
also needs. fauxmoESP is therefore run in external-server mode (`createServer(false)`,
`setPort(80)`), and the application's ESPAsyncWebServer forwards unmatched requests to it
from the not-found handler.

fauxmoESP writes its responses directly to the TCP connection. ESPAsyncWebServer 3.x then
sends a fallback `501` if the handler set no response. To prevent that, the request is
paused (`request->pause()`) after fauxmoESP has answered, and the connection is closed
gracefully once the queued data is sent. fauxmoESP's response announces
`Connection: close`, so this matches what the client expects.

### 4.2 Division of responsibilities

| Request | Handled by | Reason |
|---|---|---|
| SSDP `M-SEARCH` (UDP 1900) | fauxmoESP | Unchanged library behaviour |
| `GET /description.xml` | fauxmoESP | Unchanged |
| `POST /api` (pairing) | fauxmoESP | Unchanged |
| `GET /api/<user>/lights` (list) | fauxmoESP | Unchanged; Alexa accepts the short list format |
| `GET /api/<user>/lights/1` | HueBridge | fauxmoESP reports fixed colour values |
| `PUT /api/<user>/lights/1/state` | HueBridge | See 4.3 |
| Unknown light id | HueBridge | fauxmoESP does not bounds-check light ids |

fauxmoESP's internal on/brightness state is kept in sync with `setState()`, so its own
responses (list, description) stay consistent.

### 4.3 Why state requests are answered locally

The first integration passed state changes through to fauxmoESP. On/off worked, but after
brightness and colour commands Alexa reported that the device had a problem. Analysis:

- fauxmoESP confirms only `on`, e.g. `[{"success":{"/lights/1/state/on":true}}]`. A real
  Hue bridge confirms every attribute that was set (`bri`, `hue`, `sat`, `xy`, `ct`,
  `transitiontime`).
- Its light object always reports `hue 0`, `sat 0`, `ct 500`, `xy [0,0]`.
- The request log shows that Alexa reads the light twice immediately after every command.
  It verifies the result, and the fixed values never matched the requested colour.

HueBridge now confirms each attribute and returns the actual state (brightness, hue,
saturation, xy, colour temperature, colour mode). This also avoids two library defects:
the hue/ct-to-RGB conversion allocates with `new[]` on every command and never frees,
and state requests for unknown light ids index past the device vector.

The device identity (name, `uniqueid`, `modelid`, `productname`) is kept identical to
fauxmoESP's, so an Echo that discovered the light before the change still recognises it.

### 4.4 Colour mapping

Hue values are applied as native HSV + colour temperature instead of fauxmoESP's RGB
approximation, so white uses the white channels:

| Hue attribute | Mapping |
|---|---|
| `bri` 1..254 | brightness 0..100 %; `bri` 0 or `on:false` switches off and keeps the last brightness |
| `hue` 0..65535, `sat` 0..254 | hue 0..360°, saturation 0..100 % |
| `xy` | converted to hue/saturation (Philips wide-gamut matrix); near-neutral points (< 10 % saturation) become white |
| `ct` 153..500 mired | saturation 0, colour temperature in Kelvin |
| `transitiontime` | fade time in 1/10 s; default 400 ms |

### 4.5 Diagnostics

`GET /hue/log` returns the last 12 Hue requests and responses. It was used to confirm the
Alexa behaviour in 4.3 and is kept for future troubleshooting; memory use is bounded.

## 5. RGBWWLed

RGBWWLed is vendored in `lib/RGBWWLed` (upstream commit `cf3e94b`), because its Arduino path
needed fixes and the upstream repository is no longer maintained:

- `RGBWW_ARDUINO_MAXDUTY` was referenced but never defined; the Arduino build did not compile.
- Arduino core 3.x defaults `analogWrite` to 8 bit; the library expects 10 bit, so
  `analogWriteRange(1023)` is set.
- In RGBWWCW mode the cold white value was computed as `w * (1 - factor)` with a factor
  scaled to 0..255, which is negative. Fixed; not used with the current stripe (output mode 1).
- `x = c ? x *= -1 : x` patterns rewritten as `x = c ? -x : x` (same result, no warning).

In the Arduino build RGBWWLed computes with 8 bit per channel (Sming used 10 bit) and indexes
a 256-entry dimming curve with channel values. The API keeps the original 0..1023 range for
raw values and scales internally; values above 255 reaching the library would read past
the curve table. This was found during on-device testing and fixed.

## 6. Compatibility with the original firmware

Kept: pin mapping (R13 G12 B14 WW5 CW4), 339 Hz PWM, output modes, HSV model and brightness
corrections, start-up fade to the last colour, GPIO16 reset (10 kΩ pull-up R8 on the board,
verified in the schematic), setup access point `RGBWW<chipid>`, optional API basic auth, and
the endpoints `/info`, `/color`, `/config`, `/networks`, `/scan_networks`, `/connect`,
`/system`, `/update`, `/ping`.

Deliberate deviations:

| Area | Decision |
|---|---|
| `/color` response | Adds `target` (the value set) next to `hsv` (the in-flight value during a fade). The control page uses `target`; showing the in-flight value made the sliders jump back |
| `/update` | Multipart firmware upload instead of OTA from a URL. The original update server distributes Sming images, which must not be flashed onto this firmware |
| `/on`, `/off`, `/toggle` | Added for simple integrations |
| Configuration | Hue settings added under `hue`; MQTT, sync and static IP not ported |

Not ported: MQTT, TCP/UDP control, clock and colour sync, the SPIFFS web app.

## 7. Web interface

A compact control page is compiled into the firmware: power, colour, brightness,
temperature, Hue name and enable switch, WiFi status and setup, device info.

The AngularJS web app of the verybadsoldier fork was evaluated. It would be technically
feasible (it uses the same endpoints and fits in LittleFS), but it cannot show the Hue
settings and would display MQTT, sync and static-IP options that have no effect. The
built-in page was kept because it matches the actual feature set.

The page is stored in flash (`PROGMEM`) and must be sent with the length-based
`send(code, type, const uint8_t*, len)` overload, which reads flash with `memcpy_P`.
Passing it as a plain `char*` crashed and rebooted the controller on every page load.

## 8. Migration on the device

- **WiFi credentials** are stored by the ESP8266 SDK in the last flash sectors. The new
  firmware is written at 0x0 without erasing the flash and calls `WiFi.begin()` without
  arguments, so the controller reconnected without setup. The IP address changed because
  the DHCP client identity changed; a DHCP reservation is recommended.
- **Settings** are not migrated (different file system). The original configuration was
  read over HTTP and kept locally (not in the repository); the relevant values (output mode
  1, pin mapping) are the defaults of this firmware.
- **Flash backup**: a full 4 MB read-back was attempted but repeatedly stalled on the serial
  link (corruption at 460800 baud, hangs at 115200). The firmware was written without a full
  backup, with the user's agreement. Writes are acknowledged per block and verified by MD5,
  the ROM bootloader cannot be overwritten, and the original firmware remains available
  from the fork's releases.
- **Flashing**: the board has no auto-reset circuit (the adapter is wired RX/TX/GND only).
  Serial flashing needs PROG + RST by hand and 115200 baud. esptool must still perform the
  bootloader sync: `upload_resetmethod = nodemcu` (`--before default_reset --after
  hard_reset`, the same flags as the Arduino IDE) works, because the reset toggles have no
  effect without DTR/RTS wired. Unknown values such as `no_reset` make PlatformIO fall back to
  `--before no_reset_no_sync`, which skips the sync, so the first command times out with
  "Timed out waiting for packet header". `--after no_reset` must not be used either: it
  makes esptool exit the flasher stub, after which the chip stopped responding. After the
  first serial flash, updates can be done over WiFi (`/update` or ArduinoOTA).
- **WiFi setup over USB**: the setup AP is unreliable while the station keeps retrying a
  network it cannot find, because the shared radio hops channels during the scans. Clients
  then often get no IP address. Therefore station retries are paused once the AP is up and
  the stored network is retried every `WIFI_RETRY_INTERVAL_MS` (10 min, one 60 s attempt,
  postponed while an AP client is connected). New credentials from the page or console are
  tried at once. The pause uses `wifi_station_disconnect()`, not `WiFi.disconnect()`, which
  would erase the stored credentials. The serial console (`wifi <ssid> <password>`) remains
  a fallback that does not need the AP.
- **Several APs with the same SSID**: the SDK does not prefer the strongest BSSID. After
  an OTA restart the controller repeatedly associated with a distant AP of the network
  (-94 dBm) and never got a DHCP lease, while a hard reset picked the near one (-61 dBm).
  The firmware therefore disables the SDK auto-connect, scans first and connects to the
  strongest BSSID of the stored SSID. The BSSID is applied to the current config only
  (`WiFi.persistent(false)`), so the stored credentials stay unlocked and every boot or retry
  chooses again.
- **Empty password on "Connect"**: the page pre-fills the stored SSID. An empty password
  for the stored SSID keeps the stored password instead of overwriting it.

## 9. Known limitations

- Only Alexa is supported. The Philips Hue app and real Hue bridges cannot pair, because
  fauxmoESP implements no link button, bridge configuration or HTTPS endpoints.
- With the current RGB + warm white stripe (output mode 1), colour temperature has no
  visible effect. Blending RGB white for cool tones was offered and deferred; with an
  RGB + WW + CW stripe set output mode 3 (RGBWWCW) and colour temperature works natively.
- One Hue light per controller.
- The HTTP API is unauthenticated by default; the Hue endpoints are always unauthenticated
  (Alexa does not support authentication).

## 10. Verification performed

- Build without warnings in project code (one upstream switch warning remains).
- On the device: JSON API, colour persistence across restart, OTA upload, SSDP discovery
  response, Hue pairing, list, light state, every state attribute, invalid light id, page load.
- With an Echo: discovery, on/off, brightness and colour commands; request log reviewed,
  no error reported by Alexa after the change in 4.3.
- Host test of the xy and brightness conversions.

## 11. Possible next steps

- Cool white blending for RGB + WW stripes, or switch to an RGB + WW + CW stripe (mode 3).
- MQTT, if integration with a home automation system is needed.
- Static IP configuration in the control page.
- Automated tests for the Hue request handling (host build of HueBridge with a mocked LED controller).
