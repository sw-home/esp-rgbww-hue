#include "WebApi.h"

#include <ArduinoJson.h>
#include <ESP8266WiFi.h>
#include <ESPAsyncWebServer.h>
#include <Updater.h>

#include "AppConfig.h"
#include "HueBridge.h"
#include "LedController.h"
#include "Networking.h"
#include "WebPage.h"
#include "config.h"

namespace {

constexpr size_t MAX_BODY = 2048;

// --- helpers -----------------------------------------------------------------

bool authorized(AsyncWebServerRequest* request) {
    if (!appConfig.security.secured) return true;
    if (request->authenticate(DEFAULT_API_USER, appConfig.security.password.c_str())) return true;
    request->requestAuthentication();
    return false;
}

// Collects a request body into request->_tempObject (freed by the server).
void collectBody(AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
    if (total > MAX_BODY) return;
    if (index == 0) request->_tempObject = calloc(total + 1, 1);
    if (request->_tempObject == nullptr || index + len > total) return;
    memcpy(static_cast<uint8_t*>(request->_tempObject) + index, data, len);
}

String requestBody(AsyncWebServerRequest* request) {
    if (request->_tempObject != nullptr) return String(static_cast<const char*>(request->_tempObject));
    // Bodies sent as application/x-www-form-urlencoded end up as a "body" param.
    if (request->hasParam("body", true)) return request->getParam("body", true)->value();
    return String();
}

void sendJson(AsyncWebServerRequest* request, const JsonDocument& doc, int code = 200) {
    String out;
    serializeJson(doc, out);
    request->send(code, "application/json", out);
}

void sendError(AsyncWebServerRequest* request, const char* message, int code = 400) {
    JsonDocument doc;
    doc["error"] = message;
    sendJson(request, doc, code);
}

void sendSuccess(AsyncWebServerRequest* request) {
    request->send(200, "application/json", "{\"success\":true}");
}

// Parses the JSON body; sends an error and returns false when invalid.
bool parseBody(AsyncWebServerRequest* request, JsonDocument& doc) {
    String body = requestBody(request);
    if (body.isEmpty()) {
        sendError(request, "no body");
        return false;
    }
    if (deserializeJson(doc, body) || !doc.is<JsonObject>()) {
        sendError(request, "invalid json");
        return false;
    }
    return true;
}

// Registers a POST route whose handler receives the parsed JSON body.
void onJsonPost(AsyncWebServer& server, const char* uri, std::function<void(AsyncWebServerRequest*, JsonObject)> fn) {
    server.on(
        uri, HTTP_POST,
        [fn](AsyncWebServerRequest* request) {
            if (!authorized(request)) return;
            JsonDocument doc;
            if (!parseBody(request, doc)) return;
            fn(request, doc.as<JsonObject>());
        },
        nullptr, collectBody);
}

int fadeTime(JsonObject json, int fallback) {
    if (json["cmd"] == "solid") return 0;
    return json["t"] | fallback;
}

// --- handlers ----------------------------------------------------------------

void handleInfo(AsyncWebServerRequest* request) {
    if (!authorized(request)) return;
    JsonDocument doc;
    doc["deviceid"] = String(ESP.getChipId());
    doc["firmware"] = FW_NAME;
    doc["version"] = FW_VERSION;
    doc["git_version"] = FW_VERSION;
    doc["build"] = __DATE__ " " __TIME__;
    doc["core"] = ESP.getCoreVersion();
    doc["sdk"] = ESP.getSdkVersion();
    doc["uptime"] = millis() / 1000;
    doc["heap_free"] = ESP.getFreeHeap();
    doc["rgbww"]["version"] = RGBWW_VERSION;
    doc["rgbww"]["queuesize"] = RGBWW_ANIMATIONQSIZE;
    networking.statusToJson(doc["connection"].to<JsonObject>());
    doc["hue"]["enabled"] = appConfig.hue.enabled;
    doc["hue"]["name"] = appConfig.hue.name;
    sendJson(request, doc);
}

void colorToJson(JsonObject root) {
    ChannelOutput o = ledController.currentOutput();
    JsonObject raw = root["raw"].to<JsonObject>();
    raw["r"] = o.r;
    raw["g"] = o.g;
    raw["b"] = o.b;
    raw["ww"] = o.ww;
    raw["cw"] = o.cw;
    HsvColor c = ledController.current();
    JsonObject hsv = root["hsv"].to<JsonObject>();
    hsv["h"] = serialized(String(c.h, 2));
    hsv["s"] = serialized(String(c.s, 2));
    hsv["v"] = serialized(String(c.v, 2));
    hsv["ct"] = c.ct;
    root["on"] = ledController.isOn();
    root["mode"] = ledController.isRawMode() ? "raw" : "hsv";
    // "hsv" is the in-flight value during a fade; "target" is what was set.
    const HsvColor& t = ledController.target();
    JsonObject target = root["target"].to<JsonObject>();
    target["h"] = serialized(String(t.h, 2));
    target["s"] = serialized(String(t.s, 2));
    target["v"] = serialized(String(t.v, 2));
    target["ct"] = t.ct;
    root["last_v"] = serialized(String(ledController.lastOnBrightness(), 2));
}

void handleGetColor(AsyncWebServerRequest* request) {
    if (!authorized(request)) return;
    JsonDocument doc;
    colorToJson(doc.to<JsonObject>());
    sendJson(request, doc);
}

void handlePostColor(AsyncWebServerRequest* request, JsonObject json) {
    const int t = fadeTime(json, 0);
    const bool queue = json["q"] | false;
    if (json["hsv"].is<JsonObject>()) {
        JsonObject j = json["hsv"];
        HsvColor c = ledController.target();
        c.h = j["h"] | c.h;
        c.s = j["s"] | c.s;
        c.v = j["v"] | c.v;
        c.ct = j["ct"] | c.ct;
        ledController.setHsv(c, t, queue, json["d"] | 1);
    } else if (json["raw"].is<JsonObject>()) {
        JsonObject j = json["raw"];
        ChannelOutput o = ledController.currentOutput();
        o.r = j["r"] | o.r;
        o.g = j["g"] | o.g;
        o.b = j["b"] | o.b;
        o.ww = j["ww"] | o.ww;
        o.cw = j["cw"] | o.cw;
        ledController.setRaw(o, t, queue);
    } else {
        sendError(request, "hsv or raw object required");
        return;
    }
    sendSuccess(request);
}

void powerRoute(AsyncWebServer& server, const char* uri, int action) {
    // action: 0 = off, 1 = on, 2 = toggle. Optional body {"t": fade ms}.
    server.on(
        uri, HTTP_POST,
        [action](AsyncWebServerRequest* request) {
            if (!authorized(request)) return;
            int t = HUE_TRANSITION_MS;
            String body = requestBody(request);
            if (!body.isEmpty()) {
                JsonDocument doc;
                if (!deserializeJson(doc, body)) t = doc["t"] | t;
            }
            bool on = action == 2 ? !ledController.isOn() : action == 1;
            ledController.setPower(on, t);
            JsonDocument doc;
            doc["success"] = true;
            doc["on"] = on;
            sendJson(request, doc);
        },
        nullptr, collectBody);
}

void handleGetConfig(AsyncWebServerRequest* request) {
    if (!authorized(request)) return;
    JsonDocument doc;
    appConfig.toJson(doc.to<JsonObject>(), false);
    sendJson(request, doc);
}

void handlePostConfig(AsyncWebServerRequest* request, JsonObject json) {
    const String oldHostname = appConfig.hostname();
    const String oldHueName = appConfig.hue.name;
    if (appConfig.updateFromJson(json)) {
        if (!appConfig.save()) {
            sendError(request, "saving config failed", 500);
            return;
        }
        ledController.applyConfig();
        if (appConfig.hue.name != oldHueName) hueBridge.rename(appConfig.hue.name);
    }
    JsonDocument doc;
    doc["success"] = true;
    doc["restart_required"] = appConfig.hostname() != oldHostname;
    sendJson(request, doc);
}

void handleNetworks(AsyncWebServerRequest* request) {
    if (!authorized(request)) return;
    JsonDocument doc;
    networking.networksToJson(doc.to<JsonObject>());
    sendJson(request, doc);
}

void handleScan(AsyncWebServerRequest* request) {
    if (!authorized(request)) return;
    networking.startScan();
    sendSuccess(request);
}

void handleGetConnect(AsyncWebServerRequest* request) {
    if (!authorized(request)) return;
    JsonDocument doc;
    networking.statusToJson(doc.to<JsonObject>());
    sendJson(request, doc);
}

void handlePostConnect(AsyncWebServerRequest* request, JsonObject json) {
    const char* ssid = json["ssid"];
    if (ssid == nullptr || strlen(ssid) == 0) {
        sendError(request, "ssid required");
        return;
    }
    networking.connect(ssid, json["password"] | "");
    sendSuccess(request);
}

void handleSystem(AsyncWebServerRequest* request, JsonObject json) {
    const String cmd = json["cmd"] | "";
    if (cmd == "restart") {
        requestRestart(500);
    } else if (cmd == "reset") {
        appConfig.reset();
        WiFi.disconnect(true);   // also forget the stored credentials
        requestRestart(500);
    } else if (cmd == "test_channels") {
        ledController.testChannels();
    } else if (cmd == "stop") {
        ledController.stop();
    } else {
        sendError(request, "unknown cmd (restart, reset, test_channels, stop)");
        return;
    }
    sendSuccess(request);
}

void handleUpdateDone(AsyncWebServerRequest* request) {
    if (!authorized(request)) return;
    if (Update.hasError() || !Update.isFinished()) {
        String err = Update.getErrorString();
        sendError(request, err.isEmpty() ? "update incomplete" : err.c_str(), 500);
        return;
    }
    AsyncWebServerResponse* response = request->beginResponse(200, "application/json", "{\"success\":true}");
    response->addHeader("Connection", "close");
    request->send(response);
    requestRestart(1000);
}

void handleUpdateUpload(AsyncWebServerRequest* request, const String& filename, size_t index, uint8_t* data,
                        size_t len, bool final) {
    if (appConfig.security.secured &&
        !request->authenticate(DEFAULT_API_USER, appConfig.security.password.c_str())) {
        return;
    }
    if (index == 0) {
        Serial.printf("[ota] upload %s\n", filename.c_str());
        Update.runAsync(true);
        uint32_t maxSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
        if (!Update.begin(maxSpace, U_FLASH)) Update.printError(Serial);
    }
    if (!Update.hasError() && Update.write(data, len) != len) Update.printError(Serial);
    if (final) {
        if (Update.end(true)) {
            Serial.printf("[ota] success, %u bytes\n", index + len);
        } else {
            Update.printError(Serial);
        }
    }
}

void handleNotFound(AsyncWebServerRequest* request) {
    if (request->method() == HTTP_OPTIONS) {   // CORS preflight
        request->send(200);
        return;
    }
    if (hueBridge.handle(request, requestBody(request))) return;

    // Captive portal: send clients of the setup AP to the control page.
    if (networking.isApActive() && request->host() != WiFi.localIP().toString()) {
        request->redirect("http://192.168.4.1/");
        return;
    }
    sendError(request, "not found", 404);
}

}  // namespace

namespace WebApi {

void begin(AsyncWebServer& server) {
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type, Authorization");
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET, POST, PUT, OPTIONS");

    server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
        if (!authorized(request)) return;
        // WEB_PAGE lives in flash (PROGMEM): it must be streamed with
        // memcpy_P, which this overload does. Passing it as a plain char*
        // makes the server read flash byte-wise and the ESP8266 crashes.
        request->send(200, "text/html", reinterpret_cast<const uint8_t*>(WEB_PAGE), sizeof(WEB_PAGE) - 1);
    });
    server.on("/ping", HTTP_GET, [](AsyncWebServerRequest* request) {
        request->send(200, "application/json", "{\"ping\":\"pong\"}");
    });
    server.on("/generate_204", HTTP_GET, [](AsyncWebServerRequest* request) {
        request->redirect("http://192.168.4.1/");
    });
    server.on("/info", HTTP_GET, handleInfo);
    server.on("/hue/log", HTTP_GET, [](AsyncWebServerRequest* request) {
        if (!authorized(request)) return;
        JsonDocument doc;
        hueBridge.logToJson(doc.to<JsonArray>());
        sendJson(request, doc);
    });
    server.on("/color", HTTP_GET, handleGetColor);
    onJsonPost(server, "/color", handlePostColor);
    powerRoute(server, "/off", 0);
    powerRoute(server, "/on", 1);
    powerRoute(server, "/toggle", 2);
    server.on("/config", HTTP_GET, handleGetConfig);
    onJsonPost(server, "/config", handlePostConfig);
    server.on("/networks", HTTP_GET, handleNetworks);
    server.on("/scan_networks", HTTP_POST, handleScan);
    server.on("/connect", HTTP_GET, handleGetConnect);
    onJsonPost(server, "/connect", handlePostConnect);
    onJsonPost(server, "/system", handleSystem);
    server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);

    // Everything else (including the Hue API) goes through the catch-all.
    server.onRequestBody(collectBody);
    server.onNotFound(handleNotFound);
}

}  // namespace WebApi
