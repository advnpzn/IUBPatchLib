#include "iubpatch/io.h"
#include <fstream>
#include <algorithm>
#include <filesystem>
#include <limits>

namespace iubpatch {

const char* PatchErrorCategory::name() const noexcept {
    return "iubpatch";
}

std::string PatchErrorCategory::message(int ev) const {
    switch (static_cast<ErrorCode>(ev)) {
        case ErrorCode::Success:
            return "Success";
        case ErrorCode::FileNotFound:
            return "File not found";
        case ErrorCode::FileReadError:
            return "File read error";
        case ErrorCode::FileWriteError:
            return "File write error";
        case ErrorCode::FileAccessDenied:
            return "File access denied";
        case ErrorCode::FileTooLarge:
            return "File too large";
        case ErrorCode::InvalidPatchFormat:
            return "Invalid patch format";
        case ErrorCode::UnsupportedPatchVersion:
            return "Unsupported patch version";
        case ErrorCode::CorruptedPatchData:
            return "Corrupted patch data";
        case ErrorCode::InvalidPatchHeader:
            return "Invalid patch header";
        case ErrorCode::InvalidSourceFile:
            return "Invalid source file";
        case ErrorCode::SourceSizeMismatch:
            return "Source size mismatch";
        case ErrorCode::ChecksumMismatch:
            return "Checksum mismatch";
        case ErrorCode::InvalidPatchOffset:
            return "Invalid patch offset";
        case ErrorCode::PatchTooLarge:
            return "Patch too large";
        case ErrorCode::OutOfMemory:
            return "Out of memory";
        case ErrorCode::MmapFailed:
            return "Memory mapping failed";
        case ErrorCode::InvalidArgument:
            return "Invalid argument";
        case ErrorCode::OutputMismatch:
            return "Output mismatch";
        case ErrorCode::UnknownError:
        default:
            return "Unknown error";
    }
}

const std::error_category& patch_category() {
    static PatchErrorCategory instance;
    return instance;
}

std::error_code make_error_code(ErrorCode e) {
    return {static_cast<int>(e), patch_category()};
}

static Result<Bytes> read_buffered(const std::string& path, std::size_t chunk_size) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return ErrorInfo{ErrorCode::FileNotFound, "Cannot open file: " + path};
    const std::streamoff length = file.tellg();
    if (length < 0 || !file.seekg(0))
        return ErrorInfo{ErrorCode::FileReadError, "Cannot seek file: " + path};
    if (static_cast<std::uintmax_t>(length) > Bytes{}.max_size())
        return ErrorInfo{ErrorCode::FileTooLarge, "File too large: " + path};
    Bytes bytes;
    try {
        bytes.resize(static_cast<std::size_t>(length));
    } catch (const std::bad_alloc&) {
        return ErrorInfo{ErrorCode::OutOfMemory, "Cannot allocate file buffer"};
    }
    if (!chunk_size) chunk_size = 65536;
    for (std::size_t pos = 0; pos < bytes.size();) {
        const auto count = std::min(bytes.size() - pos, chunk_size);
        if (!file.read(reinterpret_cast<char*>(bytes.data() + pos), static_cast<std::streamsize>(count)))
            return ErrorInfo{ErrorCode::FileReadError, "Cannot read file: " + path};
        pos += count;
    }
    return bytes;
}

class BufferedFileReader::Impl {
public:
    Bytes data;
};

BufferedFileReader::BufferedFileReader() : impl_(std::make_unique<Impl>()) {}
BufferedFileReader::~BufferedFileReader() = default;

Result<std::unique_ptr<BufferedFileReader>> BufferedFileReader::open(const std::string& path) {
    return open(path, 65536);
}

Result<std::unique_ptr<BufferedFileReader>> BufferedFileReader::open(const std::string& path, std::size_t chunk_size) {
    auto data = read_buffered(path, chunk_size);
    if (!data) return data.error();
    auto reader = std::unique_ptr<BufferedFileReader>(new BufferedFileReader());
    reader->impl_->data = std::move(data.value());
    return reader;
}

Result<Bytes> BufferedFileReader::read_all() {
    return impl_->data;
}

Result<std::size_t> BufferedFileReader::size() const {
    return impl_->data.size();
}

Result<Bytes> BufferedFileReader::read_range(std::size_t offset, std::size_t length) {
    if (offset > impl_->data.size() || length > impl_->data.size() - offset) {
        return ErrorInfo{ErrorCode::InvalidArgument, "Read range out of bounds"};
    }
    Bytes result(impl_->data.begin() + offset, impl_->data.begin() + offset + length);
    return result;
}

const Byte* BufferedFileReader::data() const {
    return impl_->data.data();
}

class BufferedFileWriter::Impl {
public:
    std::ofstream file;
    
    static Result<std::unique_ptr<BufferedFileWriter>> create(const std::string& path) {
        auto impl = std::make_unique<Impl>();
        impl->file.open(path, std::ios::binary | std::ios::trunc);
        if (!impl->file) {
            return ErrorInfo{ErrorCode::FileWriteError, "Cannot create file: " + path};
        }
        
        auto writer = std::unique_ptr<BufferedFileWriter>(new BufferedFileWriter());
        writer->impl_ = std::move(impl);
        return writer;
    }
};

BufferedFileWriter::BufferedFileWriter() : impl_(std::make_unique<Impl>()) {}
BufferedFileWriter::~BufferedFileWriter() = default;

Result<std::unique_ptr<BufferedFileWriter>> BufferedFileWriter::create(const std::string& path) {
    return Impl::create(path);
}

Result<void> BufferedFileWriter::write(std::span<const Byte> data) {
    if (!impl_->file.write(reinterpret_cast<const char*>(data.data()), data.size())) {
        return ErrorInfo{ErrorCode::FileWriteError, "Write failed"};
    }
    return Result<void>{};
}

Result<void> BufferedFileWriter::write_at(std::size_t offset, std::span<const Byte> data) {
    impl_->file.seekp(offset);
    return write(data);
}

Result<void> BufferedFileWriter::flush() {
    if (!impl_->file.flush()) return ErrorInfo{ErrorCode::FileWriteError, "Flush failed"};
    return Result<void>{};
}

Result<void> BufferedFileWriter::close() {
    impl_->file.close();
    if (!impl_->file) return ErrorInfo{ErrorCode::FileWriteError, "Close failed"};
    return {};
}

Result<std::unique_ptr<FileReader>> open_file_reader(const std::string& path, bool prefer_mmap) {
    PatchOptions options;
    options.use_mmap = prefer_mmap;
    return open_file_reader(path, options);
}

Result<std::unique_ptr<FileReader>> open_file_reader(const std::string& path, const PatchOptions& options) {
    #ifdef IUB_ENABLE_MMAP
    std::error_code error;
    if (options.use_mmap && (!options.max_mmap_size ||
        std::filesystem::file_size(path, error) <= options.max_mmap_size) && !error) {
        auto mmap_result = MappedFileReader::open(path);
        if (mmap_result) {
            return std::unique_ptr<FileReader>(mmap_result.value().release());
        }
    }
    #endif
    
    auto result = BufferedFileReader::open(path, options.io_buffer_size);
    if (!result) {
        return result.error();
    }
    return std::unique_ptr<FileReader>(result.value().release());
}

Result<std::unique_ptr<FileWriter>> create_file_writer(const std::string& path) {
    auto result = BufferedFileWriter::create(path);
    if (!result) {
        return result.error();
    }
    return std::unique_ptr<FileWriter>(result.value().release());
}

Result<Bytes> read_file(const std::string& path) {
    return read_buffered(path, 65536);
}

Result<void> write_file(const std::string& path, std::span<const Byte> data) {
    auto writer_result = BufferedFileWriter::create(path);
    if (!writer_result) {
        return writer_result.error();
    }
    auto write_result = writer_result.value()->write(data);
    if (!write_result) {
        return write_result;
    }
    return writer_result.value()->close();
}

} // namespace iubpatch
