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
WiFiEventHandler connectedHandler;
WiFiEventHandler dhcpTimeoutHandler;
const IPAddress apIp(192, 168, 4, 1);

const char* stationStateName(int state) {
    switch (state) {
        case STATION_IDLE: return "idle";
        case STATION_CONNECTING: return "connecting";
        case STATION_WRONG_PASSWORD: return "wrong password";
        case STATION_NO_AP_FOUND: return "network not found";
        case STATION_CONNECT_FAIL: return "connect failed";
        case STATION_GOT_IP: return "got IP";
        default: return "unknown";
    }
}
}  // namespace

void Networking::begin() {
    WiFi.persistent(true);
    // The SDK's own connect at power-up picks the first BSSID it finds, which
    // may be a distant AP of the same network; connectStored() picks the
    // strongest one instead. Takes effect from the next boot (stored flag).
    WiFi.setAutoConnect(false);
    WiFi.setAutoReconnect(true);
    WiFi.hostname(appConfig.hostname());
    WiFi.mode(WIFI_STA);

    gotIpHandler = WiFi.onStationModeGotIP([this](const WiFiEventStationModeGotIP& e) {
        _gotIp = true;
    });
    connectedHandler = WiFi.onStationModeConnected([this](const WiFiEventStationModeConnected& e) {
        _associated = true;
        _assocEvent = true;
    });
    dhcpTimeoutHandler = WiFi.onStationModeDHCPTimeout([this]() {
        _dhcpTimeoutEvent = true;
    });
    disconnectedHandler = WiFi.onStationModeDisconnected([this](const WiFiEventStationModeDisconnected& e) {
        _associated = false;
        if (_stationPaused || _selecting) return;   // our own disconnects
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
        connectStored();
    }

    if (MDNS.begin(appConfig.hostname())) {
        MDNS.addService("http", "tcp", 80);
    }
}

void Networking::loop() {
    unsigned long now = millis();
    logStationProgress();

    if (_selecting && WiFi.scanComplete() != WIFI_SCAN_RUNNING) connectStrongest();

    if (isConnected()) {
        if (_connectedAt == 0) {
            _connectedAt = now;
            _lastError = "";
            Serial.printf("[wifi] connected, IP %s\n", WiFi.localIP().toString().c_str());
        }
        if (_apActive && now - _connectedAt > WIFI_AP_LINGER_MS) {
            stopAp();
        }
    } else if (_stationPaused) {
        if (now - _pausedAt > WIFI_RETRY_INTERVAL_MS) {
            if (WiFi.SSID().isEmpty() || WiFi.softAPgetStationNum() > 0) {
                _pausedAt = now;   // nothing stored, or someone is using the setup AP
            } else {
                resumeStation();
            }
        }
    } else if (now - _connectStartedAt > WIFI_CONNECT_TIMEOUT_MS) {
        // Initial attempt, periodic retry or new credentials failed. Name the
        // stage it got stuck in; failures without a disconnect event (e.g.
        // no DHCP lease) would otherwise leave no reason at all.
        String why = String("timeout after ") + (WIFI_CONNECT_TIMEOUT_MS / 1000) + " s, " + stationStage();
        Serial.printf("[wifi] %s%s%s\n", why.c_str(), _lastError.isEmpty() ? "" : ", last error: ",
                      _lastError.c_str());
        if (_lastError.isEmpty()) _lastError = why;
        _loggedError = _lastError;   // already printed
        if (!_apActive) startAp();
        pauseStation();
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
    // The page pre-fills the stored SSID; an empty password for the same SSID
    // means "keep the stored one", not "open network".
    String pass = password;
    if (pass.isEmpty() && ssid == WiFi.SSID() && !WiFi.psk().isEmpty()) {
        pass = WiFi.psk();
        Serial.printf("[wifi] '%s': keeping stored password\n", ssid.c_str());
    } else {
        Serial.printf("[wifi] new credentials for '%s'\n", ssid.c_str());
    }
    _lastError = "";
    // Store only (connect = false); connectStored() then picks the BSSID.
    WiFi.persistent(true);
    WiFi.begin(ssid, pass, 0, nullptr, false);
    connectStored();
}

void Networking::connectStored() {
    _stationPaused = false;
    _connectStartedAt = millis();
    _connectedAt = 0;
    if (_selecting) return;   // scan already running
    _selecting = true;        // set first: the disconnect below raises an event
    wifi_station_disconnect();   // stop any attempt in progress; keeps credentials
    WiFi.scanDelete();
    _scanning = false;
    Serial.printf("[wifi] scanning for '%s'\n", WiFi.SSID().c_str());
    if (WiFi.scanNetworks(true, false) != WIFI_SCAN_RUNNING) connectStrongest();
}

// Connects to the strongest BSSID of the stored SSID found by the scan (the
// results are kept for the page and the console). The
// BSSID is applied to the current config only (persistent false), so the
// stored config stays unlocked and the next scan can choose another AP.
void Networking::connectStrongest() {
    _selecting = false;
    String ssid = WiFi.SSID();
    String pass = WiFi.psk();
    int n = WiFi.scanComplete();
    int best = -1;
    for (int i = 0; i < n; i++) {
        if (WiFi.SSID(i) != ssid) continue;
        Serial.printf("[wifi]   %s  ch %2d  %4d dBm\n", WiFi.BSSIDstr(i).c_str(), WiFi.channel(i), WiFi.RSSI(i));
        if (best < 0 || WiFi.RSSI(i) > WiFi.RSSI(best)) best = i;
    }
    WiFi.setAutoReconnect(true);
    if (best >= 0) {
        uint8_t bssid[6];
        memcpy(bssid, WiFi.BSSID(best), sizeof(bssid));
        int channel = WiFi.channel(best);
        Serial.printf("[wifi] connecting to '%s' via %s (strongest)\n", ssid.c_str(), WiFi.BSSIDstr(best).c_str());
        WiFi.persistent(false);
        WiFi.begin(ssid, pass, channel, bssid);
        WiFi.persistent(true);
    } else {
        Serial.printf("[wifi] '%s' not found in scan (%d networks), trying anyway\n", ssid.c_str(), n);
        WiFi.persistent(false);
        WiFi.begin(ssid, pass);   // clears a BSSID lock from an earlier attempt
        WiFi.persistent(true);
    }
}

void Networking::logStationProgress() {
    int state = wifi_station_get_connect_status();
    if (state != _lastStationState) {
        _lastStationState = state;
        Serial.printf("[wifi] station state: %s\n", stationStateName(state));
    }
    if (_assocEvent) {
        _assocEvent = false;
        Serial.printf("[wifi] associated with %s (BSSID %s, channel %d, %d dBm), waiting for IP\n",
                      WiFi.SSID().c_str(), WiFi.BSSIDstr().c_str(), WiFi.channel(), WiFi.RSSI());
    }
    if (_dhcpTimeoutEvent) {
        _dhcpTimeoutEvent = false;
        _lastError = "DHCP timeout (no IP address from the router)";
    }
}

String Networking::stationStage() const {
    if (_selecting) return "scanning";
    if (_associated) return "associated but no IP address (DHCP)";
    return String("station state: ") + stationStateName(wifi_station_get_connect_status());
}

void Networking::pauseStation() {
    Serial.printf("[wifi] pausing station retries for %lu min\n", WIFI_RETRY_INTERVAL_MS / 60000);
    _stationPaused = true;
    _associated = false;
    if (_selecting) {
        _selecting = false;
        WiFi.scanDelete();
    }
    _pausedAt = millis();
    WiFi.setAutoReconnect(false);
    // Not WiFi.disconnect(): it erases the stored credentials.
    wifi_station_disconnect();
}

void Networking::resumeStation() {
    Serial.printf("[wifi] retrying '%s'\n", WiFi.SSID().c_str());
    connectStored();
}

void Networking::startScan() {
    if (_scanning || _selecting) return;   // the page polls until a scan is free
    WiFi.scanDelete();
    _scanning = WiFi.scanNetworks(true, false) == WIFI_SCAN_RUNNING;
}

void Networking::networksToJson(JsonObject root) const {
    root["scanning"] = _scanning || _selecting;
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
    root["station"] = connected ? String("got IP") : _stationPaused ? String("paused") : stationStage();
    if (_associated || connected) {
        root["bssid"] = WiFi.BSSIDstr();
        root["channel"] = WiFi.channel();
    }
    if (_stationPaused) {
        unsigned long elapsed = millis() - _pausedAt;
        root["retry_in_s"] = elapsed < WIFI_RETRY_INTERVAL_MS ? (WIFI_RETRY_INTERVAL_MS - elapsed) / 1000 : 0;
    }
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
