#include "iubpatch/formats/bps.h"
#include "binary.h"
#include "../sparse_file.h"
#include <cstring>


namespace iubpatch {
using detail::View;

class BPSPatch::Impl {
public:
    enum Action { SourceRead, TargetRead, SourceCopy, TargetCopy };
    struct Command { Action action; std::size_t length, from; };

    std::size_t src_size = 0, target_size = 0;
    std::string metadata;
    std::vector<Command> commands;
    Bytes literals;
    bool sparse = true;
    detail::Checksums sums;
    explicit Impl(View bytes) : sums(bytes) {}

    Result<void> parse(View bytes) {
        auto body = bytes.subspan(4, bytes.size() - 16);
        detail::Cursor cursor(body);
        std::size_t metadata_size;
        if (!cursor.number(src_size) || !cursor.number(target_size) || !cursor.number(metadata_size) ||
            metadata_size > cursor.remaining())
            return ErrorInfo{ErrorCode::InvalidPatchFormat, "Invalid BPS header lengths"};
        metadata.assign(reinterpret_cast<const char*>(body.data() + cursor.position()), metadata_size);
        cursor.skip(metadata_size);

        std::size_t out = 0, source_relative = 0, target_relative = 0;
        while (cursor.remaining()) {
            std::size_t encoded;
            if (!cursor.number(encoded))
                return ErrorInfo{ErrorCode::CorruptedPatchData, "Invalid BPS command"};
            Command cmd{static_cast<Action>(encoded & 3), (encoded >> 2) + 1, out};
            if (cmd.length > target_size - out)
                return ErrorInfo{ErrorCode::InvalidPatchOffset, "BPS command exceeds target"};
            if (cmd.action == TargetRead) {
                auto start = cursor.position();
                if (!cursor.skip(cmd.length))
                    return ErrorInfo{ErrorCode::CorruptedPatchData, "Truncated BPS literal"};
                cmd.from = literals.size();
                auto data = body.subspan(start, cmd.length);
                literals.insert(literals.end(), data.begin(), data.end());
            } else if (cmd.action == SourceCopy || cmd.action == TargetCopy) {
                if (!cursor.number(encoded))
                    return ErrorInfo{ErrorCode::CorruptedPatchData, "Missing BPS copy offset"};
                auto& relative = cmd.action == SourceCopy ? source_relative : target_relative;
                const auto distance = encoded >> 1;
                if (encoded & 1) {
                    if (distance > relative)
                        return ErrorInfo{ErrorCode::InvalidPatchOffset, "Negative BPS offset"};
                    cmd.from = relative - distance;
                } else {
                    if (distance > SIZE_MAX - relative)
                        return ErrorInfo{ErrorCode::InvalidPatchOffset, "BPS offset overflow"};
                    cmd.from = relative + distance;
                }
                if (cmd.action == TargetCopy && cmd.from >= out)
                    return ErrorInfo{ErrorCode::InvalidPatchOffset, "BPS copy precedes available output"};
                if (cmd.length > SIZE_MAX - cmd.from)
                    return ErrorInfo{ErrorCode::InvalidPatchOffset, "BPS copy end overflow"};
                relative = cmd.from + cmd.length;
            }
            if ((cmd.action == SourceRead || cmd.action == SourceCopy) &&
                (cmd.from > src_size || cmd.length > src_size - cmd.from))
                return ErrorInfo{ErrorCode::InvalidPatchOffset, "BPS copy exceeds source"};
            if (cmd.action == SourceCopy) cmd.action = SourceRead;
            if (cmd.action == TargetCopy || (cmd.action == SourceRead && cmd.from != out))
                sparse = false;
            if (!commands.empty() && commands.back().action == cmd.action &&
                cmd.action != TargetCopy && commands.back().from + commands.back().length == cmd.from)
                commands.back().length += cmd.length;
            else
                commands.push_back(cmd);
            out += cmd.length;
        }
        sparse = sparse && src_size == target_size && target_size >= 65536 &&
                 commands.size() <= 256 && literals.size() <= target_size / 32;
        if (out != target_size)
            return ErrorInfo{ErrorCode::InvalidPatchFormat, "BPS commands do not fill target"};
        return {};
    }
};

BPSPatch::BPSPatch(View bytes) : impl_(std::make_unique<Impl>(bytes)) {}
BPSPatch::~BPSPatch() = default;

Result<std::unique_ptr<BPSPatch>> BPSPatch::load(const Bytes& data) {
    return load_view(data);
}

Result<std::unique_ptr<BPSPatch>> BPSPatch::load_view(View data) try {
    if (!detail::starts_with(data, "BPS1") || data.size() < 19)
        return ErrorInfo{ErrorCode::InvalidPatchHeader, "Invalid BPS header"};
    auto patch = std::unique_ptr<BPSPatch>(new BPSPatch(data));
    auto result = patch->impl_->parse(data);
    if (!result) return result.error();
    return patch;
} catch (const std::bad_alloc&) {
    return ErrorInfo{ErrorCode::OutOfMemory, "Cannot allocate patch records"};
} catch (const std::length_error&) {
    return ErrorInfo{ErrorCode::PatchTooLarge, "Too many patch records"};
}

Result<std::unique_ptr<BPSPatch>> BPSPatch::load_from_file(const std::string& path) {
    auto data = read_file(path);
    if (!data) return data.error();
    return load(data.value());
}

Result<PatchMetadata> BPSPatch::get_metadata() const {
    PatchMetadata result;
    result.format = Format::BPS;
    result.src_size = impl_->src_size;
    result.target_size = impl_->target_size;
    result.minimum_target_size = impl_->target_size;
    result.has_checksums = true;
    result.source_checksum = impl_->sums.source;
    result.target_checksum = impl_->sums.target;
    return result;
}

Result<Bytes> BPSPatch::apply(const Bytes& source, const PatchOptions& options) const {
    return apply_view(source, options);
}

Result<Bytes> BPSPatch::apply_view(View source, const PatchOptions& options) const {
    auto checked = detail::check_input(source, options, impl_->src_size, impl_->sums);
    if (!checked) return checked.error();
    const auto size = impl_->target_size;
    Bytes output;
    if (size > output.max_size() || (options.max_output_size && size > options.max_output_size))
        return ErrorInfo{ErrorCode::PatchTooLarge, "Target exceeds output size limit"};
    try {
        output.reserve(size);
        detail::advise_large_output(output, size);
    } catch (const std::bad_alloc&) {
        return ErrorInfo{ErrorCode::OutOfMemory, "Cannot allocate target"};
    }
    std::size_t hashed = 0;
    std::uint32_t state = ~0u;
    for (const auto& cmd : impl_->commands) {
        if (cmd.action == Impl::TargetCopy) {
            const auto pos = output.size();
            output.resize(pos + cmd.length);
            auto* dst = output.data() + pos;
            std::size_t copied = std::min(pos - cmd.from, cmd.length);
            std::memcpy(dst, output.data() + cmd.from, copied);
            while (copied < cmd.length) {
                const auto chunk = std::min(copied, cmd.length - copied);
                std::memcpy(dst + copied, dst, chunk);
                copied += chunk;
            }
        } else {
            const View input = cmd.action == Impl::TargetRead ? View(impl_->literals) : source;
            if (cmd.from > input.size() || cmd.length > input.size() - cmd.from)
                return ErrorInfo{ErrorCode::SourceSizeMismatch, "BPS command exceeds actual source"};
            const auto bytes = input.subspan(cmd.from, cmd.length);
            output.insert(output.end(), bytes.begin(), bytes.end());
        }
        if (options.verify_checksums && output.size() - hashed >= 65536) {
            state = detail::update_crc(state, View(output).subspan(hashed));
            hashed = output.size();
        }
    }
    if (options.verify_checksums &&
        ~detail::update_crc(state, View(output).subspan(hashed)) != impl_->sums.target)
        return ErrorInfo{ErrorCode::ChecksumMismatch, "Target CRC32 mismatch"};
    return output;
}

Result<void> BPSPatch::apply_to_file(const std::string& source, const std::string& output,
                                     const PatchOptions& options) const {
#ifdef __linux__
    if (!options.create_backup && options.validate_src_size && !options.allow_size_mismatch &&
        impl_->sparse) {
        auto reader = open_file_reader(source, options);
        if (!reader) return reader.error();
        auto size = reader.value()->size();
        if (!size) return size.error();
        View input(reader.value()->data(), size.value());
        auto valid = detail::check_input(input, options, impl_->src_size, impl_->sums);
        if (!valid) return valid;
        const auto target = impl_->target_size;
        return detail::stage_image(output, *reader.value(), input, target, options,
            [&](int fd, View source_bytes) -> Result<void> {
                std::size_t pos = 0;
                auto crc = impl_->sums.source;
                std::array<Byte, 4096> diff;
                for (const auto& cmd : impl_->commands) {
                    if (cmd.action == Impl::TargetRead) {
                        auto bytes = View(impl_->literals).subspan(cmd.from, cmd.length);
                        if (options.verify_checksums) {
                            std::uint32_t state = 0;
                            for (std::size_t i = 0; i < bytes.size(); i += diff.size()) {
                                auto count = std::min(diff.size(), bytes.size() - i);
                                for (std::size_t j = 0; j < count; ++j)
                                    diff[j] = source_bytes[pos+i+j] ^ bytes[i+j];
                                state = detail::update_crc(state, View(diff).first(count));
                            }
                            crc ^= detail::shift_crc(state, target-pos-cmd.length);
                        }
                        auto written = detail::write_extent(fd, pos, bytes);
                        if (!written) return written;
                    }
                    pos += cmd.length;
                }
                if (options.verify_checksums && crc != impl_->sums.target)
                    return ErrorInfo{ErrorCode::ChecksumMismatch, "Target CRC32 mismatch"};
                return {};
            });
    }
#endif
    return Patch::apply_to_file(source, output, options);
}

Result<void> BPSPatch::validate() const { return impl_->sums.validate(); }
Result<std::string> BPSPatch::get_metadata_string() const { return impl_->metadata; }

Result<void> BPSPatch::verify_checksums(const Bytes& source, const Bytes& target) const {
    return detail::verify_checksums(source, target, impl_->src_size, impl_->target_size, impl_->sums);
}

bool is_bps_format(const Bytes& data) {
    return data.size() >= 4 && std::memcmp(data.data(), "BPS1", 4) == 0;
}

} // namespace iubpatch
