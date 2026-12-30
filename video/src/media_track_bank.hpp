#pragma once
#include "clip_audio.hpp"
#include "media_wav.hpp"
#include <condition_variable>
#include <mutex>

namespace video {

struct TrackBank {
	static constexpr int count = 8, bins = 1024;
	using Paths = std::array<std::string, count>;
	struct Overview {
		std::array<float, bins> peaks{};
		double seconds = 0.;
		std::string error;
	};
	using Peaks = std::shared_ptr<const Overview>;
	struct Lane {
		ClipAudio audio;
		std::atomic<double> seconds{0.};
	};
	std::array<Lane, count> lanes;
	std::atomic<double> length{0.};
	std::atomic<unsigned> revision{0};
	std::atomic<bool> loading{false}, failed{false};
	std::mutex mutex;
	std::condition_variable changed;
	Paths paths;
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

	Paths files() {
		std::lock_guard<std::mutex> lock(mutex);
		return paths;
	}
	void replace(const Paths& next) {
		std::lock_guard<std::mutex> lock(mutex);
		if (!worker.joinable() && next == Paths{}) return;
		if (failed.exchange(false) && worker.joinable()) worker.join();
		loading = true;
		length = 0.;
		paths = next;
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
		constexpr size_t block = 8192;
		const size_t frames = wav.frameCount();
		const int stride = wav.channels > 2 ? wav.channels + 2 : wav.channels;
		std::vector<float> data(block * stride);
		for (size_t base = 0; base < frames; base += block) {
			if (revision != job) return false;
			const size_t n = std::min(frames - base, block);
			if (!wav.read(base, n, data.data())) return false;
			for (size_t j = 0; j < n; ++j) {
				float& peak = view.peaks[(base + j) * bins / frames];
				for (int c = 0; c < wav.channels; ++c)
					peak = std::max(peak, std::abs(data[j * stride + c]));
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
				if (next[i].empty()) continue;
				auto& wav = readers[i];
				auto info = std::make_shared<Overview>();
				if (!MediaWav::matches(std::filesystem::u8path(next[i]))) info->error = "Choose a WAV file";
				else if (wav.open(std::filesystem::u8path(next[i]), info->error)) {
					lane.audio.start(next[i]);
					continue;
				}
				std::lock_guard<std::mutex> lock(mutex);
				if (revision == job) views[i] = info;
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
				if (revision == job) views[i] = info;
			}
		}
	}
};

} // namespace video
