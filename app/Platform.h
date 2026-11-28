#pragma once
// Small operating-system helpers for live use.

namespace swtd::platform
{
    // Keeps the computer and its display awake (no sleep, no screen saver) while enabled.
    // Works even when the app is in the background.
    void setKeepAwake (bool shouldStayAwake);

    struct Battery { bool available = false; int percent = -1; bool onPower = false; };
    Battery getBattery();
}
