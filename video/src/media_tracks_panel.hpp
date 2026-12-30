#pragma once

namespace video {

#ifdef _WIN32
std::vector<std::string> selectTrackFiles();
#endif

struct MediaTracksPanel : Panel {
	static constexpr int rows = TrackBank::count;
	static constexpr float top = 80.f, pitch = 32.f, left = 173.f, width = 273.f;
	TrackBank::Paths paths;
	std::array<TrackBank::Peaks, rows> views;
	std::string notice;
	MediaTracks* tracks;

	explicit MediaTracksPanel(MediaTracks* m) : Panel(m, 36, "Media Tracks"), tracks(m) {
		auto* add = new Choice;
		add->box = {{inset, 48.f}, {152.f, choiceHeight}};
		add->symbol("folder_open");
		add->menuIndicator = false;
		add->label = [] { return "Add WAV files…"; };
		add->open = [this] {
			if (!tracks) return;
#ifdef _WIN32
			insert(selectTrackFiles());
#else
			choose(-1);
#endif
		};
		addChild(add);
		addChild(new Section({{left, 48.f}, {width, choiceHeight}}, Section::Glass));
		addChild(new Section({{left, top}, {width, rows*pitch}}, Section::Glass, rows));
		addChild(new Section({{454.f, top}, {74.f, rows*pitch}}, Section::OutputArea, rows));
		for (int c = 0; c < 2; ++c)
			addChild(new Caption({475.f+32*c,60.f}, c ? "RIGHT" : "LEFT"));
		for (int i = 0; i < rows; ++i) {
			const float y = top + pitch*(i+.5f);
			addChild(new Caption({22.f,y}, string::f("%02d", i+1)));
			auto* file = new Choice;
			file->box = {{34.f,y-12.f}, {130.f,choiceHeight}};
			file->label = [this,i] {
				return paths[i].empty() ? std::string("Load WAV…") : system::getFilename(paths[i]);
			};
			file->hint = [this,i] { return paths[i].empty() ? std::string("Load WAV") : paths[i]; };
			file->showMenu = [this,i] { return !paths[i].empty(); };
			file->open = [this,i] {
				if (!tracks) return;
				if (paths[i].empty()) { choose(i); return; }
				auto* menu = createMenu();
				menu->addChild(createMenuLabel(system::getFilename(paths[i])));
				menu->addChild(createMenuItem("Replace WAV…", "", [this,i]{ choose(i); }));
				menu->addChild(createMenuItem("Reload files", "", [this]{ tracks->bank.replace(tracks->bank.files()); }));
				menu->addChild(createMenuItem("Clear track", "", [this,i] {
					auto next = tracks->bank.files();
					next[i].clear();
					tracks->bank.replace(next);
					notice.clear();
				}));
			};
			addChild(file);
			for (int c = 0; c < 2; ++c)
				addOutput(createOutputCentered<sc::ui::OutputPort>({475.f+32*c,y}, m, 2*i+c));
		}
	}

	void insert(const std::vector<std::string>& files) {
		if (!tracks || files.empty()) return;
		auto next = tracks->bank.files();
		if (size_t(std::count(next.begin(), next.end(), "")) < files.size()) {
			notice = "Not enough empty tracks";
			return;
		}
		for (const auto& file : files) {
			if (!MediaWav::matches(std::filesystem::u8path(file))) {
				notice = "Select only WAV files";
				return;
			}
			*std::find(next.begin(), next.end(), "") = file;
		}
		notice.clear();
		tracks->bank.replace(next);
	}
	void choose(int row) {
		char* selected = osdialog_file(OSDIALOG_OPEN, nullptr, nullptr, nullptr);
		if (!selected) return;
		std::string path(selected);
		std::free(selected);
		if (row < 0) { insert({path}); return; }
		if (!MediaWav::matches(std::filesystem::u8path(path))) { notice = "Select a WAV file"; return; }
		auto next = tracks->bank.files();
		next[row] = path;
		notice.clear();
		tracks->bank.replace(next);
	}
	void onPathDrop(const PathDropEvent& e) override {
		if (tracks && !e.paths.empty() && MediaWav::matches(std::filesystem::u8path(e.paths.front()))) {
			insert(e.paths);
			e.consume(this);
		} else Panel::onPathDrop(e);
	}
	void step() override {
		if (tracks) {
			std::lock_guard<std::mutex> lock(tracks->bank.mutex);
			paths = tracks->bank.paths;
			views = tracks->bank.views;
		}
		Panel::step();
	}
	void draw(const DrawArgs& args) override {
		Panel::draw(args);
		auto* vg = args.vg;
		const double now = tracks ? tracks->cursor.load() : 0.;
		double duration = tracks ? tracks->timeline.load() : 0.;
		if (tracks && duration <= 0.) duration = tracks->bank.length.load();
		const auto ink = rgb(0xeeeeee);
		const auto accent = brandRed(true);
		const std::string status = !notice.empty() ? notice :
			!tracks || !tracks->linked ? "Dock to the right of Media" :
			tracks->bank.failed ? "Read failed · reload files" :
			tracks->bank.loading ? "Loading WAV files…" :
			duration > 0. ? string::f("MEDIA    %02d:%06.3f  /  %02d:%06.3f",
				int(now/60), std::fmod(now,60.), int(duration/60), std::fmod(duration,60.)) :
			"Drop WAV files here";
		drawText(vg, {left+9,60.f}, status, 11, NVG_ALIGN_LEFT, ink, "ShareTechMono-Regular.ttf");
		for (int i = 0; i < rows; ++i) {
			const float y = top + pitch*(i+.5f);
			const auto& view = views[i];
			if (!view || !view->error.empty() || duration <= 0.) {
				const bool failed = tracks && tracks->bank.lanes[i].audio.status == ClipAudio::Status::Failed;
				std::string label = paths[i].empty() ? "Empty" : failed ? "Cannot read WAV" :
					view && !view->error.empty() ? view->error : "Reading waveform…";
				drawText(vg, {left+9,y}, label, 10, NVG_ALIGN_LEFT, paths[i].empty() ? rgb(0xa0a0a0) : accent);
				continue;
			}
			const double scale = TrackBank::bins * duration / view->seconds / (width-8);
			nvgBeginPath(vg);
			for (int x = 0; x < int(width)-8; ++x) {
				if (x*scale >= TrackBank::bins) break;
				const int first = int(x*scale);
				const int end = int(std::min(double(TrackBank::bins), std::ceil((x+1)*scale)));
				float peak = *std::max_element(view->peaks.begin()+first, view->peaks.begin()+end);
				const float h = std::max(.55f, peak*13.f);
				nvgMoveTo(vg,left+4.5f+x,y-h);
				nvgLineTo(vg,left+4.5f+x,y+h);
			}
			nvgStrokeColor(vg, ink);
			nvgStrokeWidth(vg, 1.f);
			nvgStroke(vg);
		}
		if (tracks && tracks->linked && duration > 0.) {
			const float x = left+4.f + float(std::clamp(now/duration,0.,1.))*(width-8);
			nvgBeginPath(vg);
			nvgRect(vg,x-1,top,2,rows*pitch);
			nvgFillColor(vg,accent);
			nvgFill(vg);
		}
	}
};

} // namespace video
