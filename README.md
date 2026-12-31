# Signal Cult for VCV Rack

[All manuals and downloads](https://docs.signal-cult.works/) · [Audio](https://docs.signal-cult.works/audio/) · [Video](https://docs.signal-cult.works/video/) · [Link](https://docs.signal-cult.works/link/) · [Patchport](https://docs.signal-cult.works/patchport/) · [Patchport downloads](https://docs.signal-cult.works/patchport/download/)

[Download Signal Cult for Rack 2](https://github.com/rewired/signal-cult-rack/releases/latest) for Windows x64, Linux x64 or **macOS 11.0 Big Sur or later** (Intel or Apple Silicon). Install one `SignalCult` package for Audio, Video and Link. Each has its own manual and examples. [Patchport](https://docs.signal-cult.works/patchport/) is an optional Windows VST3 host with its own [GitHub release](https://github.com/rewired/signal-cult-rack/releases/tag/patchport-v2.0.42).

**Video clips and export require separate tools.** Install both `ffmpeg` and `ffprobe` for full video support. Media uses `ffprobe` to read metadata and `ffmpeg` to decode video clips, clip audio and animated GIFs. Recorder uses `ffmpeg` for video export. You can generate visuals in Rack without either tool.

Signal Cult does not bundle these programs. Choose an FFmpeg build for your platform and the codecs you need. Available codecs and license terms vary by build. Follow the [installation guide for Windows, macOS and Linux](https://docs.signal-cult.works/video/#ffmpeg), run `ffmpeg -version` and `ffprobe -version` in a new terminal, then restart Rack.


## What's new in 2.3.2

Undo and redo blend mode changes in **Blend+** using Rack's usual shortcuts. [Video fix for #3](https://github.com/rewired/signal-cult-rack/issues/3)

## What's new in 2.3.1

Revenant handles reverse playback at the buffer boundary, Tension keeps its damping time consistent across sample rates and gearbox silences its outputs on bypass. See the [Audio fixes](CHANGELOG.md) for changes to rotor and both Cathode modules.

## Source layout

Audio, Video and Link build as one plugin from this repository. The Shared Kit lives in shared/kit.
Documentation, standalone examples and Patchport have independent repositories.
For a complete local workspace, follow the [assembly guide](https://github.com/rewired/signal-cult-docs#readme).
[Examples](https://github.com/rewired/signal-cult-patches) and [Patchport](https://github.com/rewired/signal-cult-patchport) have separate checkouts.

This source line starts at [Signal Cult 2.2.3](https://github.com/rewired/signal-cult-rack/releases/tag/v2.2.3).
The [release repository](https://github.com/rewired/signal-cult-rack) retains all tags, issues, downloads and the website.
Use this small checkout for the Rack SDK build. The Link build discards the temporary OpenSSL sources after compiling libcrypto.
Use matching revisions and keep Patchport separate from Library submissions.

## Build

Use the Rack 2.6.6 SDK, a C++20 compiler, GNU Make, Python 3.9+, curl, jq, tar, unzip and zstd. Use MinGW64 on Windows. The Video and Link dependency targets prepare platform libraries. Native Linux builds need the PipeWire, EGL and GBM development headers.

```sh
git submodule update --init --recursive
export RACK_DIR=/absolute/path/to/Rack-SDK
python3 assemble.py check
make dep
make -j3 dist
python3 verify.py dist/*.vcvplugin
python3 shared/kit/check_licenses.py dist/*.vcvplugin
```

Local and CI package builds treat compiler warnings in Signal Cult sources and Shared Kit headers as errors. The [compiler rules](shared/kit/mk/compiler-warnings.mk) keep SDK headers on system include paths and track them for incremental builds. The [Video Makefile](video/Makefile) limits exceptions to third-party code. To review warnings from those translation units, run `make -j3 SC_VENDOR_WARNINGS=1 dist` in a fresh build tree. External headers still use system include paths.

The root manifest is required before Make starts. After changing a component manifest, run `python3 assemble.py manifest` and review the diff. Component manifests supply model metadata for development. Build manuals in the assembled workspace. Pass the three resulting example ZIPs to `verify.py` alongside the package to check the actual downloads.

For instrumented Windows tests, run the PowerShell scripts in `video/tests` and `video/tools` with MinGW, MSYS2 Make, cygpath and Python 3.9+ on PATH. The Take Lab, graph and performance targets link the combined plugin with a test-only Video registration unit. Use a fresh test profile for each job. Never package these DLLs.

For a Windows registration check, put the matching Rack installation on PATH and compile the test against the SDK. Run from a MinGW64 shell after building the package.

```sh
g++ -std=c++17 -I"$RACK_DIR/include" -I"$RACK_DIR/dep/include" tests/registry.cpp -L"$RACK_DIR" -lRack -o build/registry.exe
build/registry.exe "$(cygpath -aw dist/SignalCult/plugin.dll)" $(jq -r '.modules[].slug' plugin.json | tr -d '\r')
```

This checks DLL registration only. Before release, load the package in a clean Rack profile, test every example with the required third-party modules, and verify panel rendering, transport, Plate navigation, GLUE labels, GOTO shortcuts, LAN communication and save/reload on the target systems.


See [NOTICES.md](NOTICES.md) and [LICENSE](LICENSE).
