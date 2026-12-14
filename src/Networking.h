/**
 * WiFi station / setup access point handling.
 *
 * Station credentials are kept by the ESP8266 SDK (WiFi.persistent), so a
 * controller that was already configured by esp_rgbww_firmware reconnects
 * without setup. Without a connection the setup AP "RGBWW<chipid>" starts;
 * station retries are then paused (see WIFI_RETRY_INTERVAL_MS) so the AP
 * stays on one channel and remains usable.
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
    bool _stationPaused = false;
    bool _selecting = false;   // scan running to pick the strongest BSSID
    unsigned long _pausedAt = 0;
    volatile bool _gotIp = false;
    // Set from SDK event handlers, logged from loop() (no Serial in handlers).
    volatile bool _associated = false;
    volatile bool _assocEvent = false;
    volatile bool _dhcpTimeoutEvent = false;
    int _lastStationState = -1;
    unsigned long _connectStartedAt = 0;
    unsigned long _connectedAt = 0;
    String _lastError;
    String _loggedError;

    void startAp();
    void stopAp();
    void pauseStation();
    void resumeStation();
    void connectStored();
    void connectStrongest();
    void logStationProgress();
    String stationStage() const;
};

extern Networking networking;
