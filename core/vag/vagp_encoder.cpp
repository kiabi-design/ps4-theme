#include "vagp_encoder.h"
#include "hevag_coefficients.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace themevag {
namespace {
constexpr size_t kHevagFrameSamples = 28;
constexpr size_t kHevagFrameBytes = 16;
constexpr size_t kVagpHeaderBytes = 48;
constexpr size_t kMaxDurationSeconds = 30; // Navigation SFX are short; bounds CPU/memory on phones.
constexpr size_t kCandidateCount = 8;
constexpr int kCoefficientScale = 8192;


struct PredictorCandidate {
    int index = 0;
    double residualEnergy = std::numeric_limits<double>::infinity();
    double maxResidual = 0.0;
};

void put_be32(std::vector<uint8_t>& out, size_t at, uint32_t value) {
    out[at] = static_cast<uint8_t>(value >> 24);
    out[at + 1] = static_cast<uint8_t>(value >> 16);
    out[at + 2] = static_cast<uint8_t>(value >> 8);
    out[at + 3] = static_cast<uint8_t>(value);
}

int clamp16(int value) { return std::max(-32768, std::min(32767, value)); }

std::array<std::vector<int16_t>, 2> make_stereo_48k(const Pcm16& input, int outputRate) {
    const size_t inFrames = input.samples.size() / static_cast<size_t>(input.channels);
    const size_t outFrames = static_cast<size_t>(std::llround(
            static_cast<long double>(inFrames) * outputRate / input.sample_rate));
    std::array<std::vector<int16_t>, 2> stereo{
        std::vector<int16_t>(outFrames), std::vector<int16_t>(outFrames)
    };
    for (size_t i = 0; i < outFrames; ++i) {
        const long double position = static_cast<long double>(i) * input.sample_rate / outputRate;
        const size_t leftFrame = std::min(static_cast<size_t>(position), inFrames - 1u);
        const size_t rightFrame = std::min(leftFrame + 1u, inFrames - 1u);
        const long double fraction = position - static_cast<long double>(leftFrame);
        for (size_t channel = 0; channel < 2u; ++channel) {
            const size_t sourceChannel = input.channels == 1 ? 0u : channel;
            const int first = input.samples[leftFrame * static_cast<size_t>(input.channels) + sourceChannel];
            const int second = input.samples[rightFrame * static_cast<size_t>(input.channels) + sourceChannel];
            const long double value = static_cast<long double>(first)
                    + static_cast<long double>(second - first) * fraction;
            stereo[channel][i] = static_cast<int16_t>(clamp16(static_cast<int>(std::llround(value))));
        }
    }
    return stereo;
}

float coefficient(int predictor, int tap) {
    return static_cast<float>(hevag_detail::kHevagCoefficients[predictor][tap])
            / static_cast<float>(kCoefficientScale);
}

float prediction(const std::array<float, 4>& history, int predictor) {
    return history[0] * coefficient(predictor, 0)
            + history[1] * coefficient(predictor, 1)
            + history[2] * coefficient(predictor, 2)
            + history[3] * coefficient(predictor, 3);
}

std::array<float, 4> source_history_for_sample(
        const std::vector<int16_t>& pcm, size_t sampleOffset,
        size_t blockStart, const std::array<float, 4>& decodedHistory) {
    std::array<float, 4> result{};
    for (size_t tap = 0; tap < 4; ++tap) {
        const long long relative = static_cast<long long>(sampleOffset)
                - static_cast<long long>(tap) - 1ll;
        if (relative >= 0) {
            const size_t sourceIndex = blockStart + static_cast<size_t>(relative);
            result[tap] = sourceIndex < pcm.size() ? static_cast<float>(pcm[sourceIndex]) : 0.0f;
        } else {
            const size_t historyIndex = static_cast<size_t>(-relative - 1ll);
            result[tap] = decodedHistory[historyIndex];
        }
    }
    return result;
}

std::array<PredictorCandidate, kCandidateCount> rank_predictors(
        const std::vector<int16_t>& pcm, size_t blockStart,
        const std::array<float, 4>& decodedHistory) {
    std::array<PredictorCandidate, 128> all{};
    for (int predictor = 0; predictor < 128; ++predictor) {
        double energy = 0.0;
        double maxResidual = 0.0;
        for (size_t i = 0; i < kHevagFrameSamples; ++i) {
            const size_t index = blockStart + i;
            const int target = index < pcm.size() ? pcm[index] : 0;
            const auto previous = source_history_for_sample(pcm, i, blockStart, decodedHistory);
            const double predicted = previous[0] * coefficient(predictor, 0)
                    + previous[1] * coefficient(predictor, 1)
                    + previous[2] * coefficient(predictor, 2)
                    + previous[3] * coefficient(predictor, 3);
            const double residual = static_cast<double>(target) - predicted;
            energy += residual * residual;
            maxResidual = std::max(maxResidual, std::fabs(residual));
        }
        all[static_cast<size_t>(predictor)] = {predictor, energy, maxResidual};
    }
    std::partial_sort(all.begin(), all.begin() + kCandidateCount, all.end(),
            [](const PredictorCandidate& a, const PredictorCandidate& b) {
                return a.residualEnergy < b.residualEnergy;
            });
    std::array<PredictorCandidate, kCandidateCount> result{};
    std::copy_n(all.begin(), kCandidateCount, result.begin());
    return result;
}

int choose_base_shift(double peak) {
    // HEVAG encoders use shifts 1..12 for the normal search. Shift 0 is the
    // overflow fallback only when the residual peak exceeds the shift-1 range.
    if (peak > 7.0 * static_cast<double>(1u << 11)) return 0;
    for (int shift = 1; shift <= 12; ++shift) {
        const double step = static_cast<double>(1u << (12 - shift));
        if (peak <= 7.0 * step) return shift;
    }
    return 12;
}

struct Trial {
    std::array<uint8_t, 16> bytes{};
    std::array<float, 4> history{};
    double error = std::numeric_limits<double>::infinity();
};

Trial encode_trial(const std::vector<int16_t>& pcm, size_t blockStart,
                   const std::array<float, 4>& initialHistory,
                   int predictor, int shift) {
    Trial trial;
    trial.error = 0.0;
    trial.history = initialHistory;
    trial.bytes[0] = static_cast<uint8_t>(((predictor & 0x0f) << 4) | (shift & 0x0f));
    trial.bytes[1] = static_cast<uint8_t>(predictor & 0xf0); // navigation sample blocks use flag 0
    const float step = static_cast<float>(1u << (12 - shift));
    for (size_t i = 0; i < kHevagFrameSamples; ++i) {
        const size_t index = blockStart + i;
        const float target = index < pcm.size() ? static_cast<float>(pcm[index]) : 0.0f;
        const float predicted = prediction(trial.history, predictor);
        const float quantized = std::max(-8.0f, std::min(7.0f,
                std::nearbyint((target - predicted) / step)));
        const int nibble = static_cast<int>(quantized);
        const float reconstructed = predicted + quantized * step;
        const double difference = static_cast<double>(target - reconstructed);
        trial.error += difference * difference;
        trial.history[3] = trial.history[2];
        trial.history[2] = trial.history[1];
        trial.history[1] = trial.history[0];
        trial.history[0] = reconstructed;
        const size_t byteIndex = 2u + i / 2u;
        if ((i & 1u) == 0u) {
            trial.bytes[byteIndex] = static_cast<uint8_t>(nibble & 0x0f);
        } else {
            trial.bytes[byteIndex] |= static_cast<uint8_t>((nibble & 0x0f) << 4);
        }
    }
    return trial;
}

Trial encode_hevag_frame(const std::vector<int16_t>& pcm, size_t blockStart,
                         std::array<float, 4>& history) {
    const auto candidates = rank_predictors(pcm, blockStart, history);
    Trial best;
    for (const PredictorCandidate& candidate : candidates) {
        const int baseShift = choose_base_shift(candidate.maxResidual);
        for (int extra = 0; extra <= 1; ++extra) {
            const int shift = std::min(12, baseShift + extra);
            Trial trial = encode_trial(pcm, blockStart, history, candidate.index, shift);
            if (trial.error < best.error) best = trial;
        }
    }
    history = best.history;
    return best;
}

} // namespace

bool encode_vagp_hevag(const Pcm16& input, int output_rate,
                       const std::string& sound_name,
                       std::vector<uint8_t>& output, std::string& error) {
    output.clear();
    error.clear();
    if (input.sample_rate < 8000 || input.sample_rate > 192000
            || (input.channels != 1 && input.channels != 2)
            || input.samples.empty()
            || input.samples.size() % static_cast<size_t>(input.channels) != 0) {
        error = "PCM16 de entrada no válido.";
        return false;
    }
    if (output_rate != 48000) {
        error = "VAGp/HEVAG de navegación requiere 48000 Hz.";
        return false;
    }
    const size_t inputFrames = input.samples.size() / static_cast<size_t>(input.channels);
    if (inputFrames == 0 || static_cast<long double>(inputFrames) / input.sample_rate
            > static_cast<long double>(kMaxDurationSeconds)) {
        error = "El audio de navegación supera el límite de 30 segundos.";
        return false;
    }

    // The supplied Slime Rancher PS4 theme samples are VAGp v2.1 stereo:
    // two interleaved 16-byte HEVAG channel frames, 48 kHz, with a 48-byte header.
    // Mono MP3 sources are duplicated to dual-mono; stereo sources retain L/R.
    const auto pcm = make_stereo_48k(input, output_rate);
    if (pcm[0].empty() || pcm[0].size() != pcm[1].size()
            || pcm[0].size() > static_cast<size_t>(output_rate) * kMaxDurationSeconds) {
        error = "La duración del audio no es válida para VAGp.";
        return false;
    }

    const size_t audioBlocks = (pcm[0].size() + kHevagFrameSamples - 1u) / kHevagFrameSamples;
    // Exact per-channel frame structure observed in se_cursor.vag, se_decide.vag
    // and se_cancel.vag: one zero history frame, coded audio frames (the final
    // coded frame carries flag 1), then one flag-7 terminal frame. Channels are
    // interleaved every 0x10 bytes. The flag-1 frame may still contain audio.
    constexpr size_t kLeadingFrames = 1;
    constexpr size_t kTerminalFrames = 1;
    const size_t framesPerChannel = kLeadingFrames + audioBlocks + kTerminalFrames;
    const size_t payloadBytes = framesPerChannel * kHevagFrameBytes * 2u;
    if (payloadBytes > std::numeric_limits<uint32_t>::max()) {
        error = "El archivo VAGp sería demasiado grande.";
        return false;
    }

    output.assign(kVagpHeaderBytes + payloadBytes, 0);
    std::memcpy(output.data(), "VAGp", 4);
    put_be32(output, 4, 0x00020001u); // VAGp v2.1 = PS4/Vita HEVAG profile
    put_be32(output, 8, 0u);
    put_be32(output, 12, static_cast<uint32_t>(payloadBytes));
    put_be32(output, 16, static_cast<uint32_t>(output_rate));
    put_be32(output, 20, 0u);
    put_be32(output, 24, 0u);
    put_be32(output, 28, 0x00000200u); // 0x1e = 2 channels, as in the three Slime Rancher references
    const size_t nameLen = std::min<size_t>(16u, sound_name.size());
    if (nameLen) std::memcpy(output.data() + 32u, sound_name.data(), nameLen);

    std::array<std::vector<std::array<uint8_t, kHevagFrameBytes>>, 2> channelFrames;
    for (size_t channel = 0; channel < 2u; ++channel) {
        auto& frames = channelFrames[channel];
        frames.reserve(framesPerChannel);
        frames.emplace_back(); // leading 0x00/0x00 frame for decoder history initialization
        std::array<float, 4> history{0.0f, 0.0f, 0.0f, 0.0f};
        for (size_t block = 0; block < audioBlocks; ++block) {
            Trial encoded = encode_hevag_frame(pcm[channel], block * kHevagFrameSamples, history);
            if (block + 1u == audioBlocks) {
                encoded.bytes[1] = static_cast<uint8_t>(encoded.bytes[1] | 0x01u);
            }
            frames.push_back(encoded.bytes);
        }
        std::array<uint8_t, kHevagFrameBytes> terminalFrame{};
        terminalFrame[0] = 0x00;
        terminalFrame[1] = 0x07;
        std::fill(terminalFrame.begin() + 2, terminalFrame.end(), 0x77);
        frames.push_back(terminalFrame);
    }

    // VAGp v2.1 stereo uses a 0x10-byte channel interleave, not planar channel data.
    for (size_t frame = 0; frame < framesPerChannel; ++frame) {
        uint8_t* destination = output.data() + kVagpHeaderBytes + frame * 32u;
        std::memcpy(destination, channelFrames[0][frame].data(), kHevagFrameBytes);
        std::memcpy(destination + kHevagFrameBytes,
                    channelFrames[1][frame].data(), kHevagFrameBytes);
    }
    return true;
}

} // namespace themevag
