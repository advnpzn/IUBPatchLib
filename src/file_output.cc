#include "file_output.h"
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif

namespace iubpatch::detail {
namespace fs = std::filesystem;

bool same_file(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::equivalent(a, b, ec)) return true;
    const auto absolute_a = fs::absolute(a, ec);
    if (ec) return false;
    const auto absolute_b = fs::absolute(b, ec);
    if (ec) return false;
    auto first = fs::weakly_canonical(absolute_a, ec);
    if (ec) return false;
    auto second = fs::weakly_canonical(absolute_b, ec);
    return !ec && first == second;
}

namespace {
struct TemporaryFile {
    fs::path path;
    std::FILE* stream = nullptr;
    bool owns_path = false;

    ~TemporaryFile() {
        if (stream) std::fclose(stream);
        if (owns_path) {
            std::error_code ignored;
            fs::remove(path, ignored);
        }
    }

    Result<void> open(const fs::path& directory) {
        static std::atomic<unsigned long long> serial{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int attempt = 0; attempt < 128; ++attempt) {
            path = directory / (".iubpatch-" + std::to_string(stamp) + "-" +
                                std::to_string(serial.fetch_add(1, std::memory_order_relaxed)));
#ifdef _WIN32
            int fd = _wopen(path.c_str(), _O_BINARY | _O_WRONLY | _O_CREAT | _O_EXCL | _O_NOINHERIT,
                            _S_IREAD | _S_IWRITE);
#else
            int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
#endif
            if (fd < 0) {
                if (errno == EEXIST) continue;
                break;
            }
            owns_path = true;
#ifdef _WIN32
            stream = _fdopen(fd, "wb");
            if (!stream) _close(fd);
#else
            stream = fdopen(fd, "wb");
            if (!stream) ::close(fd);
#endif
            if (stream) return {};
            break;
        }
        return ErrorInfo{ErrorCode::FileWriteError, "Cannot create temporary output in " + directory.string()};
    }
};
} // namespace

Result<void> write_temporary(const fs::path& path, const WriteTemporary& write) {
    std::error_code ec;
    fs::path destination = path;
    auto status = fs::symlink_status(path, ec);
    if (fs::is_symlink(status)) {
        destination = fs::canonical(path, ec);
        if (ec) return ErrorInfo{ErrorCode::FileWriteError, "Cannot resolve output symlink"};
        status = fs::status(destination, ec);
    }
    if ((ec && ec != std::errc::no_such_file_or_directory) ||
        (fs::exists(status) && !fs::is_regular_file(status)))
        return ErrorInfo{ErrorCode::FileWriteError, "Output must be a regular file: " + path.string()};

    TemporaryFile tmp;
    auto opened = tmp.open(destination.parent_path());
    if (!opened) return opened;
    auto written = write(tmp.stream);
    if (!written) return written;
    const int closed = std::fclose(tmp.stream); // Includes the final flush.
    tmp.stream = nullptr;
    if (closed != 0) return ErrorInfo{ErrorCode::FileWriteError, "Failed to close output"};

    if (fs::exists(status)) {
        fs::permissions(tmp.path, status.permissions() & fs::perms::all, ec);
        if (ec) return ErrorInfo{ErrorCode::FileWriteError, ec.message()};
    }
    fs::rename(tmp.path, destination, ec);
    if (ec) return ErrorInfo{ErrorCode::FileWriteError, "Cannot replace output: " + ec.message()};
    tmp.owns_path = false;
    return {};
}

Result<void> replace_file(const fs::path& path, std::span<const Byte> data) {
    return write_temporary(path, [&](std::FILE* stream) -> Result<void> {
        if (!data.empty() && std::fwrite(data.data(), 1, data.size(), stream) != data.size())
            return ErrorInfo{ErrorCode::FileWriteError, "Failed to write output"};
        return {};
    });
}

} // namespace iubpatch::detail
