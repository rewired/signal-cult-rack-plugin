# Pocketport for VCV Rack

[Signal Cult for VCV Rack](https://docs.signal-cult.works/)

The standalone development build uses `Pocketport/Pocketport`. Pass
`-Standalone` to build.ps1 to create build/fm1/standalone/plugins-win-x64/Pocketport.
It can coexist with the complete SignalCult plugin. The default isolated
test build uses `SignalCult/Pocketport` and must stay in its test profile.
The two IDs are separate in Rack. Run demo.py with the verified FM6 test
snapshot in build/fm1/qa/FM1 to generate both [Night Glass](Night-Glass.md)
variants under build/fm1/demo. The demo uses the standalone ID.

The previous experimental model
`SignalCult/FM1` is retired. Old Rack patches require the previous build to
recover their data. No aliases or automatic migration are installed. Existing
.fm1 projects, .fwsc firmware and .dock instruments keep their formats.

This Windows x64 probe has two execution paths. **Project** runs M-VAVE's
[FM1 Open V14 simulator](https://github.com/m-vave/fm1_open/tree/b108106635303cba1303393f4bb7e387c41e5ded)
compiled from C sources, without the device-only binary SDK. **Firmware** runs the guest CPU and
peripherals via [Joakim Eriksson's fm1-emu](https://github.com/joakimeriksson/fm1-emu/tree/80943d68cb508865701e057a755be468e51d8837).
Only load trusted firmware and modules you have permission to use. The emulator
runs inside Rack, without a sandbox. No firmware is distributed with the plugin.

## Play Blue Orbit

Run from the plugin worktree root in PowerShell 7. The local build needs Git,
Rust with x86_64-pc-windows-gnu, MinGW-w64 and the Rack SDK.
Use -Sdk and -Mingw on the build script or -RackHome on the launcher to override paths.

    ./audio/src/fm1/build.ps1
    ./audio/src/fm1/start.ps1

The launcher opens an isolated profile. Its DLL uses the SignalCult slug
and contains only this experimental model. Keep it out of the regular plugin folder.
Use Save As for your Rack patch. Launch with -Patch followed by the saved path
or use Rack's Open command from this profile.

1. Click PROJECT and open [Blue Orbit](examples/Blue%20Orbit.fm1).
2. Connect LEFT and RIGHT to your monitoring chain at low volume.
3. Press PLAY. The 64-step pattern starts at 96 BPM. Press PLAY again to stop.
4. Drag K1 or K2 vertically to change the value shown by the selected page.
   Drag 12 pixels per detent or hold Shift for 36 pixels per detent.
   Each mouse movement sends at most one step. Scroll for a single detent.
5. Right-click and select Export FM1 project to save a separate .fm1 file.

Blue Orbit uses an original note pattern and FM1 Open's Glass Tide instrument settings.
The generator in open.c calls the upstream project import and export functions.
This 4,264-byte project includes tuning and no external samples.
The build copies FM1 Open's GPLv3 license, third-party notices and fm1-emu's MIT notice.
The two optional panel reset hooks are no-ops in the MinGW host.

## Use Dock modules

1. Click FIRMWARE and open [fm1-dock 1.1.3 Empty](https://github.com/joakimeriksson/fm1-dock/releases/download/v1.1.3/fm1-dock-1.1.3-empty.fwsc).
2. Wait for SINE. Click MODULE to install an ABI 2 instrument such as
   [FM6](https://github.com/joakimeriksson/fm1-dock/blob/16804e76c4f3e8f6550127f5afadece1003d3168/docs/modules/fm6.dock).
   The emulator restarts and selects the new module. Allow a few seconds.
3. Hold HOME to access the Dock picker. Use the firmware's SAVE function for edited sounds.
   Save the Rack patch after the device has completed its writes.

The MODULE menu shows deployed names, versions, allocated KiB, free space and
the number of slots. Select an entry to start, replace or remove it. Replacement
requires a file with the same internal name. Save before switching. Each action
reboots the virtual device. A failed validation leaves the existing image intact.
The manager repacks the plain 296 KiB area and preserves settings and bank sectors.
A replacement module may interpret older presets differently. The manager is
limited to 32 slots in the verified Empty package. It does not resolve dependencies,
download updates or manage the extended flash area.

The implementation in dock.rs
follows the GPLv3 [Dock layout and protocol](https://github.com/joakimeriksson/fm1-dock/tree/16804e76c4f3e8f6550127f5afadece1003d3168/tools).
Loading another firmware or project replaces the running instrument. Save first.

## Control and storage

All 14 function keys and 27 notes are momentary. Hold for combinations.
In Dock mode, a quick note tap lasts at least 20 ms. Function buttons retain
their 80 ms minimum. A panel key held by several sources stays down until
the mouse, keyboard shortcut and learned MIDI control have all released it.
KEYS OFF is the default. Click it to enable shortcuts while the pointer is over
the panel. Leaving the panel releases held computer keys. Ctrl and Alt shortcuts
remain available to Rack. Avoid routing Rack's computer keyboard MIDI to the same
instrument when using the shortcuts.

| Controls | Function |
| --- | --- |
| Q W E R T Y U I O P | First ten physical note keys |
| Z X C V B N M | Octave down/up, FX, Select, Envelope, LFO, Edit |
| A S D F G H J | Global, Home, Save, Arp, Seq, Play, Record |
| 1 through 7 | Select, Algorithm, knobs 1 through 4, Presets |
| Shift + digit | Reverse encoder direction |

## MIDI Learn

1. Right-click a blank panel area and select **MIDI input**. Select the driver,
   device and channel. To use several MIDI channels, select all channels.
2. Click **LEARN**, then click a key, button or dial. The display shows the target.
   Alternatively right-click a control to start learning. Right-click LEARN
   itself to assign its remote shortcut.
3. For buttons, press a MIDI key or operate a CC switch. For a dial, turn a
   MIDI CC control. The learning event is consumed. Move it again to play.
4. Right-click a dial and select **Relative CC (1 / 127)** for a controller
   that sends 1 clockwise and 127 counterclockwise. Absolute CC sends the
   difference between successive values, with the first value serving as
   the reference after loading. Relative values 1–63 increment, 65–127
   decrement, and 0 and 64 are neutral.
5. Right-click a control to forget it. **MIDI assignments** lists all mappings
   and offers a clear-all action. Click CANCEL to leave learning.

Assignments distinguish channels, notes and CC numbers. Reusing an input
moves it to the new target. Note-off or note-on velocity zero releases a key.
CC buttons press at 64 or above and release below 64. File buttons open local
dialogs. Unmapped messages and real-time events reach the firmware. SysEx
input and MIDI output are not provided. MIDI devices may need reselection on
a different computer.

## Audio and patch recall

Gate controls up to 16 pitch lanes on MIDI channel 1. On a rising edge,
0 V selects MIDI 60, pitch rounds to semitones, and 0–10 V velocity maps to
1–127 (unpatched 8 V). Each falling edge releases the latched note.
The worker queues stereo audio at 44.1 kHz. Rack reads it with linear
interpolation and a nominal full scale of ±5 V. The Windows render worker uses a private
high-resolution timer and targets 2,304 queued stereo frames (about 52 ms).
The fallback for systems without high-resolution timers is 2,816 frames
(about 64 ms). Rack's device buffering adds its own latency.

For a local dropout check, compile demo_probe.cpp in place of standalone.cpp
in an isolated test profile only. Open Night Glass with its trusted snapshot
and the dependencies listed in the demo guide. Use 48 kHz, 256 samples,
eight Rack threads, a 15-second autosave interval and 60 fps. The probe runs
the transport, jumps between views, stops and resets, then closes Rack.
Check the final `DEMO audio` log line for `gaps=0 missing=0` and the playback
lines for nonzero peaks on both channels. The counters measure Pocketport
queue starvation. They do not measure dropouts downstream of the module.

Rack stores MIDI mappings, keyboard mode and the FM1 Open project and simulator
flash in the patch. With the verified Empty Dock, **MODULE → Embed Dock in Rack
patch** defaults to on. Save the device's presets first and then save in Rack.
The .vcv includes the firmware, installed modules in flash, settings and banks.
A second computer needs a compatible Pocketport build. No separate .dock files
are needed. On an unfamiliar snapshot, inspect the module list and choose
**MODULE → Trust and start this Dock** only for a trusted patch. The digest
checks integrity, not authorship. Confirm permission to share all included
software and personal data before distributing a patch.

Turning embedding off leaves only the local snapshot reference on the next save.
Other .fwsc firmware always uses local mode. Snapshots are kept under the
profile's FM1 directory, keyed by SHA-256. Back up build/fm1/profile/FM1 before
cleaning build output. Neither mode restores CPU registers, held notes, unsaved
guest RAM, playback position or delay tails.

## Verify the build

With the experimental profile closed, run the following from the worktree root.

    $example = "./audio/src/fm1/examples/Blue Orbit.fm1"
    ./audio/src/fm1/start.ps1 -ProbePackage $example
    ./audio/src/fm1/start.ps1 -ProbePackage $example -Reopen

For Dock, set SC_DOCK_TEST to an absolute .dock path and pass the Empty .fwsc as
-ProbePackage. The first run tests the module's process function at 48 kHz,
sends MIDI, invokes panel handlers and serializes a compressed one-module QA fixture.
-Reopen starts a fresh Rack process from that fixture. For your own freshly generated
Dock fixture, adding -TrustTransferTest explicitly approves starting that fixture
in a new isolated profile. This checks that the image was initially held for
approval and that all 53 assignments survived. Do not use this flag for unknown
patches. Set SC_DOCK_FIXTURES to a folder containing fm6.dock and arp2600.dock
to run the two-module Rust management test with the real instruments. Inspect log.txt and the
two bottom-up RGBA captures under build/fm1/qa.
The optional build.ps1 -TestPackage argument runs a separate Rust smoke test
with [Dock 0.7](https://github.com/joakimeriksson/fm1-dock/blob/16804e76c4f3e8f6550127f5afadece1003d3168/docs/fm1-dock-0.7.fwsc).
