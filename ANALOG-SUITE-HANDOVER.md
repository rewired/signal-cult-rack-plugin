# Signal Cult Audio · Native analog suite handover

[Signal Cult for VCV Rack](https://docs.signal-cult.works/) · [Plugin guidance](AGENTS.md) · [Shared Kit governance](shared/kit/guidelines/GOVERNANCE.md)

## Resume here

Björn selected **all seven** native Rack modules. Build them in C++ under the combined SignalCult plugin. Keep the whole signal path in Rack. Exclude VST3, Patchport, JUCE, firmware, external processes and original hardware artwork. The names, knob sets, output layouts, numerical models and sequence below are working proposals. No release, installation or publication requested.

**Implementation update** — All seven native models are registered at d3deff1. See [the engines and panels](audio/src/analog/), [parameter and port definitions](audio/src/analog/layout.hpp) and [host-independent tests](audio/tests/analog.cpp). Run the Audio Makefile target `test-analog` with the Rack SDK configured. Docs branch `feature/analog-suite-docs` owns the illustrated manual. The design notes below record the original proposals. Current implementations use bounded behavioural models, with no hardware matching claim.

Windows combined build and 102-model registration passed. The isolated Rack 2.6.6 host exercised the four polyphonic models at 16 channels, the three mono models, and first-knob base and ring drags with and without CV in both themes. Signal tests passed at 44.1, 48, 96 and 192 kHz. Further work includes listening tests, full route-transition and aliasing measurements, CPU profiling, reload testing and non-Windows builds. No installation or release.

- Continue in `G:/__DEV/vcv/worktrees/feature-analog-suite` (also accessible through D:/__DEV/vcv), branch `feature/analog-suite` of signal-cult-rack-plugin. Base `41318453d600afe28f813843c7d0decadc8f6257` is local main with Tension and Revenant, four commits ahead of origin/main at creation. Preserve those commits. Recheck status, branch and base before editing.
- Link and Asio initialized at the pinned revisions. Rack SDK in `../../tools/vector-sdk/Rack-SDK`. Windows tools in `D:/msys64/mingw64/bin` and `D:/msys64/usr/bin` (in that PATH order). GCC 10.2, jq 1.6. System make was missing. A verified GNU Make 4.3 executable from the local MSYS2 package cache is in ignored `build/make.exe` in this worktree only. Its version check passed. A fresh checkout needs its own make. Use LDFLAGS=-s in the environment to keep local Windows test links small.
## Independent design and evidence

[Lemus](https://lemusdev.org/) is a useful reference for circuit behaviour and verification. Its [repository](https://github.com/lemus-dev/lemus) declares AGPLv3. Signal Cult declares GPL-3.0-or-later. Source inspection has occurred, so this is not a formal clean-room process. Develop original equations, implementation, calibration, tests and graphics from documented principles, public schematics and our own measurements. Keep a derivation and provenance record per core. Do not copy Lemus source, literal tables, fitted constants, assets, ROMs, fixture recordings or original presets.

[German copyright law §69a(2)](https://www.gesetze-im-internet.de/urhg/__69a.html) distinguishes underlying ideas from protected expression. Direct reuse would require a separate licensing assessment including [GPLv3 §13](https://spdx.org/licenses/GPL-3.0-only.html), [AGPLv3 §13](https://github.com/lemus-dev/lemus/blob/main/LICENSE), third-party files and actual remote interaction. The presence of Link alone does not settle that question. No legal clearance or hardware accuracy claim is implied.

## Seven designs and their first acceptance tests

### 1. MORPH · polyphonic stereo pole mixer

**Finding.** Xpander uses two firmware-controlled processors and a four-stage CEM3372 with selectable combinations of stage signals. Lemus describes 15 musical modes and tests 16 switch settings. These counts describe different things. The useful idea is a shared cascade with signed taps. Its behaviour can be explored independently of the original processors and resistor values.

**Build.** Use four stateful integrators with a feedback solution, adjustable pole spread and controlled saturation. Derive our own mix vectors from a direct tap and the four stage outputs. Start with low-pass, high-pass, band-pass, notch and all-pass endpoints. For equal linear stages derive high-pass from the expansion of (1 − L)⁴, where L is one low-pass stage. Revalidate under feedback and spread. Interpolate signed weights between A and B on one running core. Keep intentional nulls and bound gain compensation near cancellation. Expose frequency, resonance, morph, spread, drive, symmetry, stereo offset and mix. Explore P1–P4, main stereo and complementary taps. Define “inverse” explicitly before labelling a jack. Four-corner XY is optional.

**Test.** Measure endpoint magnitude and phase, sweep through silence-prone combinations, test resonance onset, 16 channels, independent L/R state, fast CV and sample-rate changes. Compare against [Filter Rite](audio/src/filtercult/catalogue.hpp) for musical differentiation.

### 2. AFTERGLOW · stereo optical dynamics

**Finding.** The LA-2A model couples the light source to fast and slow photocell processes. Sustained exposure slows recovery. Lemus also simulates tubes, transformers and supply behaviour. Its reported heavy-reduction CPU figure is about 17% of one core. This is not a budget for our implementation.

**Build.** Sidechain weighting → detector → light state → fast attenuation plus slow exposure memory → gain cell. Compare feedback detection with a bounded feed-forward approximation. Separate memory amount, recovery and light persistence. Include reduction, gain, colour, emphasis, stereo link and parallel mix. External sidechain, direct Light CV and reset. Output stereo, gain reduction, light and memory CV for audio or video modulation. Decide and document the reduction-CV scale.

**Test.** Match initial attenuation for short and sustained bursts, then compare release trajectories. Check linked gain on a one-sided transient, silence, CV-only control, reset, extreme makeup gain and dry/wet alignment.

### 3. CORROSION · nonlinear distortion

**Finding.** RAT character comes from frequency-dependent gain, bandwidth and slew constraints, diode conduction and post-filtering. Lemus solves a nonlinear circuit at 8× and reports residual treble differences against hardware. Do not treat the simulation as ground truth.

**Build.** Shape bass before gain, model a bandwidth- and slope-limited amplifier, apply a controllable asymmetric clipper and sweep a post low-pass. Explore silicon, germanium, LED, asymmetric, soft and open behaviours with original transfer curves. Drive, weight, slew, threshold, symmetry, filter, supply voltage, blend and level. Reuse suitable [AMP](audio/src/ampcone/amp.hpp) and [CONE](audio/src/ampcone/cone.hpp) half-band machinery after verifying delay and scaling. Keep the pedal useful in front of AMP and CONE.

**Test.** Compare 2×, 4× and 8× against an offline high-rate reference. Measure foldback products, DC under asymmetry, transient slew, bypass gain and parallel phase. Start here if validating oversampling separately.

### 4. FERAL · coupled resonant filters

**Finding.** The MS-20 uses an interacting high-pass and low-pass with distinct early KORG35 and later OTA designs. Lemus runs its audio path at 4×. Its later revision calibration rests on limited recordings. Its full synth reportedly takes around 20–37% of a core in selected tests on an Apple M-series machine.

**Build.** Start with two independently resonant, saturating sections. HP → LP, LP → HP, parallel, cross-feedback, stereo split and dual independent routing. Separate cutoff and peak controls, drive, coupling, feedback, character and tracking. Offer separate taps and combined audio. Explicitly define feedback delay or solver and bound energy at resonance. Avoid switching discontinuities.

**Test.** Measure slopes and oscillation onset per stage. Exercise both peaks at maximum, zero input, feedback reversal, changing sample rates and route switching. Check recovery after overload and denormal behaviour.

### 5. ARTICULATION · reusable expression processor

**Finding.** A TB-303 accent changes modulation decay, a resonance-dependent filter sweep and amplifier response. Residual charge affects consecutive accents. [Drift](audio/src/drift/plugin.cpp) already produces pitch, gate and velocity and has legato and glide. Decide which module owns glide per patch.

**Build.** Implement the event and envelope core once and share it with VENOM. Accept V/oct, gate, velocity, explicit accent and slide. Specify gate ties, retrigger rules, velocity sampling, explicit override priority and slide timing. Expose pitched glide, gate, filter envelope, amplifier envelope, accent sweep and accent memory. Allow independent normal and accented decays. Avoid applying portamento twice.

**Test.** Compare isolated accents with repeated accents, equal pitches, ties, overlapping gate and pitch changes, zero-length glide and disconnected inputs. Verify identical trajectories in VENOM for identical events.

### 6. VENOM · monophonic bass voice

**Finding.** The TB-303 analogue voice is separable from the sequencer. The latter uses a CPU ROM in Lemus. Drift can supply the musical events. Signal Cult already has [AcidFilter](audio/src/filtercult/oxo/AcidFilter.hpp) with unequal pole rates, implicit feedback and output coupling, plus a separate [diode ladder approximation](audio/src/filtercult/oxo/Filter.hpp). Do not assume either is a hardware match.

**Build.** Band-limited saw and shaped pulse, ARTICULATION core, resonant filter and VCA. Add external audio before the filter. Tune, shape, cutoff, resonance, envelope amount, decay, accent, accent decay, slide, drive and memory. Prototype with the existing filter first. Add a dedicated nonlinear core only if comparisons justify it.

**Test.** Verify V/oct, oscillator aliasing, note transitions, external input normalisation, accent interaction at multiple resonances and VCA closure. Drive with Drift and with independent test signals.

### 7. EXTRACT · external signal analysis

**Finding.** The MS-20 external signal processor suggests a separate analysis module. Confidence and transient outputs are Signal Cult extensions.

**Build.** Condition and band-limit input. Separate envelope, hysteretic gate and transient paths from a monophonic pitch estimator with confidence. Output envelope, V/oct, gate, trigger, band audio and confidence. Compare period tracking against bounded windowed autocorrelation. Define low-confidence pitch hold, minimum detectable frequency and latency. Keep trigger response independent of pitch analysis latency.

**Test.** Use calibrated sines, changing pitches, missing fundamentals, noise, silence, drum hits and chords. Report cents error, detection delay, false triggers and confidence decay. Avoid implying reliable chord transcription.

## Integration checklist

1. Keep DSP plugin-local under Audio, including shared voice logic. Shared Kit owns reusable UI. Review [architecture](shared/kit/guidelines/PLUGIN-ARCHITECTURE.md), [controls](shared/kit/guidelines/PANEL-CONTROLS.md), [panel example](audio/src/ampcone/panel.hpp) and the workspace style guides. No allocation, locks or unbounded iteration in the audio callback.
2. Use CvBankModule and CvBankPanel, registerCvRow, addCvKnobPair, shared SchmittGate, brand and screws. Preserve signed Influence, channel display and reversible input banks. Test both drag regions with and without CV in Light and Dark at 100%.
3. Add sources to [audio/Makefile](audio/Makefile), register in [audio/src/plugin.cpp](audio/src/plugin.cpp), append matching [audio/plugin.json](audio/plugin.json) entries, preserve IDs and author. Check for name collisions. Run `python assemble.py manifest` and `python assemble.py check`, then build Audio, Video and Link together at the root. Keep the existing version until a release is requested.
4. Test at 44.1, 48, 96 and 192 kHz. Record worst-case CPU, output bounds, latency, non-finite handling, bypass, reset, polyphony and reload. Compare against circuit calculations or independent SPICE models and properly licensed measurements. Separate solver agreement from hardware evidence.
5. For manual and example work use separate matching worktrees in Docs and Patches. English first, real Rack captures, interactive markers, offline HTML and desktop/mobile verification. Follow workspace patch requirements. Suggested listening chain: Drift → ARTICULATION → Overchoir → MORPH, alongside Drift → VENOM → FERAL. Mix into CORROSION → AFTERGLOW → Tension. Try EXTRACT on the dry signal and use AFTERGLOW memory to modulate visuals.

## Reference ledger

Links follow upstream main. Git blob IDs identify the individual file contents checked at handoff. No external files were vendored.

| Lemus file | Git blob |
| --- | --- |
| [LICENSE](https://github.com/lemus-dev/lemus/blob/main/LICENSE) | `be3f7b28e564e7dd05eaf59d64adba1a4065ac0e` |
| [README.md](https://github.com/lemus-dev/lemus/blob/main/README.md) | `7973a306877e72e9f001d389a012bd48efd66434` |
| [machines/rat/README.md](https://github.com/lemus-dev/lemus/blob/main/machines/rat/README.md) | `2343ec6aa698b4d7aee05ab5e1146bf8eba193b8` |
| [machines/ms20/README.md](https://github.com/lemus-dev/lemus/blob/main/machines/ms20/README.md) | `efedca2ea2fec870a019def5a7600f00c9e1d897` |
| [machines/tb303/README.md](https://github.com/lemus-dev/lemus/blob/main/machines/tb303/README.md) | `5e29035047c4d3033cc0ffaaaee6cae639b3b01c` |
| [machines/la2a/README.md](https://github.com/lemus-dev/lemus/blob/main/machines/la2a/README.md) | `35199f95237966f44d6489e0ccea6fcdde4fabc6` |
| [machines/xpander/README.md](https://github.com/lemus-dev/lemus/blob/main/machines/xpander/README.md) | `0acf478a8db1c1b83208145d4050fe3b6fe615ce` |
| [machines/rat/core/devices.h](https://github.com/lemus-dev/lemus/blob/main/machines/rat/core/devices.h) | `91029897c0327a487088738083fe9b91f4af5ee0` |
| [machines/rat/tools/compare/spice_check.py](https://github.com/lemus-dev/lemus/blob/main/machines/rat/tools/compare/spice_check.py) | `5fd7b57dfe2eec01b6f3e251daf70f875e538d5a` |
| [machines/la2a/core/t4.h](https://github.com/lemus-dev/lemus/blob/main/machines/la2a/core/t4.h) | `9b1c4340c54889924447995c137e5f5f1dfc013b` |
| [machines/la2a/tools/service/check.py](https://github.com/lemus-dev/lemus/blob/main/machines/la2a/tools/service/check.py) | `ea00e4e470e41d1b3ac28d14d162ba671dab5b04` |
| [machines/tb303/core/voice.cpp](https://github.com/lemus-dev/lemus/blob/main/machines/tb303/core/voice.cpp) | `1533f9341a581987def3b1a6aa5c478c007b94ca` |
| [machines/tb303/tools/service/check.py](https://github.com/lemus-dev/lemus/blob/main/machines/tb303/tools/service/check.py) | `2d1999eedf9024f83e4c8eda040d3b0c0b14164c` |
| [machines/xpander/core/voice.cpp](https://github.com/lemus-dev/lemus/blob/main/machines/xpander/core/voice.cpp) | `153b1afa3e6d111909c444fbff4b6fdb21691c48` |
| [machines/xpander/core/cem3372.cpp](https://github.com/lemus-dev/lemus/blob/main/machines/xpander/core/cem3372.cpp) | `ac768ae0a109f88e229bf441d544f16153461acd` |
| [machines/xpander/docs/model.md](https://github.com/lemus-dev/lemus/blob/main/machines/xpander/docs/model.md) | `868089b152cf7f78bbf7707eef650f4c509eeae1` |
| [machines/xpander/tools/spice/suite.py](https://github.com/lemus-dev/lemus/blob/main/machines/xpander/tools/spice/suite.py) | `7b95c25a84c619eeb06f61c7cf95c57d4238fb45` |
| [machines/ms20/core/board.h](https://github.com/lemus-dev/lemus/blob/main/machines/ms20/core/board.h) | `a98dbd2ea96a300f69b4da691aaa45284dda850f` |
| [machines/ms20/docs/circuit/filters.md](https://github.com/lemus-dev/lemus/blob/main/machines/ms20/docs/circuit/filters.md) | `991749c980393362ad6a5bcd4464a95d015268c3` |
| [machines/ms20/docs/model.md](https://github.com/lemus-dev/lemus/blob/main/machines/ms20/docs/model.md) | `da837e46f545eac890abe972c7a16d0344ec02db` |
