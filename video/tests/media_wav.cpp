// Run with a fresh temporary directory. No Rack process or external decoders required.
#include <cstdio>
#define NANOSVG_IMPLEMENTATION
#include <nanosvg.h>
#include "media_player.hpp"
#include "media_playhead.hpp"
#include "clip_audio.hpp"
#include "media_track_bank.hpp"
#include <iostream>
#include <stdexcept>

using namespace video;
using namespace std::chrono_literals;

static void check(bool ok, const char* message) {
	if (!ok) throw std::runtime_error(message);
}

static void fixture(const std::filesystem::path& path, int channels, int bits, bool floating, int rate) {
	std::ofstream out(path, std::ios::binary);
	auto put = [&](unsigned v, int bytes) { out.write(reinterpret_cast<char*>(&v), bytes); };
	const int stride = channels * bits / 8;
	const int size = 96008 * stride;
	out.write("RIFF", 4); put(46 + size, 4); out.write("WAVEJUNK", 8);
	put(1, 4); put(0, 2); out.write("fmt ", 4); put(16, 4);
	put(floating ? 3 : 1, 2); put(channels, 2); put(rate, 4);
	put(rate * stride, 4); put(stride, 2); put(bits, 2);
	out.write("data", 4); put(size, 4);
	for (int i = 0; i < 96008; ++i) {
		for (int c = 0; c < channels; ++c) {
			double v = (i >= 96000 ? -1 : 1) * (c + 1) / 16.;
			if (floating) {
				float f = float(v);
				out.write(bits == 32 ? reinterpret_cast<char*>(&f) : reinterpret_cast<char*>(&v), bits / 8);
			} else put(unsigned(int(v * (1u << (bits - 1))) + (bits == 8 ? 128 : 0)), bits / 8);
		}
	}
}

int main(int argc, char** argv) {
	if (argc != 2) return 2;
	auto file = std::filesystem::u8path(argv[1]) / "native.WAV";
	check(!std::filesystem::exists(file), "Use a fresh directory");
	for (int bits : {8,16,24,32,-32,-64}) {
		int channels = bits == 8 ? 1 : bits == 16 ? 2 : 8;
		int rate = bits < 0 ? 96000 : 44100;
		fixture(file, channels, std::abs(bits), bits < 0, rate);
		MediaPlayer player;
		player.restore(file.u8string(), true, false);
		for (int i = 0; i < 1000 && player.snapshot().loading; ++i) std::this_thread::sleep_for(2ms);
		auto state = player.snapshot();
		check(state.wav && !state.frame && !state.ffmpeg && state.seconds == 96008. / rate, "WAV load");
		ClipAudio audio;
		audio.start(file.u8string());
		ClipAudio::Sample sample;
		for (int i = 0; i < 1000 && !audio.read(96000. / rate, sample); ++i) std::this_thread::sleep_for(2ms);
		check(audio.count() == channels && audio.sampleRate() == rate, "Format");
		check(audio.read(0, sample), "First page");
		for (int c = 0; c < channels; ++c) check(sample.poly[c] == 5.f * (c + 1) / 16, "POLY order");
		check(sample.left == (channels == 8 ? 4 : 1) * 5.f / 16, "Left");
		check(sample.right == (channels == 8 ? 5 : channels) * 5.f / 16, "Right");
		check(audio.read(95999.5 / rate, sample) && std::abs(sample.left) < 1e-6, "Page guard");
		check(audio.read(96000. / rate, sample) && sample.poly[0] < 0, "Second page");
	}
	{
		TrackBank bank;
		TrackBank::Paths stems;
		stems.fill(file.u8string());
		stems[2] = (file.parent_path() / "missing.wav").u8string();
		bank.replace(stems);
		bank.replace({});
		bank.replace(stems);
		TrackBank::Peaks last, missing;
		for (int i = 0; i < 2000 && !last; ++i) {
			std::this_thread::sleep_for(2ms);
			std::lock_guard<std::mutex> lock(bank.mutex);
			last = bank.views.back();
			missing = bank.views[2];
		}
		check(last && last->peaks.front() == .5f && last->peaks.back() == .5f, "Waveform peaks");
		check(missing && !missing->error.empty() && bank.lanes[2].seconds == 0., "Missing track");
		check(bank.files() == stems && !bank.loading && bank.length == 96008. / 96000., "Track restore");
		check(bank.lanes[7].audio.count() == 8, "Multichannel track");
	}
	std::filesystem::resize_file(file, 54);
	std::string error;
	check(!MediaWav{}.open(file, error), "Truncated file");
	std::filesystem::remove(file);
	for (int duration : {180,240,300,360,600}) {
		const int frames = duration * 48000;
		for (int direction : {-1,1}) {
			MediaPlayhead h;
			double last = -1.;
			for (int i = 0; i < frames; ++i) {
				double target = double(direction == 1 ? i : frames - i) / frames;
				double pos = h.follow(double(float(10. * target)) * .1);
				check(std::abs(pos - target) < 2e-7, "Position error");
				// A reverse ramp can initially round to 10 V until its first discernible step.
				check(!i || (direction < 0 && last == 1. && pos == 1.) || direction * (pos - last) > 0., "Stalled or reversed ramp");
				last = pos;
			}
			check(h.follow(.375) == .375 && h.follow(.375) == .375, "Seek and hold");
			h.reset();
			check(h.follow(.625) == .625, "Reset");
		}
	}
	std::cout << "WAV and playhead checks passed\n";
}
