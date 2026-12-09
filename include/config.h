/**
 * esp-rgbww-hue - compile time defaults.
 *
 * Hardware values match the esp_rgbww_controller board and the defaults of
 * the original esp_rgbww_firmware (RGBWWCtrl.h).
 */
#pragma once

#define FW_NAME "esp-rgbww-hue"
#define FW_VERSION "1.0.0"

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
#define WIFI_CONNECT_TIMEOUT_MS 20000
// Keep the setup AP alive this long after the station connected.
#define WIFI_AP_LINGER_MS 60000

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
