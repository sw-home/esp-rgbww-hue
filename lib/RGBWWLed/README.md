# RGBWWLibrary
Library for esp8266 to control LEDs via PWM. Allows for different color spaces (RGBW, HSV) and color correction

---
**Vendored copy for esp-rgbww-hue** (upstream commit cf3e94b). Local changes:
- `RGBWWLedOutput.h/.cpp`: define `RGBWW_ARDUINO_MAXDUTY` and set `analogWriteRange()`
  so the Arduino PWM path compiles and uses the full 10 bit range.
- `RGBWWLedColor.cpp`: fix cold white calculation in RGBWWCW mode.
- `RGBWWLedAnimation.cpp`: rewrite `x = c ? x*=-1 : x` as `x = c ? -x : x` (same result, no sequence-point warning).
