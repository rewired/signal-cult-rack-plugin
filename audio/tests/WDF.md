# Comparing magnetic models and diode clipping

[Signal Cult for VCV Rack](https://docs.signal-cult.works/)

The [ADC presentation](https://data.audio.dev/talks/2022/recent-trends-in-virtual-analog-modeling-based-on-nonlinear-wave-digital-filters/slides.pdf) motivates these experiments, particularly slides 22–23 and 53–58. All component values and magnetic coefficients below are design choices. No physical device was measured and no neural network was trained.

## Try the three comparisons

Use the module context menu. Existing patches retain their previous defaults. The options are Rack parameters and support undo. Turn the monitoring level down before changing drive models.

* **Hot Cathode** — Select a power tube such as EL84. Under **Transformer core**, compare **Nominal** with **Dynamic hysteresis** using low bass pulses. Watch Flux on the monitor output. The same cubic saturation remains active. A different core resets the power stage with the existing transition ramp. The preamp models do not use this menu.
* **Tape** — Enable magnetic recording. Under **Magnetic response**, compare **Original** with **Rate-dependent**. Record the same input twice, then compare the takes. Playback of an existing take stays unchanged. Soft clip bypasses this option.
* **Filter Rite** — Choose **LPDL Classic**, open the cutoff and raise Drive. Under **LPDL Classic input**, compare **Original**, **WDF** and **WDF + ADAA**. This option applies to every LPDL Classic step in the module. The WDF input can change level even at zero Drive. Compare B and C to isolate antialiasing. Other filter types retain their existing inputs.

## Shared DSP

The Audio library lives in [src/shared/dsp](../src/shared/dsp/). Each channel owns its state. Processing has fixed work and requires no new allocation or locks.

* MagneticMemory uses a scalar play operator followed by exponential relaxation. The transformer uses normalized AC flux and two branches with radii 0.012 and 0.065, time constants 70 and 320 microseconds and weights 0.32 and 0.16. The solver advances them once per oversample and includes their current in primary balance. This is an analytical approximation of an inverse magnetic loop.
* Tape replaces 25 percentage points of the 72% reversible contribution with a delayed population (radius 0.055, 32 microseconds, driven by the equilibrium magnetization at twice the host rate). The original pinned population stays active. The mix ramps over 5 ms while writing.
* WDF voltage-wave ports support resistors, sources, capacitors, inductors, series and parallel connections, an ideal transformer and antiparallel piecewise-linear diodes. The clipper uses a 2.2 kΩ source, 2.2 nF shunt and 0.55 V knees with 120 Ω conducting resistance. Only the clipper uses WDF. The existing ladder and tube solvers remain intact.
* First-order ADAA integrates the solved diode voltage over the incident-wave interval. The capacitor receives the instantaneous reflected wave. This limits the extra averaging to the output, with approximately half a sample of delay in the linear region and some treble loss. The two WDF settings share the same state and compute both outputs for a 5 ms transition.

## Reproduce

From audio/ with the SDK and runtime configured as in [Verification](README.md), run

~~~sh
make test-wdf test-hot-cathode test-tape test-filtercult RACK_DIR="$RACK_DIR"
mkdir -p build/listen
cd build/listen
../check-wdf render
python ../../tests/wdf_listen.py
~~~

The Python helper uses NumPy. Each mono WAV contains four seconds per version separated by half a second of silence. A is the original, B the alternative, C the WDF input with ADAA. Signals are 49 Hz bursts followed by a sweep mixed with a 997 Hz tone. RMS is matched over each full segment after short edge fades. The bench exercises individual DSP stages at 48 kHz. Rack's surrounding gain controls, resamplers and Tape transport are outside this timing and listening comparison.

## Local observations

Median of seven Windows x64 runs with GCC 10.2, -O3 and finite-math-only disabled. Values in nanoseconds per input sample include the test loop. These figures vary by machine.

| Stage | A | B | C |
| --- | ---: | ---: | ---: |
| EL84 single-ended | 241.56 | 281.54 | |
| Tape magnet | 114.06 | 116.88 | |
| LPDL Classic | 61.06 | 71.89 | 71.99 |

For a 3 V peak, 9973 Hz sine at the isolated clipper, residual power after fundamental removal fell from −10.55 to −20.80 dBc at 44.1 kHz and from −10.29 to −19.55 dBc at 48 kHz. The stimulus puts all odd harmonics from the third upward above Nyquist. These figures describe this input and stage only. They do not establish lower aliasing across the entire filter or a preference in listening tests.

The RMS of the level-matched difference relative to A was 1.25% for the transformer, 10.13% for Tape and 13.26% / 23.39% for LPDL B / C. This includes phase shifts. The stress test covers 44.1, 48, 96 and 192 kHz, all five power devices, both output topologies and changing filter and Tape settings.

To check the combined Windows binary in an isolated Rack developer profile, put the staged SignalCult folder in the profile's plugins directory and use the same compile_test helper as in the verification guide.

~~~sh
compile_test tests/wdf_rack.cpp -o build/wdf-rack.exe
build/wdf-rack.exe "$RACK_HOME" "$PWD/build/profile"
~~~

The host constructs fresh instances of all three models from the loaded plugin and checks that the new option survives a round trip through Rack parameter JSON.

The next documentation pass should add the three menu choices to the English manual and its translations and refresh the offline manual.
