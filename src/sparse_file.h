#pragma once
#include "file_output.h"
#include "formats/binary.h"

#ifdef __linux__
namespace iubpatch::detail {
struct MappedFileAccess {
    static int descriptor(const FileReader& reader);
};
using EditFile = std::function<Result<void>(int, View)>;
Result<void> stage_image(const std::string& output, const FileReader& reader, View source,
                         std::size_t size, const PatchOptions& options, const EditFile& edit);
Result<void> write_extent(int descriptor, std::size_t offset, View bytes);
}
#endif
