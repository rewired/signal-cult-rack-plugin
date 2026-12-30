# Triode stage reference model

[Signal Cult for VCV Rack](https://docs.signal-cult.works/)

This is a numerical reference for Audio development. It does not register a Rack module.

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
