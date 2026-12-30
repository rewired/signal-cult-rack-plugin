#pragma once
#include "clip_audio.hpp"
#include "media_wav.hpp"
#include <condition_variable>
#include <mutex>

namespace video {

struct TrackBank {
	static constexpr int count = 8, bins = 1024;
	using Paths = std::array<std::string, count>;
	// Zero selects the original stereo mix, 1..16 select discrete channels.
	struct Route {
		uint8_t left = 0, right = 0, dual = 0, reserved = 0;
		float voltage(const ClipAudio::Sample& s, bool r) const {
			int ch = r ? right : left;
			return ch ? s.poly[ch-1] : (r ? s.right : s.left);
		}
	};
	using Routes = std::array<Route, count>;
	struct Layout {
		Paths paths;
		Routes routes{};
		// Only the selected row and empty rows may change. Check capacity first.
		bool split(int row, int channels, bool mono) {
			if (paths[row].empty() || channels < 1 || channels > 16) return false;
			int space = 1 + std::count(paths.begin(), paths.end(), "");
			bool paired = !mono || channels > space;
			if ((channels+1)/2 > space) return false;
			for (int c = 1; c <= channels; c += paired ? 2 : 1) {
				int i = c == 1 ? row : int(std::find(paths.begin(), paths.end(), "") - paths.begin());
				paths[i] = paths[row];
				routes[i] = {uint8_t(c), uint8_t(paired && c < channels ? c+1 : c),
					uint8_t(mono && paired && c < channels)};
			}
			return true;
		}
	};
	struct Overview {
		std::vector<std::array<float, bins>> channel;
		std::array<float, bins> peaks{};
		double seconds = 0.;
		std::string error;
	};
	using Peaks = std::shared_ptr<const Overview>;
	struct Lane {
		ClipAudio audio;
		std::atomic<int> source{0};
		std::atomic<Route> route{Route{}};
		std::atomic<double> seconds{0.};
	};
	std::array<Lane, count> lanes;
	std::atomic<double> length{0.};
	std::atomic<unsigned> revision{0};
	std::atomic<bool> loading{false}, failed{false};
	std::mutex mutex;
	std::condition_variable changed;
	Paths paths;
	Routes routes{};
	std::array<Peaks, count> views;
	bool stopping = false;
	std::thread worker;

	~TrackBank() {
		{
			std::lock_guard<std::mutex> lock(mutex);
			stopping = true;
			++revision;
		}
		changed.notify_one();
		if (worker.joinable()) worker.join();
	}

	Layout layout() {
		std::lock_guard<std::mutex> lock(mutex);
		return {paths, routes};
	}
	void route(int row, Route value) {
		std::lock_guard<std::mutex> lock(mutex);
		lanes[row].route = routes[row] = value;
	}
	Paths files() {
		std::lock_guard<std::mutex> lock(mutex);
		return paths;
	}
	// Splits and copies add outputs for a running decoder. Preserve its pages,
	// transport revision and any waveform scan still in progress.
	void share(int row, const Layout& next) {
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (paths[row].empty() || paths[row] != next.paths[row]) return;
			const int source = lanes[row].source.load();
			if (!loading && !failed && lanes[source].audio.status == ClipAudio::Status::Ready) {
				for (int i = 0; i < count; ++i) {
					if (i != row && (!paths[i].empty() || next.paths[i] != paths[row])) continue;
					paths[i] = paths[row];
					views[i] = views[source];
					lanes[i].route = routes[i] = next.routes[i];
					lanes[i].source = source;
				}
				return;
			}
		}
		apply(next);
	}
	void apply(const Layout& next) { replace(next.paths, next.routes); }
	void replace(const Paths& next) { replace(next, Routes{}); }
	void replace(const Paths& next, const Routes& mapping) {
		std::lock_guard<std::mutex> lock(mutex);
		if (!worker.joinable() && next == Paths{}) return;
		if (failed.exchange(false) && worker.joinable()) worker.join();
		loading = true;
		length = 0.;
		paths = next;
		routes = mapping;
		for (int i = 0; i < count; ++i) lanes[i].route = routes[i];
		views = {};
		++revision;
		if (!worker.joinable()) {
			try {
				worker = std::thread([this] {
					try { run(); }
					catch (const std::exception&) { failed = true; loading = false; }
				});
			} catch (const std::exception&) { failed = true; loading = false; }
		}
		changed.notify_one();
	}

	// Scanning uses independent file handles, never the real-time page cache.
	bool scan(MediaWav& wav, Overview& view, unsigned job) {
		view.channel.resize(wav.channels);
		constexpr size_t block = 8192;
		const size_t frames = wav.frameCount();
		const int stride = wav.channels > 2 ? wav.channels + 2 : wav.channels;
		std::vector<float> data(block * stride);
		for (size_t base = 0; base < frames; base += block) {
			if (revision != job) return false;
			const size_t n = std::min(frames - base, block);
			if (!wav.read(base, n, data.data())) return false;
			for (size_t j = 0; j < n; ++j) {
				size_t bin = (base + j) * bins / frames;
				float& peak = view.peaks[bin];
				for (int c = 0; c < wav.channels; ++c) {
					auto& v = view.channel[c][bin];
					v = std::max(v, std::abs(data[j * stride + c]));
					peak = std::max(peak, v);
				}
			}
		}
		return true;
	}
	void run() {
		unsigned job = 0;
		for (;;) {
			Paths next;
			{
				std::unique_lock<std::mutex> lock(mutex);
				changed.wait(lock, [&]{ return stopping || revision != job; });
				if (stopping) return;
				job = revision;
				next = paths;
			}
			std::array<MediaWav, count> readers;
			double longest = 0.;
			for (int i = 0; i < count && revision == job; ++i) {
				auto& lane = lanes[i];
				lane.seconds = 0.;
				lane.audio.stop();
				lane.source = i;
				if (next[i].empty()) continue;
				int first = int(std::find(next.begin(), next.begin()+i, next[i]) - next.begin());
				lane.source = first;
				if (first != i) continue;
				auto& wav = readers[i];
				auto info = std::make_shared<Overview>();
				if (!MediaWav::matches(std::filesystem::u8path(next[i]))) info->error = "Choose a WAV file";
				else if (wav.open(std::filesystem::u8path(next[i]), info->error)) {
					lane.audio.start(next[i]);
					continue;
				}
				std::lock_guard<std::mutex> lock(mutex);
				if (revision == job)
					for (int j = 0; j < count; ++j)
						if (paths[j] == next[i]) views[j] = info;
			}
			// Start all stems together once every valid first page is available.
			for (int i = 0; i < count && revision == job; ++i) {
				auto& lane = lanes[i];
				while (lane.audio.status == ClipAudio::Status::Loading && revision == job)
					std::this_thread::sleep_for(std::chrono::milliseconds(2));
				if (lane.audio.status == ClipAudio::Status::Ready) {
					lane.seconds = readers[i].seconds();
					longest = std::max(longest, lane.seconds.load());
				}
			}
			{
				std::lock_guard<std::mutex> lock(mutex);
				if (revision != job) continue;
				length = longest;
				loading = false;
			}
			for (int i = 0; i < count && revision == job; ++i) {
				if (!lanes[i].seconds.load()) continue;
				auto info = std::make_shared<Overview>();
				info->seconds = lanes[i].seconds;
				if (!scan(readers[i], *info, job)) info->error = "Waveform unavailable";
				std::lock_guard<std::mutex> lock(mutex);
				if (revision == job)
					for (int j = 0; j < count; ++j)
						if (paths[j] == next[i]) views[j] = info;
			}
		}
	}
};

} // namespace video
