// SSE kernel adapted from Chromium third_party/zlib/crc32_simd.c at 53a2b53baf52.
// Copyright 2017 The Chromium Authors. See LICENSE.chromium.
#include "crc.h"
#include <algorithm>
#include <bit>
#ifdef __linux__
#include <sched.h>
#include <thread>
#endif
#if defined(IUB_ENABLE_SIMD) && defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#define IUB_X86_CRC
#include <emmintrin.h>
#include <smmintrin.h>
#include <wmmintrin.h>

#if defined(__GNUC__) || defined(__clang__)
__attribute__((__target__("sse4.2,pclmul")))
#endif
static uint32_t fold_crc(  /* SSE4.2+PCLMUL */
    const unsigned char *buf,
    std::size_t len,
    uint32_t crc)
{
    /*
     * Definitions of the bit-reflected domain constants k1,k2,k3, etc and
     * the CRC32+Barrett polynomials given at the end of the paper.
     */
    alignas(16) static const uint64_t k1k2[] = { 0x0154442bd4, 0x01c6e41596 };
    alignas(16) static const uint64_t k3k4[] = { 0x01751997d0, 0x00ccaa009e };
    alignas(16) static const uint64_t k5k0[] = { 0x0163cd6124, 0x0000000000 };
    alignas(16) static const uint64_t poly[] = { 0x01db710641, 0x01f7011641 };

    __m128i x0, x1, x2, x3, x4, x5, x6, x7, x8, y5, y6, y7, y8;

    /*
     * There's at least one block of 64.
     */
    x1 = _mm_loadu_si128((__m128i *)(buf + 0x00));
    x2 = _mm_loadu_si128((__m128i *)(buf + 0x10));
    x3 = _mm_loadu_si128((__m128i *)(buf + 0x20));
    x4 = _mm_loadu_si128((__m128i *)(buf + 0x30));

    x1 = _mm_xor_si128(x1, _mm_cvtsi32_si128(crc));

    x0 = _mm_load_si128((__m128i *)k1k2);

    buf += 64;
    len -= 64;

    /*
     * Parallel fold blocks of 64, if any.
     */
    while (len >= 64)
    {
        x5 = _mm_clmulepi64_si128(x1, x0, 0x00);
        x6 = _mm_clmulepi64_si128(x2, x0, 0x00);
        x7 = _mm_clmulepi64_si128(x3, x0, 0x00);
        x8 = _mm_clmulepi64_si128(x4, x0, 0x00);

        x1 = _mm_clmulepi64_si128(x1, x0, 0x11);
        x2 = _mm_clmulepi64_si128(x2, x0, 0x11);
        x3 = _mm_clmulepi64_si128(x3, x0, 0x11);
        x4 = _mm_clmulepi64_si128(x4, x0, 0x11);

        y5 = _mm_loadu_si128((__m128i *)(buf + 0x00));
        y6 = _mm_loadu_si128((__m128i *)(buf + 0x10));
        y7 = _mm_loadu_si128((__m128i *)(buf + 0x20));
        y8 = _mm_loadu_si128((__m128i *)(buf + 0x30));

        x1 = _mm_xor_si128(x1, x5);
        x2 = _mm_xor_si128(x2, x6);
        x3 = _mm_xor_si128(x3, x7);
        x4 = _mm_xor_si128(x4, x8);

        x1 = _mm_xor_si128(x1, y5);
        x2 = _mm_xor_si128(x2, y6);
        x3 = _mm_xor_si128(x3, y7);
        x4 = _mm_xor_si128(x4, y8);

        buf += 64;
        len -= 64;
    }

    /*
     * Fold into 128-bits.
     */
    x0 = _mm_load_si128((__m128i *)k3k4);

    x5 = _mm_clmulepi64_si128(x1, x0, 0x00);
    x1 = _mm_clmulepi64_si128(x1, x0, 0x11);
    x1 = _mm_xor_si128(x1, x2);
    x1 = _mm_xor_si128(x1, x5);

    x5 = _mm_clmulepi64_si128(x1, x0, 0x00);
    x1 = _mm_clmulepi64_si128(x1, x0, 0x11);
    x1 = _mm_xor_si128(x1, x3);
    x1 = _mm_xor_si128(x1, x5);

    x5 = _mm_clmulepi64_si128(x1, x0, 0x00);
    x1 = _mm_clmulepi64_si128(x1, x0, 0x11);
    x1 = _mm_xor_si128(x1, x4);
    x1 = _mm_xor_si128(x1, x5);

    /*
     * Single fold blocks of 16, if any.
     */
    while (len >= 16)
    {
        x2 = _mm_loadu_si128((__m128i *)buf);

        x5 = _mm_clmulepi64_si128(x1, x0, 0x00);
        x1 = _mm_clmulepi64_si128(x1, x0, 0x11);
        x1 = _mm_xor_si128(x1, x2);
        x1 = _mm_xor_si128(x1, x5);

        buf += 16;
        len -= 16;
    }

    /*
     * Fold 128-bits to 64-bits.
     */
    x2 = _mm_clmulepi64_si128(x1, x0, 0x10);
    x3 = _mm_setr_epi32(~0, 0, ~0, 0);
    x1 = _mm_srli_si128(x1, 8);
    x1 = _mm_xor_si128(x1, x2);

    x0 = _mm_loadl_epi64((__m128i*)k5k0);

    x2 = _mm_srli_si128(x1, 4);
    x1 = _mm_and_si128(x1, x3);
    x1 = _mm_clmulepi64_si128(x1, x0, 0x00);
    x1 = _mm_xor_si128(x1, x2);

    /*
     * Barret reduce to 32-bits.
     */
    x0 = _mm_load_si128((__m128i*)poly);

    x2 = _mm_and_si128(x1, x3);
    x2 = _mm_clmulepi64_si128(x2, x0, 0x10);
    x2 = _mm_and_si128(x2, x3);
    x2 = _mm_clmulepi64_si128(x2, x0, 0x00);
    x1 = _mm_xor_si128(x1, x2);

    /*
     * Return the crc32.
     */
    return _mm_extract_epi32(x1, 1);
}
#endif

namespace iubpatch::detail {
static std::uint32_t serial_crc(std::uint32_t state, std::span<const std::uint8_t> bytes) {
#ifdef IUB_X86_CRC
    if (bytes.size() >= 64 && __builtin_cpu_supports("pclmul") && __builtin_cpu_supports("sse4.2")) {
        const auto count = bytes.size() & ~std::size_t(15);
        state = fold_crc(bytes.data(), count, state);
        bytes = bytes.subspan(count);
    }
#endif
    return portable_crc(state, bytes);
}

namespace {
using Matrix = std::array<std::uint32_t, 32>;
constexpr std::uint32_t multiply(const Matrix& matrix, std::uint32_t value) {
    std::uint32_t result = 0;
    while (value) {
        result ^= matrix[std::countr_zero(value)];
        value &= value - 1;
    }
    return result;
}
// MSVC's default constexpr budget is smaller than the full 64-bit shift table.
#ifdef _MSC_VER
const
#else
constexpr
#endif
auto shifts = [] {
    std::array<Matrix, sizeof(std::size_t) * 8> powers{};
    for (unsigned i = 0; i < 32; ++i) {
        const auto bit = std::uint32_t(1) << i;
        powers[0][i] = (bit >> 8) ^ crc_tables[0][bit & 255];
    }
    for (std::size_t i = 1; i < powers.size(); ++i)
        for (unsigned j = 0; j < 32; ++j)
            powers[i][j] = multiply(powers[i-1], powers[i-1][j]);
    return powers;
}();
}

std::uint32_t shift_crc(std::uint32_t state, std::size_t zero_bytes) {
    while (zero_bytes) {
        state = multiply(shifts[std::countr_zero(zero_bytes)], state);
        zero_bytes &= zero_bytes - 1;
    }
    return state;
}

std::uint32_t update_crc(std::uint32_t state, std::span<const std::uint8_t> bytes) {
#ifdef __linux__
    constexpr std::size_t min_chunk = 8U << 20;
    if (bytes.size() >= 2 * min_chunk) {
        cpu_set_t affinity;
        if (sched_getaffinity(0, sizeof(affinity), &affinity) == 0) {
            const auto workers = std::min<std::size_t>({4, std::size_t(CPU_COUNT(&affinity)), bytes.size() / min_chunk});
            if (workers > 1) {
                const auto chunk = bytes.size() / workers;
                std::array<std::uint32_t, 4> partial{};
                std::array<std::jthread, 3> threads;
                std::size_t i = 0;
                try {
                    for (; i + 1 < workers; ++i)
                        threads[i] = std::jthread([&, i] {
                            partial[i] = serial_crc(i == 0 ? state : 0, bytes.subspan(i * chunk, chunk));
                        });
                } catch (const std::system_error&) {
                    // Complete undispatched chunks on the calling thread under resource pressure.
                }
                const auto suffix = bytes.subspan(i * chunk);
                const auto tail = serial_crc(i == 0 ? state : 0, suffix);
                std::uint32_t combined = 0;
                for (std::size_t j = 0; j < i; ++j) {
                    threads[j].join();
                    combined ^= shift_crc(partial[j], bytes.size() - (j + 1) * chunk);
                }
                return combined ^ tail;
            }
        }
    }
#endif
    return serial_crc(state, bytes);
}
}
