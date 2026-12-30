# Triode stage reference model

[Signal Cult for VCV Rack](https://docs.signal-cult.works/)

The triode stage provides a numerical reference for Audio development. Hot Cathode uses the buffered circuit described below.

## Adding another device

A single triode section provides `currents(plateV, gridV)` and `capacitance`.
Both voltages are relative to the cathode. Return plate and grid currents in
amperes, positive into the device. Supply the three interelectrode capacitances
in farads. The current function must be deterministic and tolerate trial voltages
outside the fitted region during the solve. Use a separate device type for
each characteristic family. Device data can be shared across channels.

Instantiate one `TriodeStage<Device>` per section and channel. Call `reset`
with the intended DC load before feeding audio. It returns the resting point.
Call `process` with voltages in volts and the actual simulation rate in Hz.
The plate voltage includes DC and inversion. Use the actual downstream load
and coupling network before comparing with an amplifier output. An invalid
step reports `valid == false` and holds the last accepted voltages.

The topology is a fixed cathode with a resistive plate load, resistive grid
bias and a series input capacitor. A zero input capacitance opens the input.
An ideal source drives the capacitor. The implicit solver includes grid current
and grid-to-plate feedback. Anode load, bias and supply belong to the circuit.
For another topology, reuse the device law with the corresponding nodal equations.
A moving cathode or a screen grid needs additional circuit nodes.

## Nutube 6P1 calibration

The [6P1 data sheet](https://www.musikding.de/docs/datenblatt/nutube6P1.pdf)
provides the plate curves on page 3 and grid curves on page 5. The chart axes
and current names resolve the inconsistent symbols on page 1. The table
uses rounded samples, interpolated in plate voltage and then in grid voltage.
Inputs outside 0–30 V plate or 0–4 V grid use the nearest boundary. Strong
overdrive and operation near cutoff are provisional. The model assumes
nominal heating and omits the package shield, coupling between sections,
mechanical resonance, noise and device variation.

Run `make test-tubes` in audio with the Rack SDK configured, or run the
C++17 command from its Makefile directly. The test reproduces the page 1
Figure 2 bias trim, input capacitor, probe loading and buffered output filter.
The data sheet specifies 3.7–6.4 V/V at 1 kHz and 0.245 V RMS with 18.2 µA
resting plate current. The separate 12 V and 24 V diagnostics measure the
plate directly with ideal drive. These exclude the JFET buffers and output
network of the [application circuit](https://www.korgnutube.com/en/guide).
Their harmonic ratios cover orders two through five only. They are not a
calibration of the full pedal or an acceptance test for its distortion.

## Hot Cathode and the Korg Basic Circuit

Hot Cathode runs two independent copies of the page 6 audio path in
[basic.hpp](basic.hpp). R1 and R3 bias Q1 through the 100 nF input network.
Q1 drives the 10 µF coupling capacitor and the loaded grid. The implicit grid
solve includes R5 and the position-dependent source resistance of VR1.
Q2 drives C2 and the 100 kΩ output resistor. Both followers use 10 kΩ
source resistors. R9, the filament and C15 are at DC equilibrium on an
ideal 3.3 V rail. The drawing omits part numbers for Q1 and Q2. Both use a
square-law approximation with 4 mA IDSS and 1.5 V pinch-off magnitude.
The plate node includes an estimated 5 pF for wiring and Q2 plus the
documented shield capacitance. The sections have independent histories
and do not model mutual capacitance or mechanical vibration.

### Measurements

Run `audio/tests/basic.cpp` via `make test-tubes`. Use a 1 kHz sine, 96 kHz
simulation rate, 2.5 V unloaded bias and a 100 ms analysis window after
900 ms settling. The Korg gain notes do not specify the trimmer position.
These are circuit voltages measured before Rack gain staging.

| Supply | Plate load | Korg approximate gain | Model at 0.245 V RMS |
| --- | --- | --- | --- |
| 5 V | 330 kΩ | 9 dB | 5.99 dB |
| 12 V | 100 kΩ | 9 dB | 9.32 dB |
| 12 V | 220 kΩ | 13 dB | 12.88 dB |
| 12 V | 330 kΩ | 14 dB | 13.82 dB |
| 30 V | 330 kΩ | 17 dB | 17.62 dB |

At 12 V and 330 kΩ, the output at −10 dBu input is 3.82 dBu at 100 Hz
and 1 kHz, 3.27 dBu at 10 kHz and 2.10 dBu at 20 kHz. Page 7 shows
about 3.8 dBu at 1 kHz and less high-frequency loss. The simulated residual
is 2.15% at 1 kHz versus roughly 0.6% THD+N on the voltage plot. The
residual excludes DC and the fundamental. No noise generator is included.

[Independent measurements](https://diyaudiostore.com/products/korg-nutube)
report a lower gain. At 0.5 V RMS input and 330 kΩ, the published and
simulated results differ as follows.

| Supply | Published output and THD | Simulated output and residual |
| --- | --- | --- |
| 12 V | 1.35 V RMS, about 1% | 2.37 V RMS, 6.47% |
| 24 V | 1.8 V RMS, about 0.7% | 3.49 V RMS, 1.98% |

The published tests do not fully specify the device variation, bias probe
point or source and load conditions. These discrepancies remain unresolved.
The tests protect a reproducible baseline. They do not establish hardware
equivalence. The OD-S pedal adds other circuitry and is outside this model.

### Rack interface

At unity drive, divide Rack voltage by ten before entering the circuit.
The wet path inverts the plate signal back to positive polarity, doubles it,
filters out DC at about 5 Hz and applies LEVEL. Two-times oversampling
uses 32-tap linear phase FIRs. Delay dry audio by 15 host samples for MIX.
The ±12 V output limit is a Rack guard. The two brightness envelopes
follow simulated plate current with an approximately 18 ms time constant.
Run `make test-hot-cathode` with the Rack runtime to test the wrapper.
