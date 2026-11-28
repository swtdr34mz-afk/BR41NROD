# BR41NROD · SWTD AUDIO

**The brain of your DAWless rig.** Your laptop becomes the MIDI hub of your live setup: setlist,
program changes, master clock, keyboard splits and layers, and a stage mode you can read in the dark.
Spoken "brainrod". Free, offline, no account, no tracking. Windows and macOS.

**Status: Phase 4 (v0.2.0).** Built for DAWless setups: the laptop is the MIDI hub and the brain
of your rig. Not yet tested with real hardware on Windows and macOS.

## Rig: the laptop as hub

- **Setlist:** songs with tempo, program changes and keyboard zones. Changing the song sends every
  program change, sets the tempo and switches the zones in one go.
- **Device tiles:** one per MIDI output. Channel, program for the current song, clock on/off,
  clock offset in ms (for devices that play late), mute, notes off. Offline devices show in red.
- **Master clock:** tempo, tap tempo, nudge, Start/Stop to all clocked devices at once,
  Song Position reset on Start, optional clock while stopped.
- **Show safety:** keeps the laptop and screen awake, shows the battery, reconnects devices by itself.
  If a controller is unplugged mid-note, every note it was holding is released on the synths.

## Zones

- Split and layer one controller across several devices, per song: key range, channel in/out,
  transpose, velocity window (play a layer only when you hit hard), velocity curve, fixed velocity,
  message filters and CC remapping (e.g. `1>74` makes the mod wheel move the filter).
- "Learn range": press the lowest and highest key.
- A Note Off always goes where its Note On went, even if you change song while holding a key.

## Live controls

- Learn any pad, key, pedal or button and give it a job: next/previous song, start/stop, stop all,
  panic, tap tempo, mute a device. "Block" keeps it from also playing a sound.
- Laptop keys: Space or Right = next song, Left = previous, Return = start/stop, T = tap tempo,
  Ctrl/Cmd + Shift + P = panic.

## Stage mode

- Red on black so your eyes stay used to the dark. Huge song name, tempo, beat and bar,
  next song, device status, big buttons.
- Locked against stray clicks: hold L for 2 seconds to unlock or lock. Panic always works.
- A big warning when a device drops out; the clock keeps running for the others.

## Monitor and diagnostics

- Every incoming message in plain language, filters, inspector with SysEx check, copy hex,
  send a message again to any output.
- Held/stuck notes, incoming clock tempo/jitter/dropouts, activity LEDs for all 16 channels.

## Saving

Setlist and settings are saved automatically next to the app settings
(`BR41NROD Setlist.json`). Menu → Save setlist as… / Open setlist… to keep sets for different gigs.

## First start

- **macOS:** the app is not signed yet. Right-click *BR41NROD.app* → *Open* → *Open*. Only needed once.
- **Windows:** SmartScreen may warn about an unknown app. Click *More info* → *Run anyway*.
- **Windows and port sharing:** on older Windows MIDI, a port that another app (e.g. your DAW) has open
  cannot be opened a second time. BR41NROD then shows the port in red with "in use". Windows 11 with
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
core/       MIDI decoding, router (zones/layers), master clock timing, stuck notes, clock analysis,
            lock-free FIFO (plain C++, no JUCE, unit-tested incl. thread tests)
app/        JUCE app: MIDI engine (ports, hot-plug, real-time routing, clock timer), session/setlist,
            Rig, Zones, Monitor and Stage pages
swtd-core/  shared SWTD AUDIO look (colours, fonts, panels, buttons) for all seven tools
tests/      core tests
```

Routing happens directly on the operating system's MIDI threads, without locks or memory allocation,
so the interface can never slow down your playing. The master clock runs on its own 1 ms timer.

Support development: Ko-fi (link follows with the first release).
