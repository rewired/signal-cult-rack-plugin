#pragma once
#include "media_track_bank.hpp"

namespace video {

// The two modules publish their own buffers. Rack flips both after the sample.
struct TrackTime {
	int64_t source = -1, frame = -2;
	double position = 0., duration = 0., loop = -1.;
	unsigned revision = 0;
	bool reverse = false, audible = false;
};
struct TrackLength {
	int64_t source = -1, frame = -2;
	double seconds = 0.;
	unsigned revision = 0;
};

struct MediaTracks : StyledModule {
	TrackBank bank;
	TrackLength lengths[2];
	std::atomic<double> cursor{0.}, timeline{0.};
	std::atomic<bool> linked{false};
	MediaTracks() {
		config(0, 0, 2 * TrackBank::count, 0);
		for (int i = 0; i < TrackBank::count; ++i) {
			configOutput(2*i, string::f("Track %d left / mono", i+1));
			configOutput(2*i+1, string::f("Track %d right", i+1));
		}
		leftExpander.producerMessage = &lengths[0];
		leftExpander.consumerMessage = &lengths[1];
	}
	void process(const ProcessArgs& args) override {
		auto* host = leftExpander.module;
		TrackTime t;
		if (host && host->model && host->model->plugin == pluginInstance && host->model->slug == "Media"
			&& !host->isBypassed() && host->rightExpander.consumerMessage) {
			auto& report = *static_cast<TrackLength*>(leftExpander.producerMessage);
			report = {id, args.frame, bank.length.load(), bank.revision.load()};
			leftExpander.messageFlipRequested = true;
			const auto& msg = *static_cast<const TrackTime*>(host->rightExpander.consumerMessage);
			if (msg.source == host->id && msg.frame == args.frame - 1) t = msg;
		}
		linked.store(t.source >= 0, std::memory_order_relaxed);
		cursor.store(t.position, std::memory_order_relaxed);
		timeline.store(t.duration, std::memory_order_relaxed);
		std::array<ClipAudio::Sample, TrackBank::count> samples{};
		const bool active = t.duration > 0. && !bank.loading && t.revision == bank.revision;
		for (int i = 0; i < TrackBank::count; ++i) {
			auto& lane = bank.lanes[i];
			const double at = std::max(0., t.position - (t.reverse ? 1. / lane.audio.sampleRate() : 0.));
			if (active && at < lane.seconds.load(std::memory_order_relaxed)) {
				lane.audio.prefetchLoop(t.loop < 0. ? -1. : std::max(0., t.loop - (t.reverse ? 1. / lane.audio.sampleRate() : 0.)));
				lane.audio.read(at, samples[i]);
			}
		}
		// A later row can feed an earlier jack immediately after a split.
		for (int i = 0; i < TrackBank::count; ++i) {
			auto& lane = bank.lanes[i];
			const auto& sample = samples[lane.source.load()];
			const auto route = lane.route.load();
			outputs[2*i].setVoltage(t.audible ? route.voltage(sample, false) : 0.f);
			outputs[2*i+1].setVoltage(t.audible ? route.voltage(sample, true) : 0.f);
		}
	}
	json_t* dataToJson() override {
		auto* root = StyledModule::dataToJson();
		auto* files = json_array();
		auto state = bank.layout();
		auto* routing = json_array();
		for (const auto& path : state.paths) json_array_append_new(files, json_string(path.c_str()));
		for (auto r : state.routes) json_array_append_new(routing, json_pack("[iib]", int(r.left), int(r.right), int(r.dual)));
		json_object_set_new(root, "routing", routing);
		json_object_set_new(root, "tracks", files);
		return root;
	}
	void dataFromJson(json_t* root) override {
		StyledModule::dataFromJson(root);
		TrackBank::Paths files;
		auto* saved = json_object_get(root, "tracks");
		for (int i = 0; i < TrackBank::count; ++i)
			if (auto* path = json_string_value(json_array_get(saved, i))) files[i] = path;
		TrackBank::Routes routes{};
		auto* routing = json_object_get(root, "routing");
		for (int i = 0; i < TrackBank::count; ++i) {
			auto* row = json_array_get(routing, i);
			auto channel = [&](int side) {
				auto n = json_integer_value(json_array_get(row, side));
				return uint8_t(n >= 1 && n <= 16 ? n : 0);
			};
			routes[i] = {channel(0), channel(1), uint8_t(json_is_true(json_array_get(row, 2)))};
		}
		bank.replace(files, routes);
	}
	void onReset(const ResetEvent& e) override {
		StyledModule::onReset(e);
		bank.replace({});
	}
};

} // namespace video
