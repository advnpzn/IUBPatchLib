#include "iubpatch/formats/ups.h"
#include "binary.h"
#include "../sparse_file.h"
#include <cstring>


namespace iubpatch {
using detail::View;

namespace {
template<class Visitor>
Result<void> visit_runs(View body, detail::Cursor& cursor, std::size_t limit, Visitor visit) {
    std::size_t offset = 0;
    while (cursor.remaining()) {
        std::size_t delta;
        if (!cursor.number(delta) || offset > limit || delta > limit - offset)
            return ErrorInfo{ErrorCode::InvalidPatchOffset, "Invalid UPS run offset"};
        offset += delta;
        auto data = body.subspan(cursor.position());
        const auto* end = data.empty() ? nullptr :
            static_cast<const Byte*>(std::memchr(data.data(), 0, data.size()));
        if (!end)
            return ErrorInfo{ErrorCode::CorruptedPatchData, "Unterminated UPS run"};
        const auto length = static_cast<std::size_t>(end - data.data());
        if (length > limit - offset)
            return ErrorInfo{ErrorCode::InvalidPatchOffset, "UPS run exceeds file sizes"};
        visit(offset, data.first(length));
        cursor.skip(length + 1);
        offset += length;
        if (cursor.remaining()) {
            if (offset >= limit)
                return ErrorInfo{ErrorCode::InvalidPatchOffset, "UPS run beyond end"};
            ++offset; // The terminator consumes one unchanged byte.
        }
    }
    return {};
}
}

Result<Bytes> detail::apply_ups_view(View patch, View source, const PatchOptions& options) {
    if (patch.size() < 18)
        return ErrorInfo{ErrorCode::InvalidPatchHeader, "Invalid UPS header"};
    Checksums sums(patch);
    const auto body = patch.subspan(4, patch.size() - 16);
    Cursor cursor(body);
    std::size_t source_size, size;
    if (!cursor.number(source_size) || !cursor.number(size))
        return ErrorInfo{ErrorCode::InvalidPatchFormat, "Invalid UPS sizes"};
    auto checked = check_input(source, options, source_size, sums);
    if (!checked) return checked.error();
    if (size > source.size() && size - source.size() > patch.size()) {
        auto scan = cursor;
        checked = visit_runs(body, scan, std::max(source_size, size), [](std::size_t, View) {});
        if (!checked) return checked.error();
    }
    auto out = allocate_output(size, options, source);
    if (!out) return out;

    // Keep algebraic verification bounded even when a tiny mask contains many short runs.
    bool sparse = options.verify_checksums && source_size == size && source.size() == size &&
                  size >= 65536 && cursor.remaining() <= size / 32;
    unsigned changes = 0;
    auto crc = sums.source;
    auto* target = out.value().data();
    checked = visit_runs(body, cursor, std::max(source_size, size), [&](std::size_t at, View data) {
        if (at >= size) return;
        const auto count = std::min(data.size(), size - at);
        for (std::size_t i = 0; i < count; ++i) target[at+i] ^= data[i];
        if (sparse) {
            if (++changes > 128) sparse = false;
            else crc ^= shift_crc(update_crc(0, data), size - at - count);
        }
    });
    if (!checked) return checked.error();
    if (options.verify_checksums && (sparse ? crc : checksum(out.value())) != sums.target)
        return ErrorInfo{ErrorCode::ChecksumMismatch, "Target CRC32 mismatch"};
    return out;
}

class UPSPatch::Impl {
public:
    struct Run { std::size_t offset, start, length; };
    std::vector<Run> runs;
    std::size_t src_size = 0, target_size = 0;
    Bytes differences;
    detail::Checksums sums;
    explicit Impl(View bytes) : sums(bytes) {}

    bool sparse() const {
        return target_size == src_size && target_size >= 65536 &&
               runs.size() <= 128 && differences.size() <= target_size / 32;
    }
    Result<void> check_sparse_target() const {
        auto crc = sums.source;
        for (const auto& run : runs) {
            const auto diff = View(differences).subspan(run.start, run.length);
            crc ^= detail::shift_crc(detail::update_crc(0, diff), target_size - run.offset - run.length);
        }
        if (crc != sums.target) return ErrorInfo{ErrorCode::ChecksumMismatch, "Target CRC32 mismatch"};
        return {};
    }
    Result<void> parse(View bytes) {
        auto body = bytes.subspan(4, bytes.size() - 16);
        detail::Cursor cursor(body);
        if (!cursor.number(src_size) || !cursor.number(target_size))
            return ErrorInfo{ErrorCode::InvalidPatchFormat, "Invalid UPS sizes"};
        return visit_runs(body, cursor, std::max(src_size, target_size), [&](std::size_t at, View data) {
            runs.push_back({at, differences.size(), data.size()});
            differences.insert(differences.end(), data.begin(), data.end());
        });
    }
};

UPSPatch::UPSPatch(View bytes) : impl_(std::make_unique<Impl>(bytes)) {}
UPSPatch::~UPSPatch() = default;

Result<std::unique_ptr<UPSPatch>> UPSPatch::load(const Bytes& data) {
    return load_view(data);
}

Result<std::unique_ptr<UPSPatch>> UPSPatch::load_view(View data) try {
    if (!detail::starts_with(data, "UPS1") || data.size() < 18)
        return ErrorInfo{ErrorCode::InvalidPatchHeader, "Invalid UPS header"};
    auto patch = std::unique_ptr<UPSPatch>(new UPSPatch(data));
    auto parsed = patch->impl_->parse(data);
    if (!parsed) return parsed.error();
    return patch;
} catch (const std::bad_alloc&) {
    return ErrorInfo{ErrorCode::OutOfMemory, "Cannot allocate patch records"};
} catch (const std::length_error&) {
    return ErrorInfo{ErrorCode::PatchTooLarge, "Too many patch records"};
}

Result<std::unique_ptr<UPSPatch>> UPSPatch::load_from_file(const std::string& path) {
    auto data = read_file(path);
    if (!data) return data.error();
    return load(data.value());
}

Result<PatchMetadata> UPSPatch::get_metadata() const {
    PatchMetadata result;
    result.format = Format::UPS;
    result.src_size = impl_->src_size;
    result.target_size = impl_->target_size;
    result.minimum_target_size = impl_->target_size;
    result.has_checksums = true;
    result.source_checksum = impl_->sums.source;
    result.target_checksum = impl_->sums.target;
    return result;
}

Result<Bytes> UPSPatch::apply(const Bytes& source, const PatchOptions& options) const {
    return apply_view(source, options);
}

Result<Bytes> UPSPatch::apply_view(View source, const PatchOptions& options) const {
    auto checked = detail::check_input(source, options, impl_->src_size, impl_->sums);
    if (!checked) return checked.error();
    auto result = detail::allocate_output(impl_->target_size, options, source);
    if (!result) return result;
    auto& output = result.value();
    for (const auto& run : impl_->runs) {
        if (run.offset >= output.size()) break; // UPS also records changes in a truncated tail.
        const auto count = std::min(run.length, output.size() - run.offset);
        for (std::size_t i = 0; i < count; ++i)
            output[run.offset + i] ^= impl_->differences[run.start + i];
    }
    if (options.verify_checksums) {
        auto valid = (source.size() == impl_->src_size && impl_->sparse()) ?
            impl_->check_sparse_target() : detail::check_target(output, impl_->sums);
        if (!valid) return valid.error();
    }
    return result;
}

Result<void> UPSPatch::apply_to_file(const std::string& source, const std::string& output,
                                     const PatchOptions& options) const {
#ifdef __linux__
    if (!options.create_backup && options.validate_src_size && !options.allow_size_mismatch &&
        impl_->sparse()) {
        auto reader = open_file_reader(source, options);
        if (!reader) return reader.error();
        auto size = reader.value()->size();
        if (!size) return size.error();
        View input(reader.value()->data(), size.value());
        auto valid = detail::check_input(input, options, impl_->src_size, impl_->sums);
        if (!valid) return valid;
        if (options.verify_checksums) {
            valid = impl_->check_sparse_target();
            if (!valid) return valid;
        }
        const auto target = impl_->target_size;
        return detail::stage_image(output, *reader.value(), input, target, options,
            [&](int fd, View source_bytes) -> Result<void> {
                std::array<Byte, 4096> buffer;
                for (const auto& run : impl_->runs) {
                    for (std::size_t i = 0; i < run.length; i += buffer.size()) {
                        const auto count = std::min(buffer.size(), run.length - i);
                        for (std::size_t j = 0; j < count; ++j)
                            buffer[j] = source_bytes[run.offset+i+j] ^ impl_->differences[run.start+i+j];
                        auto written = detail::write_extent(fd, run.offset+i, View(buffer).first(count));
                        if (!written) return written;
                    }
                }
                return {};
            });
    }
#endif
    return Patch::apply_to_file(source, output, options);
}

Result<void> UPSPatch::validate() const { return impl_->sums.validate(); }
Result<void> UPSPatch::verify_checksums(const Bytes& source, const Bytes& target) const {
    return detail::verify_checksums(source, target, impl_->src_size, impl_->target_size, impl_->sums);
}

bool is_ups_format(const Bytes& data) {
    return data.size() >= 4 && std::memcmp(data.data(), "UPS1", 4) == 0;
}
} // namespace iubpatch
