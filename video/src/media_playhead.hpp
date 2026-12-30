#pragma once
#include <algorithm>
#include <cmath>

namespace video {

// Follow the absolute float CV with a double-precision position and velocity.
// A long ramp can spend several engine samples in the same float bin. Only
// coast inside that bin, and snap to the input on a seek or a sustained hold.
struct MediaPlayhead {
	double raw = -1., position = 0., velocity = 0.;
	unsigned repeats = 0;
	bool tracking = false;

	void reset() { *this = {}; }

	double follow(double value) {
		if (raw < 0.) return position = raw = value;
		const double delta = value - raw;
		raw = value;
		constexpr double bin = 0x1p-20 / 10.; // Largest float step in 0–10 V.
		const double predicted = position + velocity;
		const double error = value - predicted;
		const auto elapsed = repeats + 1;
		repeats = delta == 0. ? std::min(repeats + 1, 16u) : 0;
		if (std::abs(error) > 4 * bin || repeats >= 16 ||
			(repeats && std::abs(error) > 2 * bin)) {
			tracking = false;
			velocity = 0.;
			position = value;
		} else if (!tracking) {
			tracking = delta != 0.;
			velocity = delta / elapsed;
			position = value;
		} else {
			velocity += error * .015625;
			position = std::clamp(predicted + error * .25, 0., 1.);
		}
		return position;
	}
};

} // namespace video
