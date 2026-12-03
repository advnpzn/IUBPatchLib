#include "iubpatch/patch.h"
#include "iubpatch/formats/ips.h"
#include "iubpatch/formats/ups.h"
#include "iubpatch/formats/bps.h"
#include "formats/binary.h"
#include <fstream>

namespace iubpatch {
namespace {
Result<Format> detect(detail::View data) {
    if (detail::starts_with(data, "PATCH")) return Format::IPS;
    if (detail::starts_with(data, "IPS32")) return Format::IPS32;
    if (detail::starts_with(data, "UPS1")) return Format::UPS;
    if (detail::starts_with(data, "BPS1")) return Format::BPS;
    return ErrorInfo{ErrorCode::InvalidPatchFormat, "Unknown patch format"};
}

template<class T>
Result<std::unique_ptr<Patch>> load_as(detail::View data) {
    auto result = T::load_view(data);
    if (!result) return result.error();
    return std::unique_ptr<Patch>(std::move(result.value()));
}
} // namespace

Result<Format> detect_format_from_memory(const Bytes& data) { return detect(data); }

Result<Format> detect_format(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return ErrorInfo{ErrorCode::FileNotFound, "Cannot open patch: " + path};
    Byte prefix[5];
    file.read(reinterpret_cast<char*>(prefix), sizeof(prefix));
    if (file.bad()) return ErrorInfo{ErrorCode::FileReadError, "Cannot read patch header"};
    return detect({prefix, static_cast<std::size_t>(file.gcount())});
}

Result<std::unique_ptr<Patch>> load_patch_from_view(detail::View data) {
    auto format = detect(data);
    if (!format) return format.error();
    switch (format.value()) {
        case Format::IPS32:
        case Format::IPS: return load_as<IPSPatch>(data);
        case Format::UPS: return load_as<UPSPatch>(data);
        case Format::BPS: return load_as<BPSPatch>(data);
        default: return ErrorInfo{ErrorCode::UnsupportedPatchVersion, "Unsupported patch format"};
    }
}

Result<std::unique_ptr<Patch>> load_patch_from_memory(const Bytes& data) {
    return load_patch_from_view(data);
}

Result<std::unique_ptr<Patch>> load_patch(const std::string& path, const PatchOptions& options) {
    auto file = open_file_reader(path, options);
    if (!file) return file.error();
    auto size = file.value()->size();
    if (!size) return size.error();
    return load_patch_from_view({file.value()->data(), size.value()});
}

Result<std::unique_ptr<Patch>> load_patch(const std::string& path) { return load_patch(path, {}); }

const char* format_to_string(Format format) noexcept {
    switch (format) {
        case Format::IPS: return "IPS";
        case Format::IPS32: return "IPS32";
        case Format::UPS: return "UPS";
        case Format::BPS: return "BPS";
        default: return "Unknown";
    }
}
} // namespace iubpatch
