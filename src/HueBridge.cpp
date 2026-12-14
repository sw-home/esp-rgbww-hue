#include "HueBridge.h"

#include <ESP8266WiFi.h>
#include <ESPAsyncWebServer.h>
#include <fauxmoESP.h>

#include "AppConfig.h"
#include "LedController.h"
#include "Networking.h"
#include "config.h"

HueBridge hueBridge;

namespace {

fauxmoESP fauxmo;

// Extracts N from ".../lights/N...", -1 if the URL has no light id.
int lightIdFromUrl(const String& url) {
    int pos = url.indexOf("/lights/");
    if (pos < 0) return -1;
    return url.substring(pos + 8).toInt();
}

String hueError(int type, const String& address, const String& description) {
    return String("[{\"error\":{\"type\":") + type + ",\"address\":\"" + address + "\",\"description\":\"" +
           description + "\"}}]";
}

const char* methodName(AsyncWebServerRequest* request) {
    switch (request->method()) {
        case HTTP_GET: return "GET";
        case HTTP_PUT: return "PUT";
        case HTTP_POST: return "POST";
        default: return "OTHER";
    }
}

}  // namespace

void HueBridge::begin(AsyncWebServer& server) {
    (void)server;
    // Use the application's web server (port 80) instead of fauxmoESP's own
    // TCP server; requests are forwarded from the not-found handler.
    fauxmo.createServer(false);
    fauxmo.setPort(80);
    _deviceId = fauxmo.addDevice(appConfig.hue.name.c_str());
    syncState();
}

void HueBridge::loop() {
    bool gotIp = networking.takeGotIpEvent();
    bool wanted = appConfig.hue.enabled && networking.isConnected();

    if (!wanted) {
        if (_started) {
            fauxmo.enable(false);
            _started = false;
            Serial.println(F("[hue] disabled"));
        }
        return;
    }
    if (!_started || gotIp) {
        // (Re)join the SSDP multicast group on the current IP address.
        fauxmo.enable(false);
        fauxmo.enable(true);
        _started = true;
        Serial.printf("[hue] bridge emulation active, device '%s'\n", appConfig.hue.name.c_str());
    }
    fauxmo.handle();
}

void HueBridge::rename(const String& name) {
    fauxmo.renameDevice(_deviceId, name.c_str());
}

void HueBridge::syncState() {
    bool on = ledController.isOn();
    float v = on ? ledController.target().v : ledController.lastOnBrightness();
    fauxmo.setState(_deviceId, on, LedController::toHueBri(v));
}

bool HueBridge::handle(AsyncWebServerRequest* request, const String& body) {
    if (!_started) return false;

    const String url = request->url();
    if (!(url == "/description.xml" || url.startsWith("/api"))) return false;
    const bool isGet = request->method() == HTTP_GET;
    const char* method = methodName(request);

    // fauxmoESP does not bounds-check light ids.
    int lightId = lightIdFromUrl(url);
    if (lightId > 0 && lightId != _deviceId + 1) {
        String err = hueError(3, "/lights/" + String(lightId), "resource, /lights/" + String(lightId) + ", not available");
        request->send(404, "application/json", err);
        addLog(method, url, body, err);
        return true;
    }

    // PUT /api/<user>/lights/1/state
    if (!isGet && lightId > 0 && url.indexOf("/state") > 0) {
        String response;
        if (!applyStateCommand(body, response)) {
            response = hueError(2, "/lights/" + String(lightId) + "/state", "body contains invalid json");
        }
        syncState();
        request->send(200, "application/json", response);
        addLog(method, url, body, response);
        return true;
    }

    // GET /api/<user>/lights/1
    if (isGet && lightId > 0) {
        String response = lightJson();
        request->send(200, "application/json", response);
        addLog(method, url, body, response);
        return true;
    }

    // GET /api/<user>/lights: fauxmoESP's list template carries no state, so
    // controllers that poll the list (instead of /lights/1) never see changes
    // made via the web page or API. Answer with full light objects, like a
    // real bridge does.
    if (isGet && lightId < 0 && (url.endsWith("/lights") || url.endsWith("/lights/"))) {
        String response = String("{\"") + (_deviceId + 1) + "\":" + lightJson() + "}";
        request->send(200, "application/json", response);
        addLog(method, url, body, response);
        return true;
    }

    // Everything else (description.xml, pairing, full config): fauxmoESP.
    syncState();
    if (!fauxmo.process(request->client(), isGet, url, body)) {
        addLog(method, url, body, "(not handled, 404)");
        return false;
    }
    // fauxmoESP wrote the response straight to the TCP connection. Stop the
    // web server from sending its own fallback response, then close once the
    // queued data is sent (the response announces "Connection: close").
    request->pause();
    request->client()->close();
    addLog(method, url, body, "(answered by fauxmoESP)");
    return true;
}

// Applies a Hue state body to the LEDs and builds the Hue response, which
// confirms every attribute that was set, like a real bridge does.
bool HueBridge::applyStateCommand(const String& body, String& response) {
    JsonDocument doc;
    if (deserializeJson(doc, body) || !doc.is<JsonObject>()) return false;

    const String prefix = String("/lights/") + (_deviceId + 1) + "/state/";
    JsonDocument resp;
    JsonArray results = resp.to<JsonArray>();
    auto confirm = [&](const char* key, JsonVariantConst value) {
        results.add<JsonObject>()["success"][prefix + key].set(value);
    };

    int fadeMs = HUE_TRANSITION_MS;
    if (doc["transitiontime"].is<int>()) {
        fadeMs = doc["transitiontime"].as<int>() * 100;   // 1/10 s
        confirm("transitiontime", doc["transitiontime"]);
    }

    const bool hasOn = doc["on"].is<bool>();
    const bool hasBri = doc["bri"].is<int>();
    bool colorChange = false;

    HsvColor c = ledController.target();
    if (ledController.isRawMode()) {
        c = HsvColor();
        c.v = ledController.lastOnBrightness();
    }

    if (doc["hue"].is<long>() || doc["sat"].is<int>()) {
        if (doc["hue"].is<long>()) {
            c.h = LedController::fromHueHue(doc["hue"].as<long>());
            confirm("hue", doc["hue"]);
        }
        if (doc["sat"].is<int>()) {
            c.s = LedController::fromHueSat(doc["sat"].as<int>());
            confirm("sat", doc["sat"]);
        }
        colorChange = true;
    } else if (doc["xy"].is<JsonArrayConst>() && doc["xy"].size() == 2) {
        _lastX = doc["xy"][0].as<float>();
        _lastY = doc["xy"][1].as<float>();
        LedController::xyToHs(_lastX, _lastY, c.h, c.s);
        c.h = constrain(c.h, 0.0f, 360.0f);   // as stored by setHsv()
        c.s = constrain(c.s, 0.0f, 100.0f);
        _xyH = c.h;
        _xyS = c.s;
        confirm("xy", doc["xy"]);
        colorChange = true;
    } else if (doc["ct"].is<int>()) {
        int mired = constrain(doc["ct"].as<int>(), 153, 500);
        c.s = 0;
        c.ct = LedController::miredToKelvin(mired);
        results.add<JsonObject>()["success"][prefix + "ct"] = mired;
        colorChange = true;
    }

    const bool turnOff = (hasOn && !doc["on"].as<bool>()) || (hasBri && doc["bri"].as<int>() == 0);

    if (turnOff) {
        ledController.setPower(false, fadeMs);
    } else if (colorChange || hasBri) {
        if (hasBri) {
            c.v = LedController::fromHueBri(doc["bri"].as<int>());
        } else if (!ledController.isOn()) {
            c.v = ledController.lastOnBrightness();
        }
        if (c.v <= 0) c.v = 100;
        ledController.setHsv(c, fadeMs);
    } else if (hasOn) {
        ledController.setPower(true, fadeMs);
    }

    if (hasOn) confirm("on", doc["on"]);
    if (hasBri) results.add<JsonObject>()["success"][prefix + "bri"] = constrain(doc["bri"].as<int>(), 1, 254);

    serializeJson(resp, response);
    Serial.printf("[hue] state %s -> %s\n", body.c_str(), response.c_str());
    return true;
}

// Full light object with the actual state (fauxmoESP's template reports
// fixed colour values).
String HueBridge::lightJson() const {
    const HsvColor& t = ledController.target();
    const bool on = ledController.isOn();
    const float v = on ? t.v : ledController.lastOnBrightness();

    char uniqueId[FAUXMO_DEVICE_UNIQUE_ID_LENGTH];   // same format as fauxmoESP
    snprintf(uniqueId, sizeof(uniqueId), "%02X:%s:%s", _deviceId, WiFi.macAddress().c_str(), "00:00");

    // Colour mode follows the LED state, whoever set it (Hue, web page, API,
    // restored after reboot): saturated colour -> hs, white -> ct. It is xy
    // only while the LEDs still show the colour of the last Hue xy command.
    const char* colormode = "ct";
    float x = _lastX, y = _lastY;
    if (t.s > 0) {
        colormode = (t.h == _xyH && t.s == _xyS) ? "xy" : "hs";
    }
    if (strcmp(colormode, "xy") != 0) LedController::hsToXy(t.h, t.s, x, y);

    JsonDocument doc;
    doc["type"] = "Extended color light";
    doc["name"] = appConfig.hue.name;
    doc["uniqueid"] = uniqueId;
    doc["modelid"] = "LCT015";
    doc["manufacturername"] = "Philips";
    doc["productname"] = "E4";   // keep identical to fauxmoESP
    JsonObject s = doc["state"].to<JsonObject>();
    s["on"] = on;
    s["bri"] = LedController::toHueBri(v > 0 ? v : 100);
    s["hue"] = LedController::toHueHue(t.h);
    s["sat"] = LedController::toHueSat(t.s);
    s["effect"] = "none";
    JsonArray xy = s["xy"].to<JsonArray>();
    xy.add(serialized(String(x, 4)));
    xy.add(serialized(String(y, 4)));
    s["ct"] = LedController::kelvinToMired(t.ct > 0 ? t.ct : appConfig.color.ctWw);
    s["alert"] = "none";
    s["colormode"] = colormode;
    s["mode"] = "homeautomation";
    s["reachable"] = true;
    doc["capabilities"]["certified"] = false;
    doc["capabilities"]["streaming"]["renderer"] = true;
    doc["capabilities"]["streaming"]["proxy"] = false;
    doc["swversion"] = "5.105.0.21169";

    String out;
    serializeJson(doc, out);
    return out;
}

void HueBridge::addLog(const char* method, const String& url, const String& body, const String& response) {
    LogEntry& e = _log[_logNext];
    e.at = millis();
    e.method = method;
    e.url = url;
    e.body = body.substring(0, 160);
    e.response = response.substring(0, 240);
    _logNext = (_logNext + 1) % LOG_SIZE;
}

void HueBridge::logToJson(JsonArray out) const {
    for (size_t i = 0; i < LOG_SIZE; i++) {
        const LogEntry& e = _log[(_logNext + i) % LOG_SIZE];
        if (e.method.isEmpty()) continue;
        JsonObject o = out.add<JsonObject>();
        o["age_s"] = (millis() - e.at) / 1000;
        o["method"] = e.method;
        o["url"] = e.url;
        if (!e.body.isEmpty()) o["body"] = e.body;
        o["response"] = e.response;
    }
}
