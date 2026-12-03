#include "iubpatch/formats/ips.h"
#include "binary.h"
#include "../sparse_file.h"
#include <cstring>
#include <optional>

namespace iubpatch {
using detail::View;

namespace {
template<class Visitor>
Result<void> visit_records(View bytes, bool wide, std::size_t& extent,
                           std::optional<std::size_t>& final_size, Visitor visit) {
    const unsigned width = wide ? 4 : 3;
    const std::size_t marker = wide ? 0x45454f46 : 0x454f46;
    std::size_t pos = 5;
    auto address = [&] {
        std::size_t value = (std::size_t(bytes[pos]) << 16) | (std::size_t(bytes[pos+1]) << 8) | bytes[pos+2];
        pos += 3;
        if (wide) value = (value << 8) | bytes[pos++];
        return value;
    };
    auto length = [&] {
        const std::size_t value = (unsigned(bytes[pos]) << 8) | bytes[pos+1];
        pos += 2;
        return value;
    };
    while (bytes.size() - pos >= width) {
        const auto offset = address();
        if (offset == marker) {
            if (bytes.size() - pos == width) final_size = address();
            if (pos != bytes.size())
                return ErrorInfo{ErrorCode::CorruptedPatchData, "Invalid IPS size trailer"};
            return {};
        }
        if (bytes.size() - pos < 2)
            return ErrorInfo{ErrorCode::CorruptedPatchData, "Missing IPS record length"};
        auto count = length();
        View literal;
        Byte fill = 0;
        if (!count) {
            if (bytes.size() - pos < 3)
                return ErrorInfo{ErrorCode::CorruptedPatchData, "Truncated IPS fill"};
            count = length();
            fill = bytes[pos++];
        } else {
            if (count > bytes.size() - pos)
                return ErrorInfo{ErrorCode::CorruptedPatchData, "Truncated IPS literal"};
            literal = bytes.subspan(pos, count);
            pos += count;
        }
        if (count > SIZE_MAX - offset)
            return ErrorInfo{ErrorCode::InvalidPatchOffset, "IPS record exceeds address space"};
        extent = std::max(extent, offset + count);
        visit(offset, count, literal, fill);
    }
    return ErrorInfo{ErrorCode::CorruptedPatchData, "Missing IPS end marker"};
}
}

Result<Bytes> detail::apply_ips_view(View patch, View source, const PatchOptions& options) {
    const bool wide = starts_with(patch, "IPS32");
    const std::string_view marker = wide ? "EEOF" : "EOF";
    const auto width = marker.size();
    const bool ends_in_marker = patch.size() >= 5+width && starts_with(patch.last(width), marker);
    const bool has_trailer = patch.size() >= 5+2*width && starts_with(patch.last(2*width), marker);
    std::optional<std::size_t> final_size;
    std::size_t extent = 0;
    if (ends_in_marker == has_trailer) {
        // An IPS size may itself spell EOF. Resolve ambiguous trailers by parsing record boundaries.
        auto valid = visit_records(patch, wide, extent, final_size, [](auto...) {});
        if (!valid) return valid.error();
    } else if (has_trailer) {
        std::size_t n = 0;
        for (Byte byte : patch.last(width)) n = (n << 8) | byte;
        final_size = n;
        if (n > source.size()) {
            // Validate before a size trailer can allocate more memory than the input.
            auto valid = visit_records(patch, wide, extent, final_size, [](auto...) {});
            if (!valid) return valid.error();
        }
    }

    const auto predicted = final_size.value_or(std::max(extent, source.size()));
    auto out = allocate_output(predicted, options, source);
    if (!out) return out;
    auto write = [&](std::size_t at, std::size_t length, View literal, Byte fill) {
        auto& data = out.value();
        if (at >= data.size()) return;
        length = std::min(length, data.size() - at);
        if (literal.empty()) std::memset(data.data() + at, fill, length);
        else std::memcpy(data.data() + at, literal.data(), length);
    };
    auto checked = visit_records(patch, wide, extent, final_size, write);
    if (!checked) return checked.error();
    if (!final_size && extent > predicted) {
        // Trailerless growth becomes known at EOF. Replay edits after extending with zeros.
        if (extent > out.value().max_size() || (options.max_output_size && extent > options.max_output_size))
            return ErrorInfo{ErrorCode::PatchTooLarge, "Target exceeds output size limit"};
        try {
            out.value().resize(extent);
        } catch (const std::bad_alloc&) {
            return ErrorInfo{ErrorCode::OutOfMemory, "Cannot allocate target"};
        }
        checked = visit_records(patch, wide, extent, final_size, write);
        if (!checked) return checked.error();
    }
    return out;
}

class IPSPatch::Impl {
public:
    struct Record {
        std::size_t offset, length;
        std::size_t literal;
        Byte fill = 0;
    };
    static constexpr auto fill_record = SIZE_MAX;
    Bytes literals;
    std::vector<Record> records;
    bool wide = false;
    std::optional<std::size_t> final_size;
    std::size_t extent = 0;

    Result<void> parse(View bytes) {
        wide = detail::starts_with(bytes, "IPS32");
        return visit_records(bytes, wide, extent, final_size,
            [&](std::size_t pos, std::size_t count, View literal, Byte fill) {
                auto index = fill_record;
                if (!literal.empty()) {
                    index = literals.size();
                    literals.insert(literals.end(), literal.begin(), literal.end());
                }
                records.push_back({pos, count, index, fill});
            });
    }
};

IPSPatch::IPSPatch() : impl_(std::make_unique<Impl>()) {}
IPSPatch::~IPSPatch() = default;

Result<std::unique_ptr<IPSPatch>> IPSPatch::load(const Bytes& data) {
    return load_view(data);
}

Result<std::unique_ptr<IPSPatch>> IPSPatch::load_view(View data) try {
    if (!detail::starts_with(data, "PATCH") && !detail::starts_with(data, "IPS32"))
        return ErrorInfo{ErrorCode::InvalidPatchHeader, "Invalid IPS header"};
    auto patch = std::unique_ptr<IPSPatch>(new IPSPatch());
    auto parsed = patch->impl_->parse(data);
    if (!parsed) return parsed.error();
    return patch;
} catch (const std::bad_alloc&) {
    return ErrorInfo{ErrorCode::OutOfMemory, "Cannot allocate patch records"};
} catch (const std::length_error&) {
    return ErrorInfo{ErrorCode::PatchTooLarge, "Too many patch records"};
}

Result<std::unique_ptr<IPSPatch>> IPSPatch::load_from_file(const std::string& path) {
    auto data = read_file(path);
    if (!data) return data.error();
    return load(data.value());
}

Result<PatchMetadata> IPSPatch::get_metadata() const {
    PatchMetadata info;
    info.format = get_format();
    info.target_size = impl_->final_size;
    info.minimum_target_size = impl_->final_size.value_or(impl_->extent);
    return info;
}

Result<Bytes> IPSPatch::apply(const Bytes& source, const PatchOptions& options) const {
    return apply_view(source, options);
}

Result<Bytes> IPSPatch::apply_view(View source, const PatchOptions& options) const {
    auto size = impl_->final_size.value_or(std::max(source.size(), impl_->extent));
    auto result = detail::allocate_output(size, options, source);
    if (!result) return result;
    auto& output = result.value();
    for (const auto& rec : impl_->records) {
        if (rec.offset >= size) continue;
        auto count = std::min(rec.length, size - rec.offset);
        if (rec.literal == Impl::fill_record)
            std::fill_n(output.begin() + rec.offset, count, rec.fill);
        else
            std::copy_n(impl_->literals.begin() + rec.literal, count, output.begin() + rec.offset);
    }
    return result;
}

Result<void> IPSPatch::apply_to_file(const std::string& source, const std::string& output,
                                     const PatchOptions& options) const {
#ifdef __linux__
    if (!options.create_backup && impl_->records.size() <= 128) {
        auto reader = open_file_reader(source, options);
        if (!reader) return reader.error();
        auto size = reader.value()->size();
        if (!size) return size.error();
        View input(reader.value()->data(), size.value());
        const auto target = impl_->final_size.value_or(std::max(input.size(), impl_->extent));
        return detail::stage_image(output, *reader.value(), input, target, options,
            [&](int fd, View) -> Result<void> {
                std::array<Byte, 4096> fill;
                for (const auto& rec : impl_->records) {
                    if (rec.offset >= target) continue;
                    auto count = std::min(rec.length, target - rec.offset);
                    if (rec.literal != Impl::fill_record) {
                        auto written = detail::write_extent(fd, rec.offset, View(impl_->literals).subspan(rec.literal, count));
                        if (!written) return written;
                    } else {
                        fill.fill(rec.fill);
                        for (std::size_t i = 0; i < count; i += fill.size()) {
                            auto written = detail::write_extent(fd, rec.offset + i, View(fill).first(std::min(fill.size(), count - i)));
                            if (!written) return written;
                        }
                    }
                }
                return {};
            });
    }
#endif
    return Patch::apply_to_file(source, output, options);
}

Result<void> IPSPatch::validate() const { return {}; } // load() validates the entire stream.
bool IPSPatch::is_ips32() const noexcept { return impl_->wide; }
bool is_ips_format(const Bytes& data) {
    return data.size() >= 5 && (std::memcmp(data.data(), "PATCH", 5) == 0 ||
                                std::memcmp(data.data(), "IPS32", 5) == 0);
}
} // namespace iubpatch
