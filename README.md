# MIDI Doctor · SWTD AUDIO

See what your MIDI gear really sends, find stuck notes and clock problems, and silence everything with one button.
Free, offline, no account, no tracking. Windows and macOS.

**Status: Phase 3 prototype (v0.1.0).** What works today is listed below. Routing, zones, setlist,
master clock and stage mode follow in Phase 4.

## What works in v0.1.0

- **Ports:** every MIDI input and output is found automatically. Plug devices in or out at any time;
  they reconnect on their own. Click a port to switch it off or on (remembered).
- **Live monitor:** every message in plain language, e.g. `Note On · C3 vel 100`, `CC 74 = 64 · Brightness`,
  `SysEx · Identity Reply · Akai`. Up to 20,000 messages kept.
- **Filters:** Notes, CC, Program, Pitch, Aftertouch, SysEx, Clock, Transport, Active Sensing.
  Clock and Active Sensing are hidden by default.
- **Inspector:** channel, value, raw bytes, value bar, explanation, SysEx structure check. Copy the hex
  or send the message again to any output.
- **Diagnostics:** held/stuck notes (Note On without Note Off for more than 4 seconds), incoming clock
  tempo, jitter and dropouts, activity LEDs for all 16 channels.
- **Panic:** Sustain off, All Sound Off and All Notes Off on all 16 channels of every open output.
- **Settings** are saved automatically: window, filters, note naming (C3 or C4 for middle C), disabled ports.

## Keyboard

| Key | Action |
| --- | --- |
| Space | Pause / resume the log view |
| Ctrl/Cmd + K | Clear the log |
| Ctrl/Cmd + Shift + P | Panic |

## First start

- **macOS:** the app is not signed yet. Right-click *MIDI Doctor.app* → *Open* → *Open*. Only needed once.
- **Windows:** SmartScreen may warn about an unknown app. Click *More info* → *Run anyway*.
- **Windows and port sharing:** on older Windows MIDI, a port that another app (e.g. your DAW) has open
  cannot be opened a second time. MIDI Doctor then shows the port in red with "in use". Windows 11 with
  Windows MIDI Services removes this limit.

## Building

Needs CMake 3.22+ and a C++20 compiler (Visual Studio 2022 or Xcode 15+). JUCE 8.0.10 is downloaded
automatically, or put it in `./JUCE`.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release      # core tests
```

macOS Universal build: add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`.

## Layout

```
core/       MIDI decoding, stuck notes, clock analysis, lock-free FIFO (plain C++, no JUCE, unit-tested)
app/        JUCE app: MIDI engine (ports, hot-plug, panic) and user interface
swtd-core/  shared SWTD AUDIO look (colours, fonts, panels, buttons) for all seven tools
tests/      core tests
```

MIDI arrives on the operating system's MIDI threads and goes into one lock-free FIFO per input,
so the interface can never slow down or block incoming MIDI.

Support development: Ko-fi (link follows with the first release).
