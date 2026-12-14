/**
 * WiFi station / setup access point handling.
 *
 * Station credentials are kept by the ESP8266 SDK (WiFi.persistent), so a
 * controller that was already configured by esp_rgbww_firmware reconnects
 * without setup. Without a connection the setup AP "RGBWW<chipid>" starts.
 */
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

class Networking {
public:
    void begin();
    void loop();

    void connect(const String& ssid, const String& password);
    void startScan();
    void networksToJson(JsonObject root) const;
    void statusToJson(JsonObject root) const;

    bool isConnected() const;
    bool isApActive() const { return _apActive; }
    // True once after every (re)connection that obtained an IP address.
    bool takeGotIpEvent();

private:
    bool _apActive = false;
    bool _scanning = false;
    volatile bool _gotIp = false;
    unsigned long _connectStartedAt = 0;
    unsigned long _connectedAt = 0;
    String _lastError;
    String _loggedError;

    void startAp();
    void stopAp();
};

extern Networking networking;
