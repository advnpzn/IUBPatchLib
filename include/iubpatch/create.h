#pragma once
#include "iubpatch/patch.h"

namespace iubpatch {

IUBPATCH_API Result<Bytes> create_patch(std::span<const Byte> source, std::span<const Byte> target,
                                        const CreateOptions& options = {});
IUBPATCH_API Result<void> create_patch_file(const std::string& source, const std::string& target,
                                            const std::string& patch, const CreateOptions& options = {});
} // namespace iubpatch
