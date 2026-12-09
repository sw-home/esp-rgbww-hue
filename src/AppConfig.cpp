#include "AppConfig.h"

#include <LittleFS.h>

AppConfig appConfig;

namespace {

// Copies v into field if v holds a value of a compatible type.
template <typename T>
void assignIf(JsonVariantConst v, T& field, bool& changed) {
    if (v.isNull() || !v.is<T>()) return;
    T value = v.as<T>();
    if (!(value == field)) {
        field = value;
        changed = true;
    }
}

}  // namespace

void AppConfig::load() {
    File f = LittleFS.open(CONFIG_FILE, "r");
    if (!f) {
        Serial.println(F("[config] no config file, using defaults"));
        return;
    }
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) {
        Serial.printf("[config] parse error: %s, using defaults\n", err.c_str());
        return;
    }
    updateFromJson(doc.as<JsonObjectConst>());
}

bool AppConfig::save() const {
    JsonDocument doc;
    toJson(doc.to<JsonObject>(), true);
    File f = LittleFS.open(CONFIG_FILE, "w");
    if (!f) {
        Serial.println(F("[config] cannot write config file"));
        return false;
    }
    serializeJson(doc, f);
    f.close();
    return true;
}

void AppConfig::reset() {
    *this = AppConfig();
    LittleFS.remove(CONFIG_FILE);
    LittleFS.remove(COLOR_FILE);
}

void AppConfig::toJson(JsonObject root, bool includeSecrets) const {
    root["general"]["device_name"] = general.deviceName;
    root["general"]["pin_config"] = String(PIN_RED) + "," + PIN_GREEN + "," + PIN_BLUE + "," + PIN_WW + "," + PIN_CW;

    JsonObject jap = root["network"]["ap"].to<JsonObject>();
    jap["ssid"] = apSsid();
    jap["secured"] = ap.secured;
    if (includeSecrets) jap["password"] = ap.password;

    root["security"]["api_secured"] = security.secured;
    if (includeSecrets) root["security"]["api_password"] = security.password;

    JsonObject c = root["color"].to<JsonObject>();
    c["outputmode"] = color.outputMode;
    c["startup_color"] = color.startupColor;
    JsonObject hsv = c["hsv"].to<JsonObject>();
    hsv["model"] = color.hsvModel;
    hsv["red"] = color.hsvRed;
    hsv["yellow"] = color.hsvYellow;
    hsv["green"] = color.hsvGreen;
    hsv["cyan"] = color.hsvCyan;
    hsv["blue"] = color.hsvBlue;
    hsv["magenta"] = color.hsvMagenta;
    JsonObject bri = c["brightness"].to<JsonObject>();
    bri["red"] = color.briRed;
    bri["green"] = color.briGreen;
    bri["blue"] = color.briBlue;
    bri["ww"] = color.briWw;
    bri["cw"] = color.briCw;
    c["colortemp"]["ww"] = color.ctWw;
    c["colortemp"]["cw"] = color.ctCw;

    root["hue"]["enabled"] = hue.enabled;
    root["hue"]["name"] = hue.name;
}

bool AppConfig::updateFromJson(JsonObjectConst root) {
    bool changed = false;

    assignIf(root["general"]["device_name"], general.deviceName, changed);

    assignIf(root["network"]["ap"]["secured"], ap.secured, changed);
    assignIf(root["network"]["ap"]["password"], ap.password, changed);

    assignIf(root["security"]["api_secured"], security.secured, changed);
    assignIf(root["security"]["api_password"], security.password, changed);

    JsonObjectConst c = root["color"];
    assignIf(c["outputmode"], color.outputMode, changed);
    assignIf(c["startup_color"], color.startupColor, changed);
    assignIf(c["hsv"]["model"], color.hsvModel, changed);
    assignIf(c["hsv"]["red"], color.hsvRed, changed);
    assignIf(c["hsv"]["yellow"], color.hsvYellow, changed);
    assignIf(c["hsv"]["green"], color.hsvGreen, changed);
    assignIf(c["hsv"]["cyan"], color.hsvCyan, changed);
    assignIf(c["hsv"]["blue"], color.hsvBlue, changed);
    assignIf(c["hsv"]["magenta"], color.hsvMagenta, changed);
    assignIf(c["brightness"]["red"], color.briRed, changed);
    assignIf(c["brightness"]["green"], color.briGreen, changed);
    assignIf(c["brightness"]["blue"], color.briBlue, changed);
    assignIf(c["brightness"]["ww"], color.briWw, changed);
    assignIf(c["brightness"]["cw"], color.briCw, changed);
    assignIf(c["colortemp"]["ww"], color.ctWw, changed);
    assignIf(c["colortemp"]["cw"], color.ctCw, changed);

    assignIf(root["hue"]["enabled"], hue.enabled, changed);
    assignIf(root["hue"]["name"], hue.name, changed);

    // Sanitise values that would break the colour engine or the network.
    if (color.outputMode > 3) color.outputMode = DEFAULT_COLOR_OUTPUTMODE;
    if (color.hsvModel > 2) color.hsvModel = 0;
    if (hue.name.isEmpty()) hue.name = DEFAULT_HUE_NAME;
    if (ap.password.length() < 8) ap.password = DEFAULT_AP_PASSWORD;
    return changed;
}

String AppConfig::hostname() const {
    if (!general.deviceName.isEmpty()) {
        String h;
        for (char ch : general.deviceName) {
            if (isalnum(ch) || ch == '-') h += ch;
            else if (ch == ' ' || ch == '_') h += '-';
        }
        if (!h.isEmpty()) return h;
    }
    return String("rgbww-") + String(ESP.getChipId(), HEX);
}

String AppConfig::apSsid() const {
    return String(DEFAULT_AP_SSIDPREFIX) + ESP.getChipId();
}
