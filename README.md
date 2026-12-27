# BR41NROD · SWTD AUDIO

**The brain of your DAWless rig.** Your laptop becomes the MIDI hub of your live setup: setlist,
program changes, master clock, keyboard splits and layers, and a stage mode you can read in the dark.
Spoken "brainrod". Free, offline, no account, no tracking. Windows 10/11, macOS 11 or newer, and Linux.

**Download:** [Releases](https://github.com/swtdr34mz-afk/BR41NROD/releases) ·
**Bugs & ideas:** [Discord](https://discord.gg/QEp8KqBcdG) · **Support:** [Ko-fi](https://ko-fi.com/swtdr34mz)

## Live highlights

- **Phone remote:** turn it on in the Rig tab, scan the QR code, and your phone shows big red buttons:
  next/previous song, start/stop, tap, tempo ±, panic and the setlist (tap a song twice to jump).
  Phone and laptop must be on the same Wi-Fi. Nothing to install. The link contains a secret key;
  Menu → *New phone link* makes the old QR codes stop working.
- **Soundcheck:** one click walks through every device: connected? answers to a MIDI Identity Request?
  test sound (chord for synths, kick/snare/hat for drum machines, you confirm "Heard it")?
  channels of zones and program changes match? clock where it is needed, and only one clock?
  It also spots MIDI loops (what goes out comes straight back in). On the right: the show checklist.
- **Show recorder (REC in the header):** everything you play on your controllers is saved as MIDI,
  one `.mid` per song (one track per controller), lined up with the bars of the master clock.
  A take starts with the first note, ends at the next song or after a minute of silence, and is written
  to disk every 10 seconds. Files: *Documents/BR41NROD Recordings/<date>/*.
- **Chords and arpeggiator per zone:** one finger plays a chord (Major, Minor, 7, Maj7, Min7, Min9,
  Add9, Sus2, Sus4, Dim, Power, Fifths, Octave, Stack 4). The arpeggiator plays the held notes or the
  chord, locked to the master clock: Up, Down, Up/Down, Random, As played, 1/4 to 1/32 with triplets,
  1–4 octaves, gate, latch.

## Languages

English and Russian (Русский): Menu → *Language / Язык*. On first start BR41NROD follows the language
of your computer. The phone remote switches with it. Texts live in `app/Lang_ru.inc`; MIDI message names in
the Monitor stay in standard MIDI terms (Note On, Control Change …).

## Rig: the laptop as hub

- **Setlist:** songs with tempo, program changes and keyboard zones. Changing the song sends every
  program change, sets the tempo and switches the zones in one go.
- **Device tiles:** one per MIDI output. Channel, program for the current song, clock on/off,
  clock offset in ms (for devices that play late, ±50 ms in tenths), mute, notes off. Offline devices show in red.
- **Measured clock offsets:** [SYNC0P](https://github.com/swtdr34mz-afk/SYNC0P) measures how late each device
  plays. Its *SEND TO BR41NROD* sets the clock offsets here by itself (while BR41NROD runs, or at its next
  start); devices are matched by port name.
- **Groove:** shuffle (8ths or 16ths) or the feel of a real drummer, taken from a MIDI file or a breakbeat WAV, put on the master clock: every clocked device and the arps play with it. Per song.
- **Master clock:** tempo, tap tempo, nudge, Start/Stop to all clocked devices at once,
  Song Position reset on Start, optional clock while stopped.
- **Show safety:** keeps the laptop and screen awake, shows the battery, reconnects devices by itself.
  If a controller is unplugged mid-note, every note it was holding is released on the synths.

## Zones

- Split and layer one controller across several devices, per song: key range, channel in/out,
  transpose, velocity window (play a layer only when you hit hard), velocity curve, fixed velocity,
  message filters and CC remapping (e.g. `1>74` makes the mod wheel move the filter).
- "Learn range": press the lowest and highest key.
- Chord and arpeggiator per zone (see above). The arp uses the zone's channel, or the device's channel.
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

- **macOS:** BR41NROD is free and not registered with Apple, so macOS asks once. Move *BR41NROD.app* to
  *Applications* and double-click it. When macOS says it cannot check the app, click *Done*, open
  *System Settings → Privacy & Security*, scroll down and click *Open Anyway* next to BR41NROD (macOS 15 no longer
  offers right-click → Open). If macOS says the app "is damaged", open *Terminal* and run
  `xattr -cr /Applications/BR41NROD.app`, then start it again.
- **Windows:** SmartScreen may warn about an unknown app. Click *More info* → *Run anyway*.
- **Linux:** unpack and start `BR41NROD/BR41NROD` (ALSA MIDI).
- **Phone remote and the firewall:** the first time you switch it on, Windows or macOS asks whether
  BR41NROD may accept network connections. Allow it (on Windows: *private networks*).
  Venue or hotel Wi-Fi often blocks devices from seeing each other; then switch on your phone's hotspot
  and connect the laptop to it. The remote uses port 4141 (or the next free one up to 4150).
- **Windows and port sharing:** on older Windows MIDI, a port that another app (e.g. your DAW) has open
  cannot be opened a second time. BR41NROD then shows the port in red with "in use". Windows 11 with
  Windows MIDI Services removes this limit.

## Building

Needs CMake 3.22+ and a C++20 compiler (Visual Studio 2022, Xcode 15+ or GCC 11+). JUCE 8.0.10 is
downloaded automatically, or put it in `./JUCE`.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release      # core tests
```

macOS Universal build: add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`.

## Layout

```
core/       MIDI decoding, router (zones/layers/chords), arpeggiators, master clock timing, MIDI file
            writer, stuck notes, clock analysis, lock-free FIFO, tiny HTTP parsing
            (plain C++, no JUCE, unit-tested incl. thread tests)
app/        JUCE app: MIDI engine (ports, hot-plug, real-time routing, clock timer), session/setlist,
            Rig, Zones, Soundcheck, Monitor and Stage pages, show recorder, phone remote server
            (RemotePage.html is the phone page)
third_party/qrcodegen  QR code generator by Project Nayuki (MIT licence)
swtd-core/  shared SWTD AUDIO look (colours, fonts, panels, buttons) for all seven tools
tests/      core tests
```

Routing happens directly on the operating system's MIDI threads, without locks or memory allocation,
so the interface can never slow down your playing. The master clock runs on its own 1 ms timer.

## Releases

When a new version number in `CMakeLists.txt` reaches `main`, GitHub builds Windows, macOS and Linux
and publishes the release with the text from `RELEASE_NOTES.md`. Nothing else to do.

Support development: [Ko-fi](https://ko-fi.com/swtdr34mz)
