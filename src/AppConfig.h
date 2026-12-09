/**
 * Persistent application configuration (LittleFS, JSON).
 *
 * The JSON layout follows the /config API of esp_rgbww_firmware so that
 * existing tooling keeps working; Hue specific settings live under "hue".
 */
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include "config.h"

struct AppConfig {
    struct {
        String deviceName;          // hostname / mDNS name, empty = auto
    } general;

    struct {
        bool secured = DEFAULT_AP_SECURED;
        String password = DEFAULT_AP_PASSWORD;
    } ap;

    struct {
        bool secured = DEFAULT_API_SECURED;
        String password = DEFAULT_API_PASSWORD;
    } security;

    struct {
        uint8_t outputMode = DEFAULT_COLOR_OUTPUTMODE;
        uint8_t hsvModel = 0;
        float hsvRed = 0, hsvYellow = 0, hsvGreen = 0;
        float hsvCyan = 0, hsvBlue = 0, hsvMagenta = 0;
        uint8_t briRed = 100, briGreen = 100, briBlue = 100;
        uint8_t briWw = 100, briCw = 100;
        int ctWw = DEFAULT_COLORTEMP_WW;
        int ctCw = DEFAULT_COLORTEMP_CW;
        String startupColor = "last";   // "last" or "off"
    } color;

    struct {
        bool enabled = true;
        String name = DEFAULT_HUE_NAME;
    } hue;

    void load();
    bool save() const;
    void reset();

    void toJson(JsonObject root, bool includeSecrets = false) const;
    // Applies the keys present in `root`; returns true if anything changed.
    bool updateFromJson(JsonObjectConst root);

    String hostname() const;
    String apSsid() const;
};

extern AppConfig appConfig;
