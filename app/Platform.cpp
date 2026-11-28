#include "Platform.h"

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#elif defined (__APPLE__)
 #include <CoreFoundation/CoreFoundation.h>
 #include <IOKit/pwr_mgt/IOPMLib.h>
 #include <IOKit/ps/IOPowerSources.h>
 #include <IOKit/ps/IOPSKeys.h>
#else
 #include <fstream>
 #include <string>
#endif

namespace swtd::platform
{
#if defined (_WIN32)

    void setKeepAwake (bool on)
    {
        SetThreadExecutionState (on ? (ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED) : ES_CONTINUOUS);
    }

    Battery getBattery()
    {
        Battery b;
        SYSTEM_POWER_STATUS s {};
        if (! GetSystemPowerStatus (&s)) return b;
        b.onPower = s.ACLineStatus == 1;
        if ((s.BatteryFlag & 128) == 0 && s.BatteryLifePercent <= 100)
        {
            b.available = true;
            b.percent = s.BatteryLifePercent;
        }
        return b;
    }

#elif defined (__APPLE__)

    static IOPMAssertionID assertion = kIOPMNullAssertionID;

    void setKeepAwake (bool on)
    {
        if (on && assertion == kIOPMNullAssertionID)
            IOPMAssertionCreateWithName (kIOPMAssertionTypePreventUserIdleDisplaySleep, kIOPMAssertionLevelOn,
                                         CFSTR ("MIDI Doctor live session"), &assertion);
        else if (! on && assertion != kIOPMNullAssertionID)
        {
            IOPMAssertionRelease (assertion);
            assertion = kIOPMNullAssertionID;
        }
    }

    Battery getBattery()
    {
        Battery b;
        CFTypeRef info = IOPSCopyPowerSourcesInfo();
        if (info == nullptr) return b;
        CFArrayRef list = IOPSCopyPowerSourcesList (info);
        if (list != nullptr)
        {
            for (CFIndex i = 0; i < CFArrayGetCount (list); ++i)
            {
                CFDictionaryRef d = IOPSGetPowerSourceDescription (info, CFArrayGetValueAtIndex (list, i));
                if (d == nullptr) continue;
                auto cur = (CFNumberRef) CFDictionaryGetValue (d, CFSTR (kIOPSCurrentCapacityKey));
                auto max = (CFNumberRef) CFDictionaryGetValue (d, CFSTR (kIOPSMaxCapacityKey));
                auto state = (CFStringRef) CFDictionaryGetValue (d, CFSTR (kIOPSPowerSourceStateKey));
                int c = 0, m = 0;
                if (cur != nullptr && max != nullptr
                    && CFNumberGetValue (cur, kCFNumberIntType, &c) && CFNumberGetValue (max, kCFNumberIntType, &m) && m > 0)
                {
                    b.available = true;
                    b.percent = c * 100 / m;
                }
                if (state != nullptr)
                    b.onPower = CFStringCompare (state, CFSTR (kIOPSACPowerValue), 0) == kCFCompareEqualTo;
                break;
            }
            CFRelease (list);
        }
        CFRelease (info);
        return b;
    }

#else // Linux and others

    void setKeepAwake (bool) {}

    Battery getBattery()
    {
        Battery b;
        std::ifstream cap ("/sys/class/power_supply/BAT0/capacity");
        if (cap >> b.percent) b.available = true; else b.percent = -1;
        std::ifstream ac ("/sys/class/power_supply/AC/online");
        int online = 0;
        if (ac >> online) b.onPower = online == 1;
        return b;
    }

#endif
}
