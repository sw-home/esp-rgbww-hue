/**
 * esp-rgbww-hue
 *
 * Firmware for the esp_rgbww_controller board (ESP8266, RGB + WW + CW PWM).
 * Arduino port of esp_rgbww_firmware with Philips Hue bridge emulation via
 * fauxmoESP, so the LED stripe can be discovered and controlled by Alexa.
 */
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>

#include "AppConfig.h"
#include "HueBridge.h"
#include "LedController.h"
#include "Networking.h"
#include "SerialConsole.h"
#include "WebApi.h"
#include "config.h"

namespace {
AsyncWebServer server(80);
unsigned long restartAt = 0;

void checkClearPin() {
    // Same behaviour as the original firmware: GPIO16 low at boot resets
    // the configuration and the stored WiFi credentials.
    pinMode(CLEAR_PIN, INPUT);
    delay(10);
    if (digitalRead(CLEAR_PIN) == LOW) {
        Serial.println(F("[boot] CLR pin low - resetting settings"));
        appConfig.reset();
        WiFi.persistent(true);
        WiFi.disconnect(true);
    }
}

void setupOta() {
    ArduinoOTA.setHostname(appConfig.hostname().c_str());
    if (appConfig.security.secured) ArduinoOTA.setPassword(appConfig.security.password.c_str());
    ArduinoOTA.onStart([]() {
        Serial.println(F("[ota] start"));
        ledController.stop();
    });
    ArduinoOTA.onError([](ota_error_t e) { Serial.printf("[ota] error %u\n", e); });
    ArduinoOTA.begin(false);   // mDNS is managed by Networking
    MDNS.enableArduino(8266, appConfig.security.secured);
}
}  // namespace

void requestRestart(unsigned long delayMs) {
    restartAt = millis() + delayMs;
    if (restartAt == 0) restartAt = 1;
}

void setup() {
    Serial.begin(115200);
    Serial.println();
    Serial.printf("%s %s, build %s (RGBWWLed %s)\n", FW_NAME, FW_VERSION, FW_BUILD, RGBWW_VERSION);

    if (!LittleFS.begin()) {
        Serial.println(F("[fs] mount failed, formatting"));
        LittleFS.format();
        LittleFS.begin();
    }
    checkClearPin();
    appConfig.load();

    ledController.begin();
    networking.begin();
    hueBridge.begin(server);
    WebApi::begin(server);
    server.begin();
    setupOta();
    Serial.printf("[boot] ready, hostname %s\n", appConfig.hostname().c_str());
    Serial.println(F("[boot] serial console active, type 'help'"));
}

void loop() {
    ledController.loop();
    networking.loop();
    hueBridge.loop();
    ArduinoOTA.handle();
    SerialConsole::loop();

    if (restartAt != 0 && (long)(millis() - restartAt) >= 0) {
        Serial.println(F("[system] restarting"));
        delay(100);
        ESP.restart();
    }
}
