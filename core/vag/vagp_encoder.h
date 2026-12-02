#pragma once
#include "kvag_encoder.h"
#include <cstdint>
#include <string>
#include <vector>

namespace themevag {
// Sony VAGp v2.1 (HEVAG), stereo 48 kHz, with 0x10-byte channel interleave.
// Intentionally separate from KVAG/IMA SSI theme music and ATRAC9.
bool encode_vagp_hevag(const Pcm16& input, int output_rate,
                       const std::string& sound_name,
                       std::vector<uint8_t>& output, std::string& error);
}
