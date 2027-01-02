# HERTZ listening lab

[Signal Cult](https://docs.signal-cult.works/) · Local DSP experiment for Audio

Open [build/Hertz.html](build/Hertz.html) in Edge or Chrome. No server, Rack session or audio device settings are required. Start at low volume. Space toggles playback. A and B select time-aligned buffers, X selects a hidden reference until you request a new trial or change a parameter. WAV export uses the displayed signal level before the monitor volume.

## Signal path

- A uses the oscillator template from [Fundamental 2.6.4](https://github.com/VCVRack/Fundamental/blob/e0ade9a23a9b41124ea3f4ec9aa2cb0b98c2529e/src/VCO.cpp). The browser builds a single lane with boolean masks. A native SIMD build generates the MinBLEP kernel and verification vector. The driver supplies normalized amplitude, Hz, sync voltage and pulse width directly, bypassing Rack pitch conversion, panel controls and output voltage scaling.
- B uses a bidirectional phase accumulator with an asymmetric piecewise triangle, curved ramps, a saturating sine shaper and a one-pole output stage. Shape controls several parameters together. Eight internal steps per sample feed a 193-tap symmetric FIR. This is a behavioral experiment without measured component calibration. Drift uses two slow sinusoids. The paired test uses symmetric sine coupling of phase differences, without power supply simulation.
- Both engines receive identical sampled control signals at 48 kHz. Each change renders five seconds in a worker after 50 ms of pre-roll. Pair mode compares two independent reference voices to two HERTZ voices. The four-octave sweep is exponential. Voices are compared at the same transport position without compensating their different filter phase responses.
- After DC removal the optional RMS match targets 0.25, with common peak protection at 0.86. This is a power match, not perceptual loudness normalization. The loop overlaps 40 ms. Switching fades over 15 ms. The charts read both buffers before the playback fades. The spectrum shows peak sinusoidal amplitude relative to full scale. Exports are mono PCM16, 48 kHz, without the loop splice.
- No Rack plugin binaries or user profile files are installed. This prototype does not implement full PM, sub outputs, component tolerances, a calibrated hardware model or polyphony.

## Native Rack listening fixture

Use [Hertz-Rack.cmd](Hertz-Rack.cmd) to reopen Rack with the dedicated user directory. The private test DLL implements only HertzLab and uses the SignalCult slug. Keep it confined to this profile. Opening the patch in the main profile would leave the fixture missing. Close the listening instance before relaunching it.

Shift+1 centers the A/B monitor. Click RUN to hear the selected source. LISTEN toggles between Reference A and HERTZ. The upper trace shows A, the lower one B. WAVE selects sine, triangle, saw or pulse on both. Leave the external reference at its saved settings. For through-zero FM, turn FM DEPTH above 220 Hz at the initial pitch. For beating, return FM DEPTH to zero, switch SINGLE to DOUBLE and raise PULL past the 1 Hz OFFSET. A remains one VCV oscillator in this Rack fixture. The LEVEL control feeds both channels. RST resets the HERTZ core and modulator. RUN mutes the monitor and pauses modulation, leaving the free oscillators visible. The monitor uses a bounded rolling RMS correction rather than the browser's whole-buffer match.

The personal test profile selects Line (Steinberg UR816C), 48 kHz, 256 samples. Hertz-Neutral.vcv leaves the output device unselected. The fixture uses [VCV VCO](https://library.vcvrack.com/Fundamental/VCO), [Scope](https://library.vcvrack.com/Fundamental/Scope), [Audio 2](https://library.vcvrack.com/Core/AudioInterface2), [GLUE](https://library.vcvrack.com/Stoermelder-P1/Glue), [GOTO](https://library.vcvrack.com/Stoermelder-P1/Goto) and [Cable Colour Key](https://library.vcvrack.com/Inklen-CableColourKey/CableColourKey).

After building the browser lab, run `python rack_build.py` in the same directory with the test instances closed. This builds a private audition harness only. There are no changes to the production module registry.

## Rebuild on the workspace Windows host

Use Python 3, Node, MinGW-w64 in D:/msys64/mingw64/bin, Rack SDK 2.6.6 in tools/vector-sdk/Rack-SDK, and the workspace Zig 0.13 compiler in tools/wasm-compiler. Run the following in this directory.

```powershell
python build.py
$env:NODE_PATH='G:/__DEV/vcv/tools/browser-testing/node_modules'
node browser.cjs
```

The first build downloads public source dependencies to the ignored build directory. Use a fresh build directory to regenerate. The build compares all four native VCO outputs to the WASM port across 48,000 frames including hard and soft sync, checks pitch, finite output and coupling. Browser tests use headless Edge to exercise playback, levels, blind switching, all presets, controls, narrow layout and WAV export.

## Upstream sources

- [Fundamental](https://github.com/VCVRack/Fundamental/blob/v2.6.4/LICENSE.md), copyright VCV, GPL-3.0-or-later. Only DSP code is used.
- [Rack](https://github.com/VCVRack/Rack/blob/v2/LICENSE.md), copyright VCV, GPLv3. The build uses SDK filter and MinBLEP templates and a hash-checked impulse generator.
- [PFFFT](https://github.com/avaneev/pffft/tree/20a601531c96b736d3e9a5e204eda768f86741d5), Julien Pommier, Hayati Ayguen and FFTPACK contributors. Used in the native build only. See source headers for terms.
- Oxanium SemiBold from the shared kit, SIL OFL 1.1. The original horizontal Signal Cult artwork is embedded in the lab template.

Keep this development build local. See the [project license](../../../LICENSE).
## Standalone Rack modules

Build the combined plugin and run `python audio/tools/hertz/rack_profile.py --modules` at the repository root.
The new fixture uses `LabHertz` and `LabDoubleHertz` and leaves previous patch files intact.
Use `Oscillators-Rack.cmd` to open the private stereo fixture. The device-neutral copy lives in
`build/Hertz-Rack/Lab-Oscillators-Neutral.vcv`. Shift+1 goes to RUN and RST, Shift+6 frames the instruments.
RUN gates HERTZ MIX on the left and DOUBLE HERTZ SUM on the right. RST sends both a sync pulse.
Keep the volume low. The free-running voices continue while the gates are closed.

SHAPE moves from sine through triangle and saw to pulse at 0, 33⅓, 66⅔ and 100 percent.
At full Influence, 0 to 10 V covers the sweep from a zero base. On HERTZ the four dedicated outputs
remain available, PWM sets pulse width and SUB blends the octave divider into MIX.
On DOUBLE HERTZ the two shapes feed the cross-modulators. A pitch also controls B until B is patched.

OCT defaults to FULL (20 Hz to 20 kHz). HERTZ and A start at 220 Hz and B
at 221 Hz. Right-click TUNE to enter Hz. OCT steps from −2 to +5, centred on
220 Hz at 0. TUNE spans one octave either side in these positions. At full
Influence OCT transposes in whole octaves per volt, retaining the FULL scale
when selected. FINE covers ±100 cents. V/OCT remains continuous.
The base frequency is constrained to the audio range. Through-zero modulation
can still cross zero. All six final outputs on each instrument, including
SUB and MIX, pass through a permanent fourth-order 20 Hz Butterworth high-pass.
A 10 Hz fundamental is attenuated by about 24.1 dB. Harmonics remain.

**Lab patch change.** FULL tuning above 20 Hz is retained. Check the pitch
of older LFO, LOW, MID and HIGH patches before monitoring. Select FULL and
enter the intended Hz again. For slow control signals patch HUYGENS instead.
Existing cable IDs are unchanged. Personal patches are not rewritten.

Drag the centre vertically to tune, the ring to set signed Influence. Right-click for numeric entry.

The listening fixture uses [Pulses](https://library.vcvrack.com/Fundamental/Pulses),
[VCA](https://library.vcvrack.com/Fundamental/VCA), [Scope](https://library.vcvrack.com/Fundamental/Scope),
[Audio 2](https://library.vcvrack.com/Core/AudioInterface2),
[PatchMaster](https://library.vcvrack.com/MindMeldModular/PatchMaster),
[GLUE](https://library.vcvrack.com/Stoermelder-P1/Glue),
[GOTO](https://library.vcvrack.com/Stoermelder-P1/Goto) and
[Cable Colour Key](https://library.vcvrack.com/Inklen-CableColourKey/CableColourKey).

## Output stage comparison

Run `python audio/tools/hertz/stage_listen.py` with NumPy and g++ on PATH.
Open `build/Hertz-Output-Stages.html` in Edge or Chrome. Start at low volume.
Use A through D during playback. Each two-second loop uses the Rack voice
at 48 kHz after a one-second warmup. The page matches each clip to 0.125
RMS and switches synchronously with an 18 ms fade. Rack uses static trims
and a 5 ms transition so changes in dynamics remain audible.

- DIRECT bypasses the stage and ignores DRIVE.
- DIODE uses the shared WDF clipper with first-order ADAA.
- IRON uses a low-frequency flux state and two magnetic memory elements.
- HYBRID feeds the diode output into that magnetic stage.

These are experimental responses. No specific transformer was measured.
With DOUBLE HERTZ, listen to B alone while A runs at 55 Hz. IRON and
HYBRID let both oscillators load the same core within each voice. A can
modulate the gain of B without mixing A into B. The stage precedes the
output matrix and follows the FM feedback taps. HERTZ uses independent
stages for each waveform before sub mixing.

## HUYGENS and DOUBLE HUYGENS

These instruments output control voltages only. Keep them out of the monitor path.
RATE spans 0.01–20 Hz (100 seconds to 50 ms). Its tooltip also shows the period.
RATE CV tracks 1 V/oct. SHAPE moves continuously from sine through triangle and
saw to pulse. WIDTH sets pulse and gate duty cycle. PHASE applies an output
offset in degrees. LEVEL scales BI (±5 V) and UNI (0–10 V), leaving gates at
0/10 V. On HUYGENS, INV inverts BI and 90° advances by a quarter cycle.
SKEW moves the midpoint of the non-pulse waveforms. EOC emits 10 V for 1 ms
on wrap or reset.

Patch CLK and send two rising edges to acquire tempo and align phase.
Select a clock ratio from /16 to x16. The last period is retained until
another edge or disconnection. Disconnect CLK to return to the free rate.
RST restarts the internal cycles. Each polyphonic voice tracks its own clock.

On DOUBLE HUYGENS start at 1 and 1.1 Hz. Watch both BI outputs on a scope.
Raise SYMPATHY to narrow the speed difference and capture the pair. Change
IN PHASE to ANTI to target half a cycle of separation. Reset starts the
second cycle half a turn later in ANTI. The light indicates equal speeds
within 0.001 Hz while coupling is active. Different shapes, phase offsets
or a small residual phase error can persist when locked. The coupling
strength depends on the slower oscillator. Widely spaced rates can slip.

## Additional laboratory instruments

All four use the same three pairs of inputs on the left. The first audio
or CV voice drives each display. FESSENDEN, HELMHOLTZ and BROWN process
up to sixteen independent channels. LISSAJOUS uses the first channel.
The two audio instruments use the permanent 20 Hz high-pass after the
output matrix. Their optional circuit models are off by default, stored
per module and crossfaded over 5 ms. BROWN and LISSAJOUS carry DC.

### FESSENDEN

Patch a sine into IN L. IN R follows L when unpatched. RANGE sets the
maximum shift from 1 to 10000 Hz. SHIFT sweeps the signed fraction of
that range. Add FINE (±1 Hz) and FM (100 Hz/V). UP and DOWN are the
opposite frequency translations of the mono sum. RING uses the carrier
directly. A 440 Hz tone at +25 Hz produces 465 and 415 Hz respectively.
BALANCE selects between the two sidebands for the feedback path. SEND
carries their soft-limited mono blend. RETURN replaces the internal
feedback source. PHASE offsets the stereo carriers, WIDTH blends the
wet channels towards mono and MIX sets the dry/wet blend for L/R.

Enable **Diode feedback (WDF + ADAA)** in the context menu and raise
FEEDBACK from zero to compare the nonlinear feedback path. UP and DOWN
use quadrature allpass cascades. The wet signal is phase shifted even
when translation is zero.

### HELMHOLTZ

Trigger STRIKE for a short excitation or feed audio into IN. ROOT tracks
V/OCT. SPREAD raises each mode number to the selected exponent, with
1 giving the harmonic series. EXCITE controls drive. DECAY is the time
for the fundamental to fall by 60 dB when uncoupled. DAMP shortens higher
modes. COUPLE transfers energy between neighbours by pair rotations.
Listen to ODD/EVEN or LOW/HIGH in isolation. WIDTH separates alternating
modes in L/R and MIX adds the dry input. The eight bars show pickup energy.
Enable **Magnetic output transformer** to drive a shared magnetic core
from all eight pickups of each voice. It affects wet outputs only.

### BROWN

A and B are bounded random walks. With no clock RATE A/B set steps per
second. Two rising CLOCK edges establish the external tempo, after which
the rate values act as steps per clock period. Unpatch to return to free
running. SKEW biases each walk, SLEW smooths the steps and LINK attracts B
towards A or its inverse at B updates. Try equal rates and LINK at −100%.
RESET recentres the walks and clears the held value. DRIFT sets the level
of a slow mean-reverting process. NOISE controls white noise. SAMPLE
captures that noise into HOLD, with A steps as the unpatched trigger.
SUM combines the two walks and drift. Use these ±5 V outputs for CV.

### LISSAJOUS

Patch two sine waves in a 2:3 ratio into X and Y. Z controls intensity
from 0 to 10 V. SYNC clears history on rising edges and repeats the gate
at the output. GAIN X/Y, ROTATE, radial BEND and ZOOM transform the
coordinates before the X/Y outputs. TRAIL sets the time window, capped
at 32768 samples. FOCUS sets stroke width and BEAM controls brightness.
The display and vector representation sample at most 1024 points.
Connect VEC to Vector Render, IMAGE to Monitor or MASK to a mask input.
The same timed scene drives all three graph outputs.

Compile `audio/tests/quartet.cpp` as C++17 with assertions enabled to
check sidebands, modal decay, analogue options and linked random walks.
