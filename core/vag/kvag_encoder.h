#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace themevag {
struct Pcm16 {
    int sample_rate = 0;
    int channels = 0;
    std::vector<int16_t> samples; // interleaved signed PCM16
};

bool encode_kvag_ima_ssi(const Pcm16& input, int output_rate, int output_channels,
                         std::vector<uint8_t>& output, std::string& error);
}
