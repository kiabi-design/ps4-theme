#include "kvag_encoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace themevag {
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

// Bound intermediate allocations on mobile. At the selected stereo profile,
// this permits up to roughly six minutes at 44.1 kHz.
constexpr size_t kMaxIntermediateSamples = 32u * 1024u * 1024u;
constexpr size_t kMaxOutputFrames = 16u * 1024u * 1024u;

inline void put_le16(std::vector<uint8_t>& b, size_t p, uint16_t v) {
    b[p] = static_cast<uint8_t>(v & 0xff);
    b[p + 1] = static_cast<uint8_t>(v >> 8);
}

inline void put_le32(std::vector<uint8_t>& b, size_t p, uint32_t v) {
    b[p] = static_cast<uint8_t>(v & 0xff);
    b[p + 1] = static_cast<uint8_t>((v >> 8) & 0xff);
    b[p + 2] = static_cast<uint8_t>((v >> 16) & 0xff);
    b[p + 3] = static_cast<uint8_t>((v >> 24) & 0xff);
}

struct ImaState {
    int predictor = 0;
    int index = 0;
};

uint8_t encode_nibble(ImaState& state, int sample) {
    const int step = kStepTable[state.index];
    int diff = sample - state.predictor;
    uint8_t code = 0;
    if (diff < 0) {
        code = 8;
        diff = -diff;
    }

    int delta = step >> 3;
    if (diff >= step) {
        code |= 4;
        diff -= step;
        delta += step;
    }
    if (diff >= (step >> 1)) {
        code |= 2;
        diff -= (step >> 1);
        delta += (step >> 1);
    }
    if (diff >= (step >> 2)) {
        code |= 1;
        delta += (step >> 2);
    }

    state.predictor += (code & 8) ? -delta : delta;
    state.predictor = std::max(-32768, std::min(32767, state.predictor));
    state.index = std::max(0, std::min(88, state.index + kIndexTable[code & 0x0f]));
    return code;
}

std::vector<int16_t> convert_channels(const Pcm16& in, int out_channels) {
    const size_t frames = in.samples.size() / static_cast<size_t>(in.channels);
    const size_t out_samples = frames * static_cast<size_t>(out_channels);
    std::vector<int16_t> out(out_samples);

    for (size_t i = 0; i < frames; ++i) {
        if (in.channels == out_channels) {
            for (int c = 0; c < out_channels; ++c) {
                out[i * static_cast<size_t>(out_channels) + static_cast<size_t>(c)] =
                        in.samples[i * static_cast<size_t>(in.channels) + static_cast<size_t>(c)];
            }
        } else if (in.channels == 1 && out_channels == 2) {
            out[i * 2] = in.samples[i];
            out[i * 2 + 1] = in.samples[i];
        } else if (in.channels == 2 && out_channels == 1) {
            const int sum = static_cast<int>(in.samples[i * 2])
                    + static_cast<int>(in.samples[i * 2 + 1]);
            out[i] = static_cast<int16_t>(sum / 2);
        }
    }
    return out;
}

bool calculate_output_frames(size_t input_frames, int in_rate, int out_rate,
                             size_t& output_frames) {
    if (input_frames == 0 || in_rate <= 0 || out_rate <= 0) {
        return false;
    }
    const long double exact = static_cast<long double>(input_frames)
            * static_cast<long double>(out_rate) / static_cast<long double>(in_rate);
    if (!std::isfinite(exact) || exact < 0.5L
            || exact > static_cast<long double>(kMaxOutputFrames) + 0.5L) {
        return false;
    }
    const long long rounded = std::llround(exact);
    if (rounded <= 0
            || static_cast<unsigned long long>(rounded) > kMaxOutputFrames) {
        return false;
    }
    output_frames = static_cast<size_t>(rounded);
    return true;
}

std::vector<int16_t> resample_linear(const std::vector<int16_t>& src,
                                     size_t input_frames, size_t output_frames,
                                     int channels, int in_rate, int out_rate) {
    if (in_rate == out_rate) {
        return src;
    }

    std::vector<int16_t> out(output_frames * static_cast<size_t>(channels));
    for (size_t i = 0; i < output_frames; ++i) {
        const long double pos = static_cast<long double>(i)
                * static_cast<long double>(in_rate) / static_cast<long double>(out_rate);
        const size_t left = std::min(static_cast<size_t>(pos), input_frames - 1);
        const size_t right = std::min(left + 1, input_frames - 1);
        const long double frac = pos - static_cast<long double>(left);

        for (int c = 0; c < channels; ++c) {
            const size_t baseLeft = left * static_cast<size_t>(channels)
                    + static_cast<size_t>(c);
            const size_t baseRight = right * static_cast<size_t>(channels)
                    + static_cast<size_t>(c);
            const long double a = src[baseLeft];
            const long double b = src[baseRight];
            const long value = std::lround(a + (b - a) * frac);
            out[i * static_cast<size_t>(channels) + static_cast<size_t>(c)] =
                    static_cast<int16_t>(std::max<long>(-32768,
                    std::min<long>(32767, value)));
        }
    }
    return out;
}

} // namespace

bool encode_kvag_ima_ssi(const Pcm16& input, int output_rate, int output_channels,
                         std::vector<uint8_t>& output, std::string& error) {
    output.clear();
    error.clear();

    if (input.sample_rate < 8000 || input.sample_rate > 192000
            || (input.channels != 1 && input.channels != 2)
            || input.samples.empty()
            || input.samples.size() % static_cast<size_t>(input.channels) != 0) {
        error = "PCM de entrada no válido (se requiere PCM16 mono/estéreo).";
        return false;
    }
    if (output_rate < 8000 || output_rate > 192000
            || (output_channels != 1 && output_channels != 2)) {
        error = "Perfil KVAG no válido.";
        return false;
    }

    const size_t input_frames = input.samples.size()
            / static_cast<size_t>(input.channels);
    if (input_frames == 0
            || input.samples.size() > kMaxIntermediateSamples
            || input_frames > kMaxIntermediateSamples
                    / static_cast<size_t>(output_channels)) {
        error = "El PCM supera el límite de memoria admitido por el encoder móvil.";
        return false;
    }

    size_t output_frames = 0;
    if (!calculate_output_frames(input_frames, input.sample_rate,
                                 output_rate, output_frames)) {
        error = "La duración PCM supera el límite de frames admitido.";
        return false;
    }

    const size_t mapped_samples = input_frames * static_cast<size_t>(output_channels);
    const size_t encoded_samples = output_frames * static_cast<size_t>(output_channels);
    if (mapped_samples > kMaxIntermediateSamples
            || encoded_samples > kMaxIntermediateSamples) {
        error = "La conversión requiere demasiada memoria intermedia.";
        return false;
    }

    std::vector<int16_t> mapped = convert_channels(input, output_channels);
    std::vector<int16_t> pcm = resample_linear(mapped, input_frames, output_frames,
                                               output_channels, input.sample_rate,
                                               output_rate);
    const size_t frames = pcm.size() / static_cast<size_t>(output_channels);
    const size_t payload_size = output_channels == 2 ? frames : (frames + 1) / 2;

    if (payload_size > std::numeric_limits<uint32_t>::max()
            || payload_size > (std::numeric_limits<size_t>::max() - 14u)) {
        error = "El archivo KVAG resultante sería demasiado grande.";
        return false;
    }

    output.assign(14u + payload_size, 0);
    std::memcpy(output.data(), "KVAG", 4);
    put_le32(output, 4, static_cast<uint32_t>(payload_size));
    put_le32(output, 8, static_cast<uint32_t>(output_rate));
    put_le16(output, 12, static_cast<uint16_t>(output_channels - 1));

    ImaState states[2]{};
    uint8_t* dst = output.data() + 14;
    if (output_channels == 2) {
        for (size_t i = 0; i < frames; ++i) {
            const uint8_t left = encode_nibble(states[0], pcm[i * 2]);
            const uint8_t right = encode_nibble(states[1], pcm[i * 2 + 1]);
            dst[i] = static_cast<uint8_t>((left << 4) | right);
        }
    } else {
        for (size_t i = 0; i < payload_size; ++i) {
            const size_t a = i * 2;
            const uint8_t high = encode_nibble(states[0], pcm[a]);
            const uint8_t low = (a + 1 < frames)
                    ? encode_nibble(states[0], pcm[a + 1]) : 0;
            dst[i] = static_cast<uint8_t>((high << 4) | low);
        }
    }
    return true;
}

} // namespace themevag
