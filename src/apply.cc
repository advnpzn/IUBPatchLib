#include "iubpatch/apply.h"
#include "file_output.h"
#include "formats/binary.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace iubpatch {
namespace fs = std::filesystem;

namespace {
Result<Bytes> apply_source(const Patch& patch, const std::string& path, const PatchOptions& options,
                           const std::string* backup = nullptr) {
    auto reader = open_file_reader(path, options);
    if (!reader) return reader.error();
    auto size = reader.value()->size();
    if (!size) return size.error();
    const std::span<const Byte> source(reader.value()->data(), size.value());
    auto output = patch.apply_view(source, options);
    if (output && backup) {
        auto saved = detail::replace_file(*backup, source);
        if (!saved) return saved.error();
    }
    return output;
}

Result<Bytes> reconstruct_target(const std::string& patch_path, const std::string& source,
                                 const PatchOptions& options) {
    auto patch = load_patch(patch_path, options);
    if (!patch) return patch.error();
    return apply_source(*patch.value(), source, options);
}

Result<std::string> backup_name(const std::string& file, const PatchOptions& options) {
    if (!options.create_backup || !options.backup_suffix || !*options.backup_suffix)
        return ErrorInfo{ErrorCode::InvalidArgument, "A nonempty backup suffix is required"};
    std::string name = file + options.backup_suffix;
    std::error_code ec;
    if (fs::is_symlink(fs::symlink_status(name, ec)))
        return ErrorInfo{ErrorCode::InvalidArgument, "Backup path is a symlink"};
    if (detail::same_file(name, file))
        return ErrorInfo{ErrorCode::InvalidArgument, "Backup would overwrite the source"};
    return name;
}
} // namespace

Result<std::string> create_backup(const std::string& path, const PatchOptions& options) {
    auto name = backup_name(path, options);
    if (!name) return name.error();
    auto source = open_file_reader(path, options);
    if (!source) return source.error();
    auto size = source.value()->size();
    if (!size) return size.error();
    auto saved = detail::replace_file(name.value(), {source.value()->data(), size.value()});
    if (!saved) return saved.error();
    return name;
}

Result<void> verify_output(const std::string& path, detail::View expected) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec))
        return ErrorInfo{ErrorCode::FileReadError, "Cannot verify output: " + path};
    std::ifstream file(path, std::ios::binary);
    if (!file) return ErrorInfo{ErrorCode::FileReadError, "Cannot open output: " + path};

    std::array<Byte, 65536> buffer;
    while (!expected.empty()) {
        const auto count = std::min(buffer.size(), expected.size());
        if (!file.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(count))) {
            if (file.eof() && !file.bad())
                return ErrorInfo{ErrorCode::OutputMismatch, "Output shorter than expected", path};
            return ErrorInfo{ErrorCode::FileReadError, "Cannot read output: " + path};
        }
        if (std::memcmp(buffer.data(), expected.data(), count) != 0)
            return ErrorInfo{ErrorCode::OutputMismatch, "Output bytes differ", path};
        expected = expected.subspan(count);
    }
    if (file.peek() != std::ifstream::traits_type::eof())
        return ErrorInfo{ErrorCode::OutputMismatch, "Output longer than expected", path};
    if (file.bad() || !file.eof())
        return ErrorInfo{ErrorCode::FileReadError, "Cannot read output: " + path};
    return {};
}

Result<void> verify_output(const std::string& patch, const std::string& source,
                           const std::string& output, const PatchOptions& options) {
    auto expected = reconstruct_target(patch, source, options);
    if (!expected) return expected.error();
    return verify_output(output, expected.value());
}

Result<Bytes> Patch::apply_view(std::span<const Byte> source, const PatchOptions& options) const {
    return apply(Bytes(source.begin(), source.end()), options);
}

Result<void> Patch::apply_to_file(const std::string& source, const std::string& output,
                                  const PatchOptions& options) const {
    std::string backup;
    if (options.create_backup) {
        auto name = backup_name(source, options);
        if (!name) return name.error();
        if (detail::same_file(name.value(), output))
            return ErrorInfo{ErrorCode::InvalidArgument, "Backup and output paths coincide"};
        backup = std::move(name.value());
    }
    auto data = apply_source(*this, source, options, backup.empty() ? nullptr : &backup);
    if (!data) return data.error();
    return detail::replace_file(output, data.value());
}

Result<Bytes> apply_patch(detail::View patch, detail::View source, const PatchOptions& options) {
    if (detail::starts_with(patch, "PATCH") || detail::starts_with(patch, "IPS32"))
        return detail::apply_ips_view(patch, source, options);
    if (detail::starts_with(patch, "UPS1")) return detail::apply_ups_view(patch, source, options);
    auto parsed = load_patch_from_view(patch);
    if (!parsed) return parsed.error();
    return parsed.value()->apply_view(source, options);
}

Result<void> apply_patch(const std::string& patch_path, const std::string& source,
                         const std::string& output, const PatchOptions& options) {
    if (options.create_backup) {
        auto name = backup_name(source, options);
        if (!name) return name.error();
        if (detail::same_file(name.value(), patch_path))
            return ErrorInfo{ErrorCode::InvalidArgument, "Backup would overwrite the patch"};
    }
    auto patch = load_patch(patch_path, options);
    if (!patch) return patch.error();
    return patch.value()->apply_to_file(source, output, options);
}

Result<void> apply_patch_inplace(const std::string& patch, const std::string& file,
                                 const PatchOptions& options) {
    return apply_patch(patch, file, file, options);
}

Result<void> validate_patch(const std::string& patch_path, const std::string& source,
                            const PatchOptions& options) {
    auto data = reconstruct_target(patch_path, source, options);
    if (!data) return data.error();
    return {};
}

Result<PatchMetadata> get_patch_info(const std::string& path) {
    auto patch = load_patch(path);
    if (!patch) return patch.error();
    return patch.value()->get_metadata();
}
} // namespace iubpatch
