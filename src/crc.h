#pragma once
#include "iubpatch/crc32.h"

namespace iubpatch::detail {
// Internal IEEE CRC state uses no initial or final complement.
std::uint32_t update_crc(std::uint32_t state, std::span<const std::uint8_t> bytes);
std::uint32_t shift_crc(std::uint32_t state, std::size_t zero_bytes);
inline std::uint32_t checksum(std::span<const std::uint8_t> bytes) {
    return ~update_crc(~0u, bytes);
}
}
