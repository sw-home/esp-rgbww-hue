/**
 * LED control on top of RGBWWLed: colour state, power handling,
 * persistence of the last colour and conversions for the Hue API.
 *
 * API units (same as esp_rgbww_firmware /color):
 *   h 0..360 degrees, s 0..100 %, v 0..100 %, ct Kelvin (0 = default white)
 *   raw channels 0..1023
 */
#pragma once

#include <Arduino.h>
#include <RGBWWLed.h>

struct HsvColor {
    float h = 0, s = 0, v = 0;
    int ct = 0;
};

class LedController {
public:
    static constexpr int RAW_MAX = 1023;   // API scale for raw channel values

    void begin();
    void applyConfig();
    void loop();

    void setHsv(const HsvColor& c, int fadeMs, bool queue = false, int direction = 1);
    void setRaw(const ChannelOutput& out, int fadeMs, bool queue = false);
    void setPower(bool on, int fadeMs);
    void setBrightness(float v, int fadeMs);
    void stop();
    void testChannels();

    bool isOn() const;
    // Brightness (0..100 %) that switching on restores.
    float lastOnBrightness() const { return _lastOnV; }
    bool isRawMode() const { return _rawMode; }
    // Last commanded colour (the fade target), not the in-flight value.
    const HsvColor& target() const { return _target; }
    HsvColor current();
    // Current channel output in API scale (0..RAW_MAX).
    ChannelOutput currentOutput();

    // Monotonic counter that changes whenever the target state changes.
    uint32_t revision() const { return _revision; }

    // --- Hue unit conversions ---
    static uint8_t toHueBri(float v);                 // 0..100 % -> 1..254
    static float fromHueBri(int bri);                 // 0..254 -> 0..100 %
    static float fromHueHue(long hue);                // 0..65535 -> degrees
    static uint16_t toHueHue(float h);
    static float fromHueSat(int sat);                 // 0..254 -> %
    static uint8_t toHueSat(float s);
    static int miredToKelvin(int mired);
    static int kelvinToMired(int kelvin);
    // CIE xy (Hue gamut) -> hue/saturation in API units.
    static void xyToHs(float x, float y, float& h, float& s);
    // Hue/saturation in API units -> CIE xy (inverse of xyToHs).
    static void hsToXy(float h, float s, float& x, float& y);

private:
    RGBWWLed _led;
    HsvColor _target;
    ChannelOutput _rawTarget;
    bool _rawMode = false;
    float _lastOnV = 100;       // brightness to restore when switched on
    ChannelOutput _lastOnRaw;
    uint32_t _revision = 0;
    bool _dirty = false;
    unsigned long _changedAt = 0;

    void markChanged();
    void loadColor();
    void saveColor();
};

extern LedController ledController;
