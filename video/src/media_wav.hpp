#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace video {

// Worker-only RIFF reader. Never allocate from an unchecked chunk length.
class MediaWav {
	std::ifstream file;
	uint64_t offset = 0, frames = 0;
	unsigned width = 0, stride = 0;
	bool floating = false;
	std::vector<unsigned char> bytes;
	static unsigned u16(const unsigned char* p) { return p[0] | (unsigned(p[1]) << 8); }
	static uint32_t u32(const unsigned char* p) { return u16(p) | (uint32_t(u16(p + 2)) << 16); }
	bool fetch(uint64_t at, unsigned char* data, size_t count) {
		file.seekg(std::streamoff(at));
		return bool(file.read(reinterpret_cast<char*>(data), std::streamsize(count)));
	}
	float decode(const unsigned char* p) const {
		if (floating) {
			double v;
			if (width == 4) {
				float f;
				std::memcpy(&f, p, 4);
				v = f;
			} else std::memcpy(&v, p, 8);
			return std::isfinite(v) ? float(std::clamp(v, -1., 1.)) : 0.f;
		}
		if (width == 1) return (int(*p) - 128) / 128.f;
		const unsigned sign = 1u << (8 * width - 1);
		unsigned raw = u16(p);
		if (width >= 3) raw |= unsigned(p[2]) << 16;
		if (width == 4) raw |= unsigned(p[3]) << 24;
		return float(int64_t(raw ^ sign) - sign) / sign;
	}

public:
	int channels = 0;
	unsigned rate = 0;
	uint64_t frameCount() const { return frames; }
	double seconds() const { return double(frames) / rate; }
	static bool matches(const std::filesystem::path& path) {
		auto ext = path.extension().u8string();
		for (char& ch : ext) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
		return ext == ".wav" || ext == ".wave";
	}
	bool open(const std::filesystem::path& path, std::string& error) {
		file.open(path, std::ios::binary | std::ios::ate);
		error = "Cannot read WAV";
		if (!file || file.tellg() < 12) return false;
		const uint64_t size = file.tellg();
		unsigned char b[40];
		error = "Invalid or incomplete WAV";
		if (!fetch(0, b, 12) || std::memcmp(b, "RIFF", 4) || std::memcmp(b + 8, "WAVE", 4)) return false;
		const uint64_t end = uint64_t(u32(b + 4)) + 8;
		if (end > size) return false;
		uint64_t dataSize = 0;
		for (uint64_t at = 12; at + 8 <= end && !(stride && dataSize); ) {
			if (!fetch(at, b, 8)) return false;
			const uint64_t n = u32(b + 4);
			at += 8;
			if (n > end - at) return false;
			if (!std::memcmp(b, "fmt ", 4)) {
				if (stride || n < 16 || !fetch(at, b, std::min<uint64_t>(40, n))) return false;
				unsigned tag = u16(b);
				channels = u16(b + 2);
				rate = u32(b + 4);
				stride = u16(b + 12);
				const unsigned bits = u16(b + 14);
				if (tag == 0xfffe) {
					const unsigned char tail[] = {0,0,0,0,16,0,128,0,0,170,0,56,155,113};
					if (n < 40 || u16(b + 16) < 22 || u16(b + 18) > bits || std::memcmp(b + 26, tail, 14)) return false;
					tag = u16(b + 24);
				}
				floating = tag == 3;
				if (channels < 1 || channels > 16) { error = "WAV needs 1–16 channels"; return false; }
				if (!(tag == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32))
					&& !(floating && (bits == 32 || bits == 64))) {
					error = "WAV needs PCM or IEEE float";
					return false;
				}
				width = bits / 8;
				if (!rate || rate > 768000 || stride != channels * width) return false;
			} else if (!std::memcmp(b, "data", 4)) {
				offset = at;
				dataSize = n;
			}
			at += n + (n & 1);
		}
		if (!stride || !dataSize || dataSize % stride) return false;
		frames = dataSize / stride;
		error.clear();
		return true;
	}

	// The caller zero-fills the page, including its interpolation guard.
	bool read(uint64_t first, size_t count, float* out) {
		if (first >= frames) return true;
		count = std::min<uint64_t>(count, frames - first);
		bytes.resize(count * stride);
		if (!fetch(offset + first * stride, bytes.data(), bytes.size())) return false;
		for (size_t i = 0; i < count; ++i) {
			float pair[2]{};
			for (int c = 0; c < channels; ++c) {
				const float v = decode(bytes.data() + i * stride + c * width);
				*out++ = v;
				pair[c % 2] += v;
			}
			if (channels > 2) {
				*out++ = pair[0] / ((channels + 1) / 2);
				*out++ = pair[1] / (channels / 2);
			}
		}
		return true;
	}
};

} // namespace video
