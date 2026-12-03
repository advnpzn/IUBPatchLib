#pragma once

#include "iubpatch/api.h"
#include "iubpatch/errors.h"
#include "iubpatch/io.h"
#include "iubpatch/options.h"
#include <cstdint>
#include <vector>
#include <memory>
#include <optional>
#include <string>

namespace iubpatch {

using Byte = std::uint8_t;
using Bytes = std::vector<Byte>;

enum class Format {
    Unknown,
    IPS,
    UPS,
    BPS,
    IPS32
};

struct IUBPATCH_API PatchMetadata {
    Format format = Format::Unknown;
    // Exact sizes when declared by the patch, including an explicit zero.
    std::optional<std::size_t> src_size;
    std::optional<std::size_t> target_size;
    // For trailerless IPS/IPS32 the output size is max(source size, minimum_target_size).
    // For a declared target size the lower bound equals that size.
    std::size_t minimum_target_size = 0;
    std::uint32_t source_checksum = 0;
    std::uint32_t target_checksum = 0;
    bool has_checksums = false;
    
    PatchMetadata() = default;
};

class IUBPATCH_API Patch {
public:
    virtual ~Patch() = default;
    
    virtual Format get_format() const noexcept = 0;
    
    virtual Result<PatchMetadata> get_metadata() const = 0;
    
    virtual Result<Bytes> apply(const Bytes& source, const PatchOptions& options = {}) const = 0;
    
    virtual Result<void> apply_to_file(
        const std::string& source_path,
        const std::string& output_path,
        const PatchOptions& options = {}
    ) const;
    
    virtual Result<void> validate() const = 0;
    
    virtual const char* format_name() const noexcept = 0;
    
    // Borrows source only for the duration of the call.
    virtual Result<Bytes> apply_view(std::span<const Byte> source, const PatchOptions& options = {}) const;

protected:
    Patch() = default;
};

IUBPATCH_API Result<std::unique_ptr<Patch>> load_patch(const std::string& patch_path);

IUBPATCH_API Result<std::unique_ptr<Patch>> load_patch(const std::string& patch_path, const PatchOptions& options);

IUBPATCH_API Result<std::unique_ptr<Patch>> load_patch_from_view(std::span<const Byte> patch_data);

IUBPATCH_API Result<std::unique_ptr<Patch>> load_patch_from_memory(const Bytes& patch_data);

IUBPATCH_API Result<Format> detect_format(const std::string& patch_path);

IUBPATCH_API Result<Format> detect_format_from_memory(const Bytes& patch_data);

IUBPATCH_API const char* format_to_string(Format format) noexcept;

} // namespace iubpatch
