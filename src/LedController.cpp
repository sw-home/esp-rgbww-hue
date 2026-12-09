#include "LedController.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

#include "AppConfig.h"
#include "config.h"

LedController ledController;

namespace {

HSVCT toHsvct(const HsvColor& c) {
    return HSVCT(c.h, c.s, c.v, c.ct);
}

// The API uses 0..1023 per channel (as esp_rgbww_firmware did); RGBWWLed's
// Arduino build works with 0..RGBWW_CALC_MAXVAL and indexes its dim curve
// with these values, so they must be scaled down before use.
int toCalc(int v) {
    return (constrain(v, 0, LedController::RAW_MAX) * RGBWW_CALC_MAXVAL + LedController::RAW_MAX / 2) /
           LedController::RAW_MAX;
}

int fromCalc(int v) {
    return (constrain(v, 0, RGBWW_CALC_MAXVAL) * LedController::RAW_MAX + RGBWW_CALC_MAXVAL / 2) / RGBWW_CALC_MAXVAL;
}

ChannelOutput toCalc(const ChannelOutput& o) {
    return ChannelOutput(toCalc(o.r), toCalc(o.g), toCalc(o.b), toCalc(o.ww), toCalc(o.cw));
}

bool isDark(const ChannelOutput& o) {
    return o.r <= 0 && o.g <= 0 && o.b <= 0 && o.ww <= 0 && o.cw <= 0;
}

}  // namespace

void LedController::begin() {
    _rawTarget = ChannelOutput(0, 0, 0, 0, 0);
    _lastOnRaw = ChannelOutput(0, 0, 0, 0, 0);

    _led.init(PIN_RED, PIN_GREEN, PIN_BLUE, PIN_WW, PIN_CW, PWM_FREQUENCY);
    applyConfig();

    if (appConfig.color.startupColor == "last") {
        loadColor();
    }
    // Fade in from black like the original firmware.
    if (_rawMode) {
        _led.setRAW(ChannelOutput(0, 0, 0, 0, 0));
        _led.fadeRAW(toCalc(_rawTarget), 700, true);
    } else {
        HsvColor from = _target;
        from.v = 0;
        HSVCT f = toHsvct(from);
        HSVCT t = toHsvct(_target);
        _led.setHSV(f);
        _led.fadeHSV(t, 700, 1, true);
    }
}

void LedController::applyConfig() {
    const auto& c = appConfig.color;
    _led.colorutils.setBrightnessCorrection(c.briRed, c.briGreen, c.briBlue, c.briWw, c.briCw);
    _led.colorutils.setHSVcorrection(c.hsvRed, c.hsvYellow, c.hsvGreen, c.hsvCyan, c.hsvBlue, c.hsvMagenta);
    _led.colorutils.setColorMode((RGBWW_COLORMODE)c.outputMode);
    _led.colorutils.setHSVmodel((RGBWW_HSVMODEL)c.hsvModel);
    _led.colorutils.setWhiteTemperature(c.ctWw, c.ctCw);
    _led.refresh();
}

void LedController::loop() {
    _led.show();   // rate limited internally to RGBWW_UPDATEFREQUENCY

    if (_dirty && millis() - _changedAt > COLOR_SAVE_DELAY_MS && !_led.isAnimationActive()) {
        saveColor();
        _dirty = false;
    }
}

void LedController::markChanged() {
    _revision++;
    _dirty = true;
    _changedAt = millis();
}

void LedController::setHsv(const HsvColor& c, int fadeMs, bool queue, int direction) {
    _target = c;
    _target.h = constrain(c.h, 0.0f, 360.0f);
    _target.s = constrain(c.s, 0.0f, 100.0f);
    _target.v = constrain(c.v, 0.0f, 100.0f);
    _target.ct = constrain(c.ct, 0, 10000);
    _rawMode = false;
    if (_target.v > 0) _lastOnV = _target.v;

    HSVCT hsv = toHsvct(_target);
    if (fadeMs > 0) {
        _led.fadeHSV(hsv, fadeMs, direction, queue);
    } else {
        _led.setHSV(hsv, queue);
    }
    markChanged();
}

void LedController::setRaw(const ChannelOutput& out, int fadeMs, bool queue) {
    const int maxDuty = RAW_MAX;
    _rawTarget = ChannelOutput(constrain(out.r, 0, maxDuty), constrain(out.g, 0, maxDuty),
                               constrain(out.b, 0, maxDuty), constrain(out.ww, 0, maxDuty),
                               constrain(out.cw, 0, maxDuty));
    _rawMode = true;
    if (!isDark(_rawTarget)) _lastOnRaw = _rawTarget;

    if (fadeMs > 0) {
        _led.fadeRAW(toCalc(_rawTarget), fadeMs, queue);
    } else {
        _led.setRAW(toCalc(_rawTarget), queue);
    }
    markChanged();
}

void LedController::setPower(bool on, int fadeMs) {
    if (on == isOn()) return;
    if (_rawMode) {
        ChannelOutput out = on ? _lastOnRaw : ChannelOutput(0, 0, 0, 0, 0);
        if (on && isDark(out)) out = ChannelOutput(0, 0, 0, RAW_MAX, RAW_MAX);
        setRaw(out, fadeMs);
        return;
    }
    HsvColor c = _target;
    // setHsv() only records non-zero brightness, so switching off keeps _lastOnV.
    c.v = on ? (_lastOnV > 0 ? _lastOnV : 100) : 0;
    setHsv(c, fadeMs);
}

void LedController::setBrightness(float v, int fadeMs) {
    HsvColor c = _target;
    if (_rawMode) {
        // Leave raw mode: approximate the raw colour as white.
        c = HsvColor();
        c.ct = appConfig.color.ctWw;
    }
    c.v = v;
    setHsv(c, fadeMs);
}

void LedController::stop() {
    _led.clearAnimationQueue();
    _led.skipAnimation();
}

void LedController::testChannels() {
    const int m = RGBWW_CALC_MAXVAL;   // library scale
    const ChannelOutput black(0, 0, 0, 0, 0);
    const ChannelOutput seq[] = {ChannelOutput(m, 0, 0, 0, 0), ChannelOutput(0, m, 0, 0, 0),
                                 ChannelOutput(0, 0, m, 0, 0), ChannelOutput(0, 0, 0, m, 0),
                                 ChannelOutput(0, 0, 0, 0, m)};
    _led.setRAW(black);
    for (const auto& o : seq) {
        _led.fadeRAW(o, 1000, true);
        _led.fadeRAW(black, 1000, true);
    }
    // Return to the previous colour afterwards.
    if (_rawMode) {
        _led.fadeRAW(toCalc(_rawTarget), 1000, true);
    } else {
        HSVCT t = toHsvct(_target);
        _led.fadeHSV(t, 1000, 1, true);
    }
}

bool LedController::isOn() const {
    return _rawMode ? !isDark(_rawTarget) : _target.v > 0;
}

ChannelOutput LedController::currentOutput() {
    ChannelOutput o = _led.getCurrentOutput();
    return ChannelOutput(fromCalc(o.r), fromCalc(o.g), fromCalc(o.b), fromCalc(o.ww), fromCalc(o.cw));
}

HsvColor LedController::current() {
    HSVCT c = _led.getCurrentColor();
    HsvColor r;
    c.asRadian(r.h, r.s, r.v, r.ct);
    return r;
}

// --- persistence -----------------------------------------------------------

void LedController::loadColor() {
    File f = LittleFS.open(COLOR_FILE, "r");
    if (!f) return;
    JsonDocument doc;
    if (deserializeJson(doc, f)) {
        f.close();
        return;
    }
    f.close();
    _rawMode = doc["mode"] == "raw";
    _target.h = doc["h"] | 0.0f;
    _target.s = doc["s"] | 0.0f;
    _target.v = doc["v"] | 0.0f;
    _target.ct = doc["ct"] | 0;
    _lastOnV = doc["last_v"] | 100.0f;
    _rawTarget = ChannelOutput(doc["r"] | 0, doc["g"] | 0, doc["b"] | 0, doc["ww"] | 0, doc["cw"] | 0);
    _lastOnRaw = _rawTarget;
}

void LedController::saveColor() {
    JsonDocument doc;
    doc["mode"] = _rawMode ? "raw" : "hsv";
    doc["h"] = _target.h;
    doc["s"] = _target.s;
    doc["v"] = _target.v;
    doc["ct"] = _target.ct;
    doc["last_v"] = _lastOnV;
    doc["r"] = _rawTarget.r;
    doc["g"] = _rawTarget.g;
    doc["b"] = _rawTarget.b;
    doc["ww"] = _rawTarget.ww;
    doc["cw"] = _rawTarget.cw;
    File f = LittleFS.open(COLOR_FILE, "w");
    if (!f) return;
    serializeJson(doc, f);
    f.close();
}

// --- Hue conversions -------------------------------------------------------

uint8_t LedController::toHueBri(float v) {
    if (v <= 0) return 0;
    int bri = lroundf(v * 254.0f / 100.0f);
    return constrain(bri, 1, 254);
}

float LedController::fromHueBri(int bri) {
    return constrain(bri, 0, 254) * 100.0f / 254.0f;
}

float LedController::fromHueHue(long hue) {
    return constrain(hue, 0L, 65535L) * 360.0f / 65535.0f;
}

uint16_t LedController::toHueHue(float h) {
    return (uint16_t)lroundf(constrain(h, 0.0f, 360.0f) * 65535.0f / 360.0f);
}

float LedController::fromHueSat(int sat) {
    return constrain(sat, 0, 254) * 100.0f / 254.0f;
}

uint8_t LedController::toHueSat(float s) {
    return (uint8_t)lroundf(constrain(s, 0.0f, 100.0f) * 254.0f / 100.0f);
}

int LedController::miredToKelvin(int mired) {
    mired = constrain(mired, 153, 500);
    return 1000000 / mired;
}

int LedController::kelvinToMired(int kelvin) {
    if (kelvin <= 0) return 366;   // ~2700K default white
    return constrain(1000000 / kelvin, 153, 500);
}

void LedController::xyToHs(float x, float y, float& h, float& s) {
    if (y <= 0.0001f) y = 0.0001f;
    // CIE xyY (Y = 1) -> XYZ -> linear sRGB (wide gamut D65, Philips reference)
    float Y = 1.0f;
    float X = (Y / y) * x;
    float Z = (Y / y) * (1.0f - x - y);
    float r = X * 1.656492f - Y * 0.354851f - Z * 0.255038f;
    float g = -X * 0.707196f + Y * 1.655397f + Z * 0.036152f;
    float b = X * 0.051713f - Y * 0.121364f + Z * 1.011530f;
    r = max(r, 0.0f);
    g = max(g, 0.0f);
    b = max(b, 0.0f);
    float mx = max(r, max(g, b));
    float mn = min(r, min(g, b));
    if (mx <= 0) {
        h = 0;
        s = 0;
        return;
    }
    float d = mx - mn;
    s = d / mx * 100.0f;
    // The conversion matrix leaves D65 white at ~8 % saturation; treat
    // near-neutral points as white so the white channels are used.
    if (s < 10.0f) {
        h = 0;
        s = 0;
        return;
    }
    if (d <= 0) {
        h = 0;
    } else if (mx == r) {
        h = 60.0f * fmodf((g - b) / d, 6.0f);
    } else if (mx == g) {
        h = 60.0f * ((b - r) / d + 2.0f);
    } else {
        h = 60.0f * ((r - g) / d + 4.0f);
    }
    if (h < 0) h += 360.0f;
}

void LedController::hsToXy(float h, float s, float& x, float& y) {
    // HSV (v = 1) -> RGB 0..1
    s = constrain(s, 0.0f, 100.0f) / 100.0f;
    h = fmodf(constrain(h, 0.0f, 360.0f), 360.0f) / 60.0f;
    float c = s, xx = c * (1.0f - fabsf(fmodf(h, 2.0f) - 1.0f)), m = 1.0f - c;
    float r = 0, g = 0, b = 0;
    switch ((int)h) {
        case 0: r = c; g = xx; break;
        case 1: r = xx; g = c; break;
        case 2: g = c; b = xx; break;
        case 3: g = xx; b = c; break;
        case 4: r = xx; b = c; break;
        default: r = c; b = xx; break;
    }
    r += m;
    g += m;
    b += m;
    // RGB -> XYZ (wide gamut D65, Philips reference; inverse of xyToHs)
    float X = r * 0.664511f + g * 0.154324f + b * 0.162028f;
    float Y = r * 0.283881f + g * 0.668433f + b * 0.047685f;
    float Z = r * 0.000088f + g * 0.072310f + b * 0.986039f;
    float sum = X + Y + Z;
    if (sum <= 0) {
        x = 0.3127f;
        y = 0.3290f;
        return;
    }
    x = X / sum;
    y = Y / sum;
}
