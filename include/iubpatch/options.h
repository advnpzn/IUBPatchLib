#pragma once

#include "iubpatch/api.h"
#include <cstddef>
#include <string>

namespace iubpatch {

// patch options
struct IUBPATCH_API PatchOptions {
    bool verify_checksums = true;
    bool validate_src_size = true;
    // Size overrides never bypass CRCs or command bounds.
    bool allow_size_mismatch = false;
    bool use_mmap = true;
    std::size_t max_mmap_size = 0;
    std::size_t io_buffer_size = 65536; // 64KB
    bool create_backup = false;
    const char* backup_suffix = ".bak";

    std::size_t max_output_size = 0; // Zero allows any representable output size.

    PatchOptions() = default;
};

struct IUBPATCH_API CreateOptions {
    enum class Format {
        IPS,
        UPS,
        BPS,
        Auto,
        IPS32
    } format = Format::Auto;

    int optimization_level = 2;
    bool include_metadata = true;
    
    std::string metadata; // Optional BPS metadata.

    CreateOptions() = default;
};

} // namespace iubpatch
