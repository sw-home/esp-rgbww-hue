#include "SerialConsole.h"

#include <Arduino.h>
#include <ESP8266WiFi.h>

#include "Networking.h"

void requestRestart(unsigned long delayMs);

namespace {
constexpr size_t MAX_LINE = 160;
String line;
bool scanPending = false;

void printHelp() {
    Serial.println(F(
        "commands:\n"
        "  wifi <ssid> <password>    connect and store credentials\n"
        "  wifi \"<ssid>\" <password>  use quotes if the SSID contains spaces\n"
        "  scan                      list networks in range\n"
        "  status                    show connection state\n"
        "  forget                    erase stored WiFi credentials\n"
        "  restart                   reboot the controller"));
}

void printStatus() {
    JsonDocument doc;
    networking.statusToJson(doc.to<JsonObject>());
    serializeJsonPretty(doc, Serial);
    Serial.println();
}

// Splits "<ssid> <password>" where the SSID may be wrapped in double quotes.
// The password is the rest of the line, so it may contain spaces.
bool parseWifiArgs(const String& args, String& ssid, String& password) {
    if (args.startsWith("\"")) {
        int end = args.indexOf('"', 1);
        if (end < 0) return false;
        ssid = args.substring(1, end);
        password = args.substring(end + 1);
    } else {
        int sp = args.indexOf(' ');
        ssid = sp < 0 ? args : args.substring(0, sp);
        password = sp < 0 ? String() : args.substring(sp + 1);
    }
    // Drop the single separator between SSID and password only.
    if (password.startsWith(" ")) password.remove(0, 1);
    return !ssid.isEmpty();
}

void execute(String cmdLine) {
    cmdLine.trim();
    if (cmdLine.isEmpty()) return;

    int sp = cmdLine.indexOf(' ');
    String cmd = sp < 0 ? cmdLine : cmdLine.substring(0, sp);
    String args = sp < 0 ? String() : cmdLine.substring(sp + 1);
    cmd.toLowerCase();

    if (cmd == "wifi") {
        String ssid, password;
        if (!parseWifiArgs(args, ssid, password)) {
            Serial.println(F("usage: wifi <ssid> <password>"));
            return;
        }
        Serial.printf("[console] ssid '%s', password %u chars\n", ssid.c_str(), password.length());
        networking.connect(ssid, password);
    } else if (cmd == "scan") {
        networking.startScan();
        scanPending = true;
        Serial.println(F("[console] scanning..."));
    } else if (cmd == "status") {
        printStatus();
    } else if (cmd == "forget") {
        WiFi.persistent(true);
        WiFi.disconnect(true);
        Serial.println(F("[console] credentials erased, restart to open the setup AP"));
    } else if (cmd == "restart") {
        requestRestart(100);
    } else {
        printHelp();
    }
}

void reportScan() {
    int n = WiFi.scanComplete();
    if (n < 0) return;   // still running
    scanPending = false;
    Serial.printf("[console] %d networks\n", n);
    for (int i = 0; i < n; i++) {
        Serial.printf("  %4d dBm  ch %2d  %-8s  %s\n", WiFi.RSSI(i), WiFi.channel(i),
                      WiFi.encryptionType(i) == ENC_TYPE_NONE ? "open" : "secured",
                      WiFi.SSID(i).c_str());
    }
}
}  // namespace

void SerialConsole::loop() {
    while (Serial.available()) {
        char c = Serial.read();
        if (c == '\r' || c == '\n') {
            if (!line.isEmpty()) {
                execute(line);
                line = "";
            }
        } else if (line.length() < MAX_LINE) {
            line += c;
        }
    }
    if (scanPending) reportScan();
}
