#pragma once
#include "sdf_contours.hpp"

namespace video {

struct SdfToVec : VectorControls<5> {
	enum { LEVEL, MINIMUM, PICK_A, PICK_B, MIX, MODE = 10 };
	inline static const std::vector<std::string> modes{"All", "Pick A", "Morph A/B"};
	SdfToVec() : VectorControls({{
		{"Level", -5.f, 5.f, 0.f},
		{"Minimum length", 0.f, 2.f, .015f},
		{"ID A", 0.f, 1.f, 0.f},
		{"ID B", 0.f, 1.f, 1.f},
		{"Mix", 0.f, 1.f, .5f}
	}}, false, false, false, {}, 1, 1) {
		configInput(vecIn, "Signed distance field");
		configSwitch(MODE, 0, 2, 0, "Contours", modes);
		paramQuantities[LEVEL]->unit = " V";
	}
	int mode() { return clamp(int(std::round(params[MODE].getValue())),0,2); }
	size_t pick(int row, size_t count) {
		return count ? size_t(std::round(value(row)*(count-1))) : 0;
	}
};

struct SdfToVecState : VectorState {
	static constexpr int outputCount = 1;
	bool accepts(int port) const { return port == SdfToVec::vecIn; }
	std::vector<float> pixels;
	std::vector<contours::Curve> curves;
	uint64_t sampled = 0, revision = 0;
	float level = 0, minimum = 0;

	void releaseState() override {
		VectorState::releaseState();
		curves.clear();
		pixels.clear();
		sampled = revision = 0;
	}
	Frame evaluateVector(const RenderContext& context, int, const scv::Scene*) override {
		auto& m = *static_cast<SdfToVec*>(module);
		auto source = readGraphInput(getInput(SdfToVec::vecIn), context, nullptr);
		if (source.error || !source.texture.id) {
			releaseState();
			return source.error ? source : Frame{{}, "Connect a DIST output"};
		}
		const auto size = source.texture.size;
		const double aspect = double(size.width)/std::max(1,size.height);
		const int w = clamp(int(std::round(320.*std::min(1.,aspect))), 2, 320);
		const int h = clamp(int(std::round(320./std::max(1.,aspect))), 2, 320);
		const float nextLevel = m.value(SdfToVec::LEVEL)*.1f+.5f;
		const float nextMinimum = m.value(SdfToVec::MINIMUM);
		// Read native graph data on the render thread. ID automation can
		// reuse the same contours without another framebuffer read.
		if (!source.version || source.version != sampled) {
			ScopedGlState guard;
			auto& target = targets[0];
			if (!target.resize({w,h}, GL_RGBA16))
				return {{}, "Contour sampling buffer unavailable"};
			glBindFramebuffer(GL_FRAMEBUFFER,target.fbo);
			glViewport(0,0,w,h);
			context.program.draw(Pass::ReadRaster, {w,h}, source.texture);
			pixels.resize(w*h);
			TightPack pack;
			glReadPixels(0,0,w,h,GL_RED,GL_FLOAT,pixels.data());
			sampled = source.version;
			revision = 0;
		}
		if (!revision || level != nextLevel || minimum != nextMinimum) {
			curves = contours::trace(pixels,w,h,aspect,nextLevel,nextMinimum);
			level = nextLevel;
			minimum = nextMinimum;
			revision = contentVersion();
		}
		int mode = m.mode();
		size_t a = mode ? m.pick(SdfToVec::PICK_A,curves.size()) : 0;
		size_t b = mode == 2 ? m.pick(SdfToVec::PICK_B,curves.size()) : 0;
		float mix = mode == 2 ? m.value(SdfToVec::MIX) : 0;
		keyScratch.assign({double(mode),double(a),double(b),mix});
		if (cache[0].matches(revision,keyScratch)) return cache[0].frame;
		return cache[0].store(revision,keyScratch,result(contours::scene(curves,mode,a,b,mix)));
	}
};

struct SdfToVecPanel : EvaluationPanel<VectorPanel, SdfToVecState> {
	using Adapter = EvaluationPanel<VectorPanel,SdfToVecState>;
	explicit SdfToVecPanel(SdfToVec* m) : Adapter(m,"SDF to VEC") {
		rows<5>(m, {"LEVEL","MIN LENGTH","ID A","ID B","MIX"});
		auto* status = new sc::ui::Caption({inset,44},{156,18},"");
		addChild(status);
		readouts.push_back([this,m,status] {
			if (!m || m->isBypassed() || !m->inputs[SdfToVec::vecIn].isConnected()) {
				status->text = "DIST";
				return;
			}
			int n = int(renderer.curves.size());
			status->text = n ? string::f("%d %s    A %d    B %d",n,n == 1 ? "ID" : "IDs",
				int(m->pick(SdfToVec::PICK_A,n))+1,int(m->pick(SdfToVec::PICK_B,n))+1) : "No contours";
		});
		selectionButton(*this,{inset,246},{156,choiceHeight},[m] {
			return SdfToVec::modes[m ? m->mode() : 0];
		}, [m] { if (m) parameterMenu(m,SdfToVec::MODE,SdfToVec::modes); });
		inputSection(1);
		videoIn(SdfToVec::vecIn,0,"DIST")->kind = VideoKind::Distance;
		ports(-1);
	}
};

} // namespace video
