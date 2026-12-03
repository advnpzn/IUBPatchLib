#pragma once

#include "iubpatch/api.h"
#include "iubpatch/errors.h"
#include "iubpatch/options.h"
#include "iubpatch/patch.h"
#include <string>

namespace iubpatch {

// Borrows both inputs for this call and returns an independent target.
IUBPATCH_API Result<Bytes> apply_patch(std::span<const Byte> patch, std::span<const Byte> source,
                                      const PatchOptions& options = {});

IUBPATCH_API Result<void> apply_patch(
    const std::string& patch_path,
    const std::string& source_path,
    const std::string& output_path,
    const PatchOptions& options = {}
);

IUBPATCH_API Result<void> apply_patch_inplace(
    const std::string& patch_path,
    const std::string& file_path,
    const PatchOptions& options = {}
);

IUBPATCH_API Result<void> validate_patch(
    const std::string& patch_path,
    const std::string& source_path,
    const PatchOptions& options = {}
);

IUBPATCH_API Result<PatchMetadata> get_patch_info(const std::string& patch_path);

IUBPATCH_API Result<std::string> create_backup(const std::string& file_path, const PatchOptions& options);

// Compare an existing output file with its expected bytes, including its exact length.
IUBPATCH_API Result<void> verify_output(const std::string& output_path, std::span<const Byte> expected);

// Reconstruct the expected bytes from the original source, then compare the existing output.
// Verification is read-only, including when create_backup is set.
IUBPATCH_API Result<void> verify_output(const std::string& patch_path, const std::string& source_path,
                                        const std::string& output_path, const PatchOptions& options = {});

} // namespace iubpatch
