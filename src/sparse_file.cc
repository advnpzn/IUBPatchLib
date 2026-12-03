#include "sparse_file.h"
#ifdef __linux__
#include <cerrno>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace iubpatch::detail {
Result<void> write_extent(int fd, std::size_t offset, View bytes) {
    while (!bytes.empty()) {
        const auto n = pwrite(fd, bytes.data(), std::min<std::size_t>(bytes.size(), 1U << 20), offset);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return ErrorInfo{ErrorCode::FileWriteError, "Failed to write output extent"};
        bytes = bytes.subspan(n);
        offset += n;
    }
    return {};
}

Result<void> stage_image(const std::string& output, const FileReader& reader, View source,
                         std::size_t size, const PatchOptions& options, const EditFile& edit) {
    if (size > Bytes{}.max_size() || size > std::uintmax_t(std::numeric_limits<off_t>::max()) ||
        (options.max_output_size && size > options.max_output_size))
        return ErrorInfo{ErrorCode::PatchTooLarge, "Target exceeds output size limit"};
    return write_temporary(output, [&](std::FILE* stream) -> Result<void> {
        const auto fd = fileno(stream);
        const auto in = MappedFileAccess::descriptor(reader);
        if (in < 0 || ioctl(fd, FICLONE, in) < 0) {
            const auto prefix = source.first(std::min(source.size(), size));
            std::int64_t pos = 0;
#ifdef SYS_copy_file_range
            while (in >= 0 && std::size_t(pos) < prefix.size()) {
                std::int64_t out = pos;
                const auto copied = syscall(SYS_copy_file_range, in, &pos, fd, &out, prefix.size() - static_cast<std::size_t>(pos), 0);
                if (copied < 0 && errno == EINTR) continue;
                if (copied <= 0) break;
            }
#endif
            auto written = write_extent(fd, pos, prefix.subspan(pos));
            if (!written) return written;
        }
        if (ftruncate(fd, size) != 0)
            return ErrorInfo{ErrorCode::FileWriteError, "Failed to size output"};
        return edit(fd, source);
    });
}
}
#endif

#ifdef __linux__
#include <sys/mman.h>
#endif
namespace iubpatch::detail {
void advise_large_output(Bytes& output, std::size_t size) {
#if defined(__linux__) && defined(MADV_HUGEPAGE)
    // Limit the hint to fully owned interior pages. The allocator owns both boundary pages.
    if (size >= (8U << 20)) {
        const auto page = static_cast<std::uintptr_t>(sysconf(_SC_PAGESIZE));
        if (!page || (page & (page - 1))) return;
        const auto base = reinterpret_cast<std::uintptr_t>(output.data());
        const auto first = (base + page - 1) & ~(page - 1);
        const auto last = (base + size) & ~(page - 1);
        if (last > first) madvise(reinterpret_cast<void*>(first), last - first, MADV_HUGEPAGE);
    }
#else
    (void)output;
    (void)size;
#endif
}
}
