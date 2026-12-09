/**
 * HTTP JSON API on port 80, compatible with the esp_rgbww_firmware API
 * (/info, /color, /config, /networks, /scan_networks, /connect, /system,
 * /update, /ping), plus /on, /off, /toggle and a built-in control page.
 * Requests no route handles are offered to the Hue bridge emulation.
 */
#pragma once

class AsyncWebServer;

namespace WebApi {
void begin(AsyncWebServer& server);
}

// Restart the controller after `delayMs` (lets the HTTP response go out).
void requestRestart(unsigned long delayMs);
