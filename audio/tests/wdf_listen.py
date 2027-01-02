"""Run in the bench output directory after running bench render. Requires NumPy."""
import wave
from pathlib import Path

import numpy as np


def rms(x):
    return np.sqrt(np.mean(x*x))


def match(name):
    x = np.fromfile(name + ".f32", dtype="<f4").astype(float)
    assert len(x) == 4*48000 and np.isfinite(x).all() and rms(x) > 0
    ramp = np.linspace(0, 1, 480)
    x[:480] *= ramp
    x[-480:] *= ramp[::-1]
    return x / rms(x)


for group, versions in (("iron", "ab"), ("tape", "ab"), ("lpdl", "abc")):
    tracks = [match(group + "-" + v) for v in versions]
    gain = min(.125, .85 / np.max(np.abs(tracks)))
    out = []
    for version, x in zip(versions, tracks):
        if out:
            out.append(np.zeros(24000))
        out.append(gain*x)
        spectrum = np.abs(np.fft.rfft(x[96000:]*np.hanning(96000)))**2
        high = 10*np.log10(spectrum[16000:].sum()/spectrum.sum())
        print(f"{group}-{version} difference RMS relative to A {rms(x-tracks[0]):.5f}, "
              f"sweep power above 8 kHz {high:.2f} dB relative to total")
    pcm = np.rint(np.concatenate(out)*32767).astype("<i2")
    path = Path(group + "-comparison.wav")
    with wave.open(str(path), "wb") as file:
        file.setparams((1, 2, 48000, 0, "NONE", ""))
        file.writeframes(pcm.tobytes())
    with wave.open(str(path), "rb") as file:
        assert file.getnframes() == pcm.size and file.readframes(pcm.size) == pcm.tobytes()
