#include "Networking.h"

#include <DNSServer.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>

#include "AppConfig.h"
#include "config.h"

Networking networking;

namespace {
DNSServer dnsServer;
WiFiEventHandler gotIpHandler;
WiFiEventHandler disconnectedHandler;
const IPAddress apIp(192, 168, 4, 1);
}  // namespace

void Networking::begin() {
    WiFi.persistent(true);
    WiFi.setAutoReconnect(true);
    WiFi.hostname(appConfig.hostname());
    WiFi.mode(WIFI_STA);

    gotIpHandler = WiFi.onStationModeGotIP([this](const WiFiEventStationModeGotIP& e) {
        _gotIp = true;
    });
    disconnectedHandler = WiFi.onStationModeDisconnected([this](const WiFiEventStationModeDisconnected& e) {
        if (_connectedAt != 0) {
            _connectStartedAt = millis();
        }
        _connectedAt = 0;
        _lastError = String("disconnected, reason ") + e.reason;
    });

    _connectStartedAt = millis();
    String ssid = WiFi.SSID();   // stored by the SDK
    if (ssid.isEmpty()) {
        Serial.println(F("[wifi] no stored credentials"));
        startAp();
    } else {
        Serial.printf("[wifi] connecting to '%s'\n", ssid.c_str());
        WiFi.begin();
    }

    if (MDNS.begin(appConfig.hostname())) {
        MDNS.addService("http", "tcp", 80);
    }
}

void Networking::loop() {
    unsigned long now = millis();

    if (isConnected()) {
        if (_connectedAt == 0) {
            _connectedAt = now;
            _lastError = "";
            Serial.printf("[wifi] connected, IP %s\n", WiFi.localIP().toString().c_str());
        }
        if (_apActive && now - _connectedAt > WIFI_AP_LINGER_MS) {
            stopAp();
        }
    } else if (!_apActive && now - _connectStartedAt > WIFI_CONNECT_TIMEOUT_MS) {
        startAp();
    }

    // Log each new disconnect reason once (e.g. 15 = wrong password,
    // 201 = network not found, 2/204 = auth/handshake failure).
    if (_lastError != _loggedError) {
        _loggedError = _lastError;
        if (!_lastError.isEmpty()) Serial.printf("[wifi] %s\n", _lastError.c_str());
    }

    if (_apActive) dnsServer.processNextRequest();
    MDNS.update();

    if (_scanning && WiFi.scanComplete() >= 0) _scanning = false;
}

bool Networking::isConnected() const {
    return WiFi.status() == WL_CONNECTED;
}

bool Networking::takeGotIpEvent() {
    if (!_gotIp) return false;
    _gotIp = false;
    return true;
}

void Networking::connect(const String& ssid, const String& password) {
    Serial.printf("[wifi] connecting to '%s' (new credentials)\n", ssid.c_str());
    _connectStartedAt = millis();
    _connectedAt = 0;
    _lastError = "";
    WiFi.begin(ssid, password);   // persisted by the SDK
}

void Networking::startScan() {
    if (_scanning) return;
    WiFi.scanDelete();
    _scanning = WiFi.scanNetworks(true, false) == WIFI_SCAN_RUNNING;
}

void Networking::networksToJson(JsonObject root) const {
    root["scanning"] = _scanning;
    JsonArray list = root["available"].to<JsonArray>();
    int n = WiFi.scanComplete();
    for (int i = 0; i < n; i++) {
        JsonObject o = list.add<JsonObject>();
        o["id"] = i;
        o["ssid"] = WiFi.SSID(i);
        o["signal"] = WiFi.RSSI(i);
        o["encryption"] = WiFi.encryptionType(i) == ENC_TYPE_NONE ? "none" : "secured";
    }
}

void Networking::statusToJson(JsonObject root) const {
    bool connected = isConnected();
    root["connected"] = connected;
    root["ssid"] = WiFi.SSID();
    root["dhcp"] = true;
    root["ip"] = connected ? WiFi.localIP().toString() : String("0.0.0.0");
    root["netmask"] = WiFi.subnetMask().toString();
    root["gateway"] = WiFi.gatewayIP().toString();
    root["rssi"] = connected ? WiFi.RSSI() : 0;
    String mac = WiFi.macAddress();
    mac.replace(":", "");
    mac.toLowerCase();
    root["mac"] = mac;
    root["hostname"] = appConfig.hostname();
    root["ap_active"] = _apActive;
    if (!_lastError.isEmpty()) root["error"] = _lastError;
}

void Networking::startAp() {
    String ssid = appConfig.apSsid();
    Serial.printf("[wifi] starting setup AP '%s'\n", ssid.c_str());
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAPConfig(apIp, apIp, IPAddress(255, 255, 255, 0));
    if (appConfig.ap.secured) {
        WiFi.softAP(ssid, appConfig.ap.password);
    } else {
        WiFi.softAP(ssid);
    }
    dnsServer.start(53, "*", apIp);   // captive portal
    _apActive = true;
}

void Networking::stopAp() {
    Serial.println(F("[wifi] stopping setup AP"));
    dnsServer.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    _apActive = false;
}
