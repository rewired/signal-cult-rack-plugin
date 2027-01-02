# Laboratory Series II

[Signal Cult for VCV Rack](https://docs.signal-cult.works/) · Development notes and bench exercises

Use channel one for each input. For stereo recording use both jacks. With CV patched, drag the knob centre for the base and the outer ring for signed influence. Dedicated audio outputs use the HERTZ 10 Hz high-pass. Keep pulse, measurement and pen voltages in the control path. These musical models simplify the circuits described below. No third-party implementation was copied.

## FOURIER — selective wave analyzer

Feed two sine waves at 220 and 230 Hz to IN via a mixer. Set TUNE to 220 Hz, BAND to 1 Hz, MIX to wet and both feedback controls to zero. Allow the filter to settle. Listen to OUT and compare ENV as you retune. QUAD carries the quadrature component. PITCH follows tuning at 1 V/oct. SWEEP drives a triangle across ±SPAN octaves, SCAN reports its phase as a triangle and RST centres it. BAND is the nominal full −3 dB width (0.1–1000 Hz, capped at half the centre frequency). Centre tuning is bounded by 20 Hz and the lower of 20 kHz and 45% of sample rate.

GAIN scales IN. REGEN above unity can sustain oscillation. The separate signed FEED loop uses diode-shaped SEND unless RET is patched. The [HP 3581A/C service manual](https://docs.ampnuts.ru/eevblog.docs/HP_Agilent_Keysight/HP%203581A%2CC%20Operating%20%26%20Service.pdf#page=27) informed the tuning and selectivity controls. The DSP uses [dual-phase lock-in detection](https://www.thinksrs.com/downloads/pdfs/applicationnotes/Lock-In%20Basics.pdf) with two low-pass stages and remodulation.

## MADSEN — digital event recorder

Choose TIME (10 ms–2 s), PRE (up to 95% of the event), RATE (1–48 kHz, limited by Rack) and BITS (3–16). Choose External, arm, allow the history to fill and send TRIG. The recorder retains available prehistory and plays the completed stereo event. Unpatched R follows L. Level detects an absolute threshold on L in volts. Frequency uses rising zero crossings on L and interprets LEVEL in kHz. TRIG also works in either mode.

Set SPEED from −4 to +4, select one shot or loop and use PLAY or STOP. ARM replaces the old event. The context menu can arm, trigger/replay and stop. POS, ARM, RUN and EOC report transport state. A completed event travels in Rack patch storage and reloads stopped. Rate reduction samples directly and can alias. See [Brüel & Kjær 7502](https://tile.loc.gov/storage-services/master/mbrs/recording_preservation/manuals/B%26K%20Short%20Form%20Catalog%20%281973%29.pdf#page=29) and [NI reference triggering](https://knowledge.ni.com/KnowledgeArticleDetails?id=kA00Z000000g0BXSAY).

## SCHMITT — precision pulse generator

Patch TRIG for triggered bursts or leave it free for repetition. Set BURST to 3, WIDTH to 10 ms and PAIR to 25 ms. Compare the separate A and B gates with the shaped positive and inverted pulse outputs. PAIR at zero disables B. DELAY offsets burst start. RATE sets nominal spacing, extended to fit both pulses. RISE, FALL and RING control the slew and damped response. BUSY and EOC report the burst and RST clears it. Timing is sample-quantized with a one-sample minimum width. See the [HP 8013B operating and service manual](https://www.keysight.com/us/en/assets/9018-05977/user-manuals/9018-05977.pdf) on double-pulse timing.

## FARADAY — inductive coupling

Feed a sine into A and set LINK fully clockwise. Set B and C to opposite equal turns. Their outputs cancel when summed. Increase DRIVE and SAT and inspect FLUX and LOSS. EMF is the common induced signal. LOAD controls flux decay and MEMORY weights hysteresis. ZERO clears the core instantly. This is a shared flux integral with signed windings and a bounded magnetic response. Background reading includes [transformer hysteresis modelling](https://www.dafx.de/paper-archive/details/S76rs5EkqeCL6m2FH0TDaQ) and [wave digital transformer models](https://dafx.de/paper-archive/2009/papers/paper_16.pdf).

[Commit 81dd397](https://github.com/rewired/signal-cult-rack-plugin/commit/81dd3975fb3f232d54c2a0865a0c6e750b581a8b) provides the existing magnetic core for FARADAY and WDF diode drive with ADAA for FOURIER. [chowdsp_wdf](https://github.com/Chowdhury-DSP/chowdsp_wdf) was evaluated as a reference. No new library dependency is required.

## KELVIN — servo balance bridge

Feed a sine into A and half its amplitude into B. Set equal RC times, RATIO to unity and FRICTION to zero. POS should approach +1 V and NULL should rise. ARM A and ARM B expose both filtered arms. GAIN scales DIFF. The servo estimates direction from the correlation of error with the reference. MOTOR, MASS, FRICTION and DAMP control motion. VEL reports speed. HOLD freezes motion and RST recentres it. See [Keysight impedance measurement handbook, figure 2-4](https://www.cmc.ca/wp-content/uploads/2019/07/Keysight-Technologies-impedance-measurement-handbook.pdf#page=28).

## MAREY — graphic register

Write four slow CVs to the 2048-point strip. MASS and DAMP model the pens. SPEED spans 1/32 to 2 revolutions per second. Select Hold and move SCAN to read the four channels at POLY and their average at SUM. Play and Reverse move without writing. RST rewinds and TURN pulses at wrap. The strip is volatile. IMAGE input reads the luminance of four sections of ROW at video refresh speed. LIGHT controls their contribution before GAIN. VEC, IMAGE and MASK expose the drawing. See [Electronic Measurements and Instrumentation, pen recorders](https://iuc.edu.iq/wp-content/uploads/2024/06/14-K-Lal-Kishore-Electronic-Measurements-Instrumentation-Pearson-Education-2012-pdf#page=281).

## Verification

Compile audio/tests/series2.cpp as C++17 with assertions enabled. It covers selectivity and regeneration, burst timing, servo balance, core reset and polarity, pen movement, pre-trigger alignment and reverse playback. For the release documentation pass, add numbered Light and Dark Rack captures and manual exercises to both manuals and verify the offline builds.
