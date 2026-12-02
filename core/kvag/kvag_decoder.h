#pragma once
#include "at9.h"
#include <cstdint>
#include <string>
#include <vector>

namespace themeaudio {
// Decode Sony/S&S KVAG (IMA SSI) into interleaved float PCM.
// Supports mono and stereo KVAG payloads; source rate is preserved.
bool decode_kvag(const std::vector<uint8_t>& bytes, at9::Audio& out, std::string& error);
}
