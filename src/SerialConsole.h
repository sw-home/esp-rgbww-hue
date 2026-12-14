/**
 * Minimal line based command console on the USB serial port (115200 baud).
 *
 * Lets the controller be set up without the web page, e.g. when the setup
 * AP is unreachable. Type "help" for the command list.
 */
#pragma once

namespace SerialConsole {
void loop();
}
