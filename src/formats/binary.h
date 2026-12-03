#pragma once

#include "../crc.h"
#include "iubpatch/patch.h"
#include <algorithm>
#include <limits>
#include <cstring>
#include <string_view>

namespace iubpatch::detail {

using View = std::span<const Byte>;

Result<Bytes> apply_ups_view(View patch, View source, const PatchOptions& options);
Result<Bytes> apply_ips_view(View patch, View source, const PatchOptions& options);
void advise_large_output(Bytes& output, std::size_t size);

inline bool starts_with(View bytes, std::string_view magic) {
    return bytes.size() >= magic.size() && std::memcmp(bytes.data(), magic.data(), magic.size()) == 0;
}

class Cursor {
public:
    explicit Cursor(View bytes) : bytes_(bytes) {}
    std::size_t remaining() const { return bytes_.size() - position_; }
    std::size_t position() const { return position_; }

    bool skip(std::size_t count) {
        if (count > remaining()) return false;
        position_ += count;
        return true;
    }

    bool number(std::size_t& result) {
        if (!remaining()) return false;
        const auto first = bytes_[position_++];
        result = first & 127;
        if (first & 128) return true;
        constexpr auto max = std::numeric_limits<std::size_t>::max();
        constexpr auto bits = std::numeric_limits<std::size_t>::digits;
        for (unsigned shift = 7; shift < bits && remaining(); shift += 7) {
            const auto byte = bytes_[position_++];
            // Continued digits include the bijective base-128 bias in addition to their value.
            const std::size_t digit = (byte & 127) + 1;
            if (digit > ((max - result) >> shift)) return false;
            result += digit << shift;
            if (byte & 128) return true;
        }
        return false;
    }

private:
    View bytes_;
    std::size_t position_ = 0;
};

inline std::uint32_t little32(View bytes) {
    return std::uint32_t(bytes[0]) | (std::uint32_t(bytes[1]) << 8) |
           (std::uint32_t(bytes[2]) << 16) | (std::uint32_t(bytes[3]) << 24);
}

struct Checksums {
    std::uint32_t source, target, patch, actual_patch;
    explicit Checksums(View bytes)
        : source(little32(bytes.last(12))), target(little32(bytes.last(8))),
          patch(little32(bytes.last(4))), actual_patch(checksum(bytes.first(bytes.size() - 4))) {}

    Result<void> validate() const {
        if (patch != actual_patch) return ErrorInfo{ErrorCode::ChecksumMismatch, "Patch CRC32 mismatch"};
        return {};
    }
};

inline Result<void> check_input(View input, const PatchOptions& options,
                                std::size_t expected_size, const Checksums& sums) {
    if (options.validate_src_size && !options.allow_size_mismatch && input.size() != expected_size)
        return ErrorInfo{ErrorCode::SourceSizeMismatch, "Source size mismatch"};
    if (options.verify_checksums) {
        auto result = sums.validate();
        if (!result) return result;
        if (checksum(input) != sums.source)
            return ErrorInfo{ErrorCode::ChecksumMismatch, "Source CRC32 mismatch"};
    }
    return {};
}

inline Result<void> check_target(View target, const Checksums& sums) {
    if (checksum(target) != sums.target)
        return ErrorInfo{ErrorCode::ChecksumMismatch, "Target CRC32 mismatch"};
    return {};
}

inline Result<void> verify_checksums(View source, View target, std::size_t source_size,
                                     std::size_t target_size, const Checksums& sums) {
    auto checked = check_input(source, {}, source_size, sums);
    if (!checked) return checked;
    if (target.size() != target_size)
        return ErrorInfo{ErrorCode::OutputMismatch, "Target size mismatch"};
    return check_target(target, sums);
}

inline Result<Bytes> allocate_output(std::size_t size, const PatchOptions& options, View initial = {}) {
    if (size > Bytes{}.max_size() || (options.max_output_size && size > options.max_output_size))
        return ErrorInfo{ErrorCode::PatchTooLarge, "Target exceeds output size limit"};
    try {
        Bytes out;
        out.reserve(size);
        advise_large_output(out, size);
        auto prefix = initial.first(std::min(initial.size(), size));
        if (!prefix.empty()) out.insert(out.end(), prefix.begin(), prefix.end());
        out.resize(size);
        return out;
    } catch (const std::bad_alloc&) {
        return ErrorInfo{ErrorCode::OutOfMemory, "Cannot allocate target"};
    }
}

} // namespace iubpatch::detail
