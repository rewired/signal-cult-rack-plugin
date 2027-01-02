#pragma once
// HERTZ behavioral prototype. Phase is elapsed normalized charge/discharge time.
// The split sets the two current magnitudes, keeping their total period fixed.
// Reverse traversal preserves capacitor voltage, including at the thresholds.
struct Hertz {
    double phase = 0;
    int direction = 1;
    float stage = 0;
    void advance(double cycles) {
        phase += direction * cycles;
        phase -= __builtin_floor(phase);
    }
    static float curve(float p, int wave, float width, float shape) {

        float split = .5f + .09f * shape;
        float u = p + split * .5f;
        if (u >= 1)
            u -= 1;
        bool rising = u < split;
        float ramp = rising ? u / split : (1 - u) / (1 - split);
        // First-order curvature of a leaky ramp, fixed switching thresholds.
        float cap = 2 * ramp - 1 + (rising ? 1 : -1) * .24f * shape * ramp * (1 - ramp);
        float v;
        if (wave == 0) {
            float bias = .23f * shape;
            v = tanh((1.12f + 1.6f * shape) * (cap + bias));
        } else if (wave == 1) {
            v = cap;
        } else if (wave == 2) {
            // Unfold the two triangle branches into a ramp.
            float saw = (rising ? (cap + 1) * .5f : (3 - cap) * .5f) - split;
            if (saw > 1)
                saw -= 2;
            v = saw + .19f * shape * (1 - saw * saw);
        } else {
            v = p < width ? 1 : -1;
        }
        return v;
    }
    static float transfer(float p, float wave, float width, float shape, float &stage) {
        // Interpolate neighbouring transfer curves before the common nonlinear output stage.
        int index = int(wave);
        float v = curve(p, index, width, shape);
        float t = wave - index;
        if (t > 0 && index < 3) {
            float next = curve(p, index + 1, width, shape);
            v += (next - v) * t * t * (3 - 2 * t);
        }
        // Finite output bandwidth and asymmetric headroom.
        float drive = .25f + 1.6f * shape;
        float target = tanh(drive * v + .08f * shape) / drive;
        stage += (.75f - .4f * shape) * (target - stage);
        return stage;
    }
    float value(int wave, float width, float shape) {
        return transfer(float(phase), wave, width, shape, stage);
    }
};
struct Decimator {
    float history[256] = {};
    unsigned index = 0;
    void push(float x) { history[index++ & 255] = x; }
    float read(const float *fir) const {
        float sum = 0;
        for (unsigned j = 0; j < 96; ++j)
            sum += fir[j] * (history[(index - 1 - j) & 255] + history[(index - 193 + j) & 255]);
        return sum + fir[96] * history[(index - 97) & 255];
    }
};
