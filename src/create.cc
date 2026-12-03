#include "iubpatch/create.h"
#include "file_output.h"
#include "formats/binary.h"
#include <filesystem>

namespace iubpatch {
namespace {
using detail::View;
using Format = CreateOptions::Format;

void number(Bytes& out, std::size_t value) {
    while (value >= 128) {
        out.push_back(static_cast<Byte>(value & 127));
        value = (value >> 7) - 1;
    }
    out.push_back(static_cast<Byte>(128 | value));
}

void little32(Bytes& out, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        out.push_back(static_cast<Byte>(value));
        value >>= 8;
    }
}

void footer(Bytes& out, View source, View target) {
    little32(out, detail::checksum(source));
    little32(out, detail::checksum(target));
    little32(out, detail::checksum(out));
}

void big_endian(Bytes& out, std::size_t value, unsigned width) {
    while (width) out.push_back(static_cast<Byte>(value >> (--width * 8)));
}

std::size_t repeat_length(View data, std::size_t pos, std::size_t limit) {
    std::size_t end = pos + 1;
    while (end < limit && data[end] == data[pos]) ++end;
    return end - pos;
}

Result<Bytes> encode_ips(View source, View target, const CreateOptions& options) {
    const bool wide = options.format == Format::IPS32;
    const unsigned width = wide ? 4 : 3;
    const std::size_t marker = wide ? 0x45454f46 : 0x454f46;
    const std::uint64_t limit = wide ? UINT32_MAX : 0xffffffu;
    if (target.size() < source.size() && target.size() > limit)
        return ErrorInfo{ErrorCode::PatchTooLarge, "Truncate size exceeds the chosen IPS width"};
    Bytes out = wide ? Bytes{'I','P','S','3','2'} : Bytes{'P','A','T','C','H'};
    const std::size_t threshold = options.optimization_level == 2 ? 4 : 8;
    for (std::size_t pos = 0; pos < target.size();) {
        if (pos < source.size() && target[pos] == source[pos]) {
            ++pos;
            continue;
        }
        // The terminator is reserved as an offset. Include its predecessor if necessary.
        const auto start = pos == marker ? pos - 1 : pos;
        if (start > limit) return ErrorInfo{ErrorCode::PatchTooLarge, "Offset exceeds the chosen IPS width"};
        const auto end = start + std::min<std::size_t>(65535, target.size() - start);
        const auto repeat = options.optimization_level ? repeat_length(target, start, end) : 1;
        big_endian(out, start, width);
        if (repeat >= threshold) {
            big_endian(out, 0, 2);
            big_endian(out, repeat, 2);
            out.push_back(target[start]);
            pos = start + repeat;
        } else {
            ++pos;
            while (pos < end && (pos >= source.size() || target[pos] != source[pos])) {
                if (options.optimization_level && end - pos >= threshold &&
                    repeat_length(target, pos, pos + threshold) == threshold) break;
                ++pos;
            }
            big_endian(out, pos - start, 2);
            out.insert(out.end(), target.begin() + start, target.begin() + pos);
        }
    }
    big_endian(out, marker, width);
    if (target.size() < source.size()) big_endian(out, target.size(), width);
    return out;
}

Bytes encode_ups(View source, View target) {
    Bytes out{'U','P','S','1'};
    number(out, source.size());
    number(out, target.size());
    const auto extent = std::max(source.size(), target.size());
    auto difference = [&](std::size_t pos) -> Byte {
        return (pos < source.size() ? source[pos] : 0) ^ (pos < target.size() ? target[pos] : 0);
    };
    std::size_t next = 0, pos = 0;
    while (pos < extent) {
        if (!difference(pos)) { ++pos; continue; }
        number(out, pos - next);
        do { out.push_back(difference(pos++)); } while (pos < extent && difference(pos));
        out.push_back(0);
        if (pos < extent) ++pos;
        next = pos;
    }
    footer(out, source, target);
    return out;
}

Result<Bytes> encode_bps(View source, View target, const CreateOptions& options) {
    // The action word reserves two bits for the opcode.
    if (target.size() > SIZE_MAX / 4)
        return ErrorInfo{ErrorCode::PatchTooLarge, "Target too large for BPS encoder"};
    Bytes out{'B','P','S','1'};
    number(out, source.size());
    number(out, target.size());
    number(out, options.include_metadata ? options.metadata.size() : 0);
    if (options.include_metadata) out.insert(out.end(), options.metadata.begin(), options.metadata.end());
    auto matches = [&](std::size_t pos) {
        return options.optimization_level && pos < source.size() && source[pos] == target[pos];
    };
    auto repeats = [&](std::size_t pos) {
        return options.optimization_level == 2 && pos > 0 && target.size() - pos >= 4 &&
               target[pos - 1] == target[pos] && repeat_length(target, pos, pos + 4) == 4;
    };
    std::size_t relative = 0, pos = 0;
    while (pos < target.size()) {
        const auto start = pos++;
        if (matches(start)) {
            while (pos < target.size() && matches(pos)) ++pos;
            number(out, (pos - start - 1) * 4);
        } else if (repeats(start)) {
            while (pos < target.size() && target[pos] == target[start]) ++pos;
            number(out, (pos - start - 1) * 4 + 3);
            const auto from = start - 1;
            number(out, from >= relative ? (from - relative) * 2 : (relative - from) * 2 + 1);
            relative = pos - 1;
        } else {
            while (pos < target.size() && !matches(pos) && !repeats(pos)) ++pos;
            number(out, (pos - start - 1) * 4 + 1);
            out.insert(out.end(), target.begin() + start, target.begin() + pos);
        }
    }
    footer(out, source, target);
    return out;
}
} // namespace

Result<Bytes> create_patch(View source, View target, const CreateOptions& options) try {
    if (options.optimization_level < 0 || options.optimization_level > 2)
        return ErrorInfo{ErrorCode::InvalidArgument, "Optimization level must be 0, 1 or 2"};
    switch (options.format) {
        case CreateOptions::Format::IPS:
        case CreateOptions::Format::IPS32: return encode_ips(source, target, options);
        case CreateOptions::Format::UPS: return encode_ups(source, target);
        case CreateOptions::Format::BPS:
        case CreateOptions::Format::Auto: return encode_bps(source, target, options);
    }
    return ErrorInfo{ErrorCode::InvalidArgument, "Unknown creation format"};
} catch (const std::bad_alloc&) {
    return ErrorInfo{ErrorCode::OutOfMemory, "Cannot allocate encoded patch"};
} catch (const std::length_error&) {
    return ErrorInfo{ErrorCode::PatchTooLarge, "Encoded patch exceeds maximum size"};
}

Result<void> create_patch_file(const std::string& source, const std::string& target,
                               const std::string& path, const CreateOptions& requested) {
    if (detail::same_file(path, source) || detail::same_file(path, target))
        return ErrorInfo{ErrorCode::InvalidArgument, "Patch output coincides with an input"};
    auto options = requested;
    if (options.format == CreateOptions::Format::Auto) {
        auto ext = std::filesystem::path(path).extension();
        if (ext == ".ips") options.format = CreateOptions::Format::IPS;
        else if (ext == ".ips32") options.format = CreateOptions::Format::IPS32;
        else if (ext == ".ups") options.format = CreateOptions::Format::UPS;
        else if (ext != ".bps") return ErrorInfo{ErrorCode::InvalidArgument, "Unknown patch extension"};
    }
    auto a = open_file_reader(source);
    if (!a) return a.error();
    auto b = open_file_reader(target);
    if (!b) return b.error();
    auto a_size = a.value()->size();
    auto b_size = b.value()->size();
    if (!a_size) return a_size.error();
    if (!b_size) return b_size.error();
    auto data = create_patch({a.value()->data(), a_size.value()}, {b.value()->data(), b_size.value()}, options);
    if (!data) return data.error();
    return detail::replace_file(path, data.value());
}
} // namespace iubpatch
