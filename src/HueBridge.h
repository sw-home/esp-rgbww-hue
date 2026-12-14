/**
 * Philips Hue bridge emulation via fauxmoESP.
 *
 * fauxmoESP answers SSDP discovery (UDP 1900), /description.xml and pairing
 * (POST /api). It runs on the application's web server on port 80, which
 * third generation Echo devices require.
 *
 * The light list (GET /api/<user>/lights), the single light's state
 * (GET .../lights/1) and state changes (PUT .../lights/1/state) are answered
 * here: fauxmoESP's list carries no state, its light object reports fixed
 * colour values, and it confirms only "on", which makes Alexa report a device
 * problem after colour or brightness commands. Colour commands (hue/sat, ct,
 * xy) are applied as native HSV + colour temperature so the white channels
 * are used. The reported colormode is derived from the LED state, so changes
 * made via the web page or API are visible to pollers.
 */
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

class AsyncWebServer;
class AsyncWebServerRequest;

class HueBridge {
public:
    void begin(AsyncWebServer& server);
    void loop();

    // Called for requests no other route handled. Returns true when the
    // request was a Hue request and has been answered.
    bool handle(AsyncWebServerRequest* request, const String& body);

    // Applies a new device name (e.g. after a config change).
    void rename(const String& name);

    // Recent Hue requests and responses, for diagnostics (GET /hue/log).
    void logToJson(JsonArray out) const;

private:
    struct LogEntry {
        unsigned long at = 0;
        String method, url, body, response;
    };
    static constexpr size_t LOG_SIZE = 12;

    unsigned char _deviceId = 0;
    bool _started = false;
    // Last Hue xy command and the hue/saturation it produced. The reported
    // colormode is derived from the LED state; it stays "xy" (with the exact
    // xy values) only while the LEDs still show the colour of that command.
    float _lastX = 0.3127f, _lastY = 0.3290f;
    float _xyH = -1, _xyS = -1;
    LogEntry _log[LOG_SIZE];
    size_t _logNext = 0;

    void syncState();
    bool applyStateCommand(const String& body, String& response);
    String lightJson() const;
    void addLog(const char* method, const String& url, const String& body, const String& response);
};

extern HueBridge hueBridge;
