/**
 * esp-rgbww-hue - compile time defaults.
 *
 * Hardware values match the esp_rgbww_controller board and the defaults of
 * the original esp_rgbww_firmware (RGBWWCtrl.h).
 */
#pragma once

#define FW_NAME "esp-rgbww-hue"
// Bump on every functional change (see README, "Versioning").
#define FW_VERSION "1.1.0"
// Git revision, set by scripts/version.py.
#ifndef FW_BUILD
#define FW_BUILD "unknown"
#endif

// --- Hardware (esp_rgbww_controller) ---------------------------------------
#define PIN_RED 13
#define PIN_GREEN 12
#define PIN_BLUE 14
#define PIN_WW 5
#define PIN_CW 4
#define PWM_FREQUENCY 339

// Pull GPIO16 low during boot to reset configuration and WiFi credentials.
#define CLEAR_PIN 16

// --- Network defaults ------------------------------------------------------
#define DEFAULT_AP_SSIDPREFIX "RGBWW"
#define DEFAULT_AP_PASSWORD "rgbwwctrl"
#define DEFAULT_AP_SECURED false
#define DEFAULT_API_USER "admin"
#define DEFAULT_API_PASSWORD "rgbwwctrl"
#define DEFAULT_API_SECURED false

// Start the setup access point when no station connection after this time.
#define WIFI_CONNECT_TIMEOUT_MS 60000   // also the poll window in WebPage.h
// Keep the setup AP alive this long after the station connected.
#define WIFI_AP_LINGER_MS 60000
// While the setup AP is active, station connection attempts make the shared
// radio hop channels and the AP becomes unusable. Retries of the stored
// network are therefore paused and only attempted at this interval (each
// attempt lasts WIFI_CONNECT_TIMEOUT_MS; postponed while an AP client is
// connected).
#define WIFI_RETRY_INTERVAL_MS 600000UL

// --- Colour defaults -------------------------------------------------------
#define DEFAULT_COLORTEMP_WW 2700
#define DEFAULT_COLORTEMP_CW 6000
// RGBWW_COLORMODE: 0 = RGB, 1 = RGBWW, 2 = RGBCW, 3 = RGBWWCW
#define DEFAULT_COLOR_OUTPUTMODE 1

// --- Hue emulation ---------------------------------------------------------
#define DEFAULT_HUE_NAME "LED Stripe"
#define HUE_TRANSITION_MS 400   // default fade time for Hue/Alexa commands

// Delay before the current colour is written to flash after the last change.
#define COLOR_SAVE_DELAY_MS 3000

#define CONFIG_FILE "/config.json"
#define COLOR_FILE "/color.json"
