// SYNWAVE-FIRMWARE - CRC-32C (Castagnoli), of the records, the segments and the images.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

#pragma once

#include <cstddef>
#include <cstdint>

namespace synwave::firmware {

// Feed the previous result to go on; 0 starts.
inline std::uint32_t crc32c(const std::uint8_t* data, std::size_t length, std::uint32_t previous = 0) {
    std::uint32_t crc = ~previous;
    for (std::size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0x82F63B78U & (0U - (crc & 1U)));
    }
    return ~crc;
}

}  // namespace synwave::firmware
