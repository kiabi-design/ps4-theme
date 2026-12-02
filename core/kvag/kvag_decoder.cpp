#include "kvag_decoder.h"
#include <algorithm>
#include <cstring>
#include <limits>

namespace themeaudio {
namespace {
constexpr int kStepTable[89] = {
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,
    50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,
    230,253,279,307,337,371,408,449,494,544,598,658,724,796,
    876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,
    2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,
    8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,
    22385,24623,27086,29794,32767
};
constexpr int kIndexTable[16] = {
    -1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8
};

uint16_t read_le16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}
uint32_t read_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

struct ImaState { int predictor = 0; int step_index = 0; };

int16_t decode_nibble(ImaState& state, uint8_t nibble) {
    const int step = kStepTable[state.step_index];
    int diff = step >> 3;
    if (nibble & 4) diff += step;
    if (nibble & 2) diff += step >> 1;
    if (nibble & 1) diff += step >> 2;

    const int next = state.predictor + ((nibble & 8) ? -diff : diff);
    state.predictor = std::max(-32768, std::min(32767, next));
    state.step_index = std::max(0, std::min(88, state.step_index + kIndexTable[nibble & 0x0F]));
    return static_cast<int16_t>(state.predictor);
}
} // namespace

bool decode_kvag(const std::vector<uint8_t>& bytes, at9::Audio& out, std::string& error) {
    out = at9::Audio{};
    error.clear();
    if (bytes.size() < 14) {
        error = "KVAG file is shorter than its 14-byte header";
        return false;
    }
    if (std::memcmp(bytes.data(), "KVAG", 4) != 0) {
        error = "invalid KVAG signature (expected KVAG)";
        return false;
    }

    const uint32_t payload_size = read_le32(bytes.data() + 4);
    const uint32_t sample_rate = read_le32(bytes.data() + 8);
    const uint32_t channels = static_cast<uint32_t>(read_le16(bytes.data() + 12)) + 1u;
    if (channels != 1 && channels != 2) {
        error = "unsupported KVAG channel count (only mono/stereo are supported)";
        return false;
    }
    if (sample_rate < 8000 || sample_rate > 192000) {
        error = "KVAG sample rate is outside the supported range (8000-192000 Hz)";
        return false;
    }
    if (payload_size == 0 || payload_size > bytes.size() - 14) {
        error = "KVAG payload size is invalid or truncated";
        return false;
    }

    const uint64_t frames64 = (static_cast<uint64_t>(payload_size) * 2u) / channels;
    if (frames64 == 0 || frames64 > (std::numeric_limits<size_t>::max() / channels)) {
        error = "KVAG decoded sample count is too large";
        return false;
    }
    const size_t frames = static_cast<size_t>(frames64);
    out.rate = static_cast<int>(sample_rate);
    out.channels = static_cast<int>(channels);
    out.pcm.resize(frames * channels);

    ImaState state[2]{}; // SSI predictor and step index start at zero.
    const uint8_t* src = bytes.data() + 14;
    if (channels == 2) {
        // SSI stereo stores one left sample in the high nibble and one right
        // sample in the low nibble of each payload byte.
        for (size_t i = 0; i < payload_size; ++i) {
            const uint8_t v = src[i];
            const int16_t left = decode_nibble(state[0], static_cast<uint8_t>(v >> 4));
            const int16_t right = decode_nibble(state[1], static_cast<uint8_t>(v & 0x0F));
            out.pcm[2 * i] = static_cast<float>(left / 32768.0);
            out.pcm[2 * i + 1] = static_cast<float>(right / 32768.0);
        }
    } else {
        // Mono SSI uses both nibbles consecutively for the same predictor.
        size_t frame = 0;
        for (size_t i = 0; i < payload_size; ++i) {
            const uint8_t v = src[i];
            const int16_t first = decode_nibble(state[0], static_cast<uint8_t>(v >> 4));
            const int16_t second = decode_nibble(state[0], static_cast<uint8_t>(v & 0x0F));
            out.pcm[frame++] = static_cast<float>(first / 32768.0);
            out.pcm[frame++] = static_cast<float>(second / 32768.0);
        }
    }
    return true;
}
} // namespace themeaudio
