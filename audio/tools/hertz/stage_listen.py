"""Build the portable listening page with the actual Rack voice DSP."""
from base64 import b64encode
from pathlib import Path
import subprocess
import tempfile

import numpy as np

here = Path(__file__).resolve().parent
target = here.parents[2] / "build" / "Hertz-Output-Stages.html"
target.parent.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "render.exe"
    raw = Path(temp) / "samples.bin"
    subprocess.run(["g++", "-std=c++17", "-O3", str(here / "stages.cpp"), "-o", str(exe)], check=True)
    subprocess.run([exe, raw], check=True)
    samples = np.fromfile(raw, "<f4").reshape(8, 4, 96000).astype(float)


def rms(x):
    return np.sqrt(np.mean(x ** 2, axis=-1, keepdims=True))


assert np.isfinite(samples).all() and rms(samples).min() > .01
assert np.array_equal(samples[::2, 0], samples[1::2, 0])
print("Rack RMS volts", rms(samples).squeeze().round(3))
pcm = np.rint(samples / rms(samples) * 4096)
assert abs(pcm).max() < 32767
error = abs(20 * np.log10(rms(pcm) / 4096)).max()
print("Maximum RMS error (dB)", error)
assert error < .001
html = (here / "stages.html").read_text(encoding="utf-8")
target.write_text(html.replace("@PCM@", b64encode(pcm.astype("<i2")).decode()), encoding="utf-8")
print(target)
