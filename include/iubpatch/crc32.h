#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace iubpatch {
namespace detail {
inline constexpr auto crc_tables = [] {
    std::array<std::array<std::uint32_t, 256>, 8> tables{};
    for (unsigned i = 0; i < 256; ++i) {
        std::uint32_t crc = i;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
        tables[0][i] = crc;
    }
    for (unsigned slice = 1; slice < 8; ++slice)
        for (unsigned i = 0; i < 256; ++i) {
            const auto crc = tables[slice - 1][i];
            tables[slice][i] = (crc >> 8) ^ tables[0][crc & 255];
        }
    return tables;
}();
} // namespace detail

inline constexpr auto& crc32_table = detail::crc_tables[0];

namespace detail {
inline std::uint32_t portable_crc(std::uint32_t crc, std::span<const std::uint8_t> bytes) {
    const auto& t = detail::crc_tables;
    while (bytes.size() >= 8) {
        std::uint32_t low;
        if constexpr (std::endian::native == std::endian::little)
            std::memcpy(&low, bytes.data(), sizeof(low));
        else
            low = std::uint32_t(bytes[0]) | (std::uint32_t(bytes[1]) << 8) |
                  (std::uint32_t(bytes[2]) << 16) | (std::uint32_t(bytes[3]) << 24);
        low ^= crc;
        crc = t[7][low & 255] ^ t[6][(low >> 8) & 255] ^ t[5][(low >> 16) & 255] ^
              t[4][low >> 24] ^ t[3][bytes[4]] ^ t[2][bytes[5]] ^ t[1][bytes[6]] ^ t[0][bytes[7]];
        bytes = bytes.subspan(8);
    }
    for (auto byte : bytes) crc = (crc >> 8) ^ t[0][(crc ^ byte) & 255];
    return crc;
}
} // namespace detail

inline std::uint32_t calc_crc32(std::span<const std::uint8_t> bytes) {
    return ~detail::portable_crc(0xffffffffu, bytes);
}

inline std::uint32_t calc_crc32(const std::vector<std::uint8_t>& bytes) {
    return calc_crc32(std::span<const std::uint8_t>(bytes));
}
} // namespace iubpatch
