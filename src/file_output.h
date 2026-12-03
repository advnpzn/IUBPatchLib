#pragma once
#include "iubpatch/io.h"
#include <filesystem>
#include <cstdio>
#include <functional>

namespace iubpatch::detail {
Result<void> replace_file(const std::filesystem::path& path, std::span<const Byte> data);
using WriteTemporary = std::function<Result<void>(std::FILE*)>;
Result<void> write_temporary(const std::filesystem::path& destination, const WriteTemporary& write);
bool same_file(const std::filesystem::path& a, const std::filesystem::path& b);
}
