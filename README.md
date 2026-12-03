# IUBPatchLib

[![CI/CD](https://github.com/advnpzn/IUBPatchLib/actions/workflows/ci.yml/badge.svg)](https://github.com/advnpzn/IUBPatchLib/actions/workflows/ci.yml)

A modern, cross-platform C++ library for applying binary patches in IPS, UPS, and BPS formats created with usage for ROM hacks in mind, but I believe it can be used for anything.

## Features

- Creates and applies IPS, IPS32, UPS, and BPS patches
- Clean, modern API with RAII, move semantics
- Works on Windows, Linux, macOS, and other POSIX systems
- Optional memory-mapped I/O for fast file processing
- Core library has no external dependencies

## Building

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build .
```

Building Debian packages with CPack requires `dpkg-dev` and `file` to determine runtime dependencies from the compiled binaries.

### Build Options

- `BUILD_SHARED_LIBS`: Build as shared library (default: ON)
- `BUILD_STATIC_LIBS` : Build static libraries (default: ON)
- `IUB_ENABLE_MMAP`: Enable memory-mapped I/O (default: ON)
- `BUILD_EXAMPLES`: Build example programs (default: OFF)
- `BUILD_TESTS`: Build unit tests (default: ON)
- `IUB_ENABLE_SIMD` enables runtime-dispatched x86-64 CRC acceleration (default ON).
- `BUILD_BENCHMARKS` : Build benchmarks (default: OFF)
- `BUILD_TOOLS`: Build command-line tools (default: ON)

## Usage

### Using IUBPatchLib in Your CMake Project

This directory contains CMake modules for integrating IUBPatchLib into your project.

There are several ways to use IUBPatchLib in your CMake-based project:

### find_package (Recommended)

After installing IUBPatchLib system-wide, you can use `find_package`:

```cmake
cmake_minimum_required(VERSION 3.20)
project(myproj)

find_package(iubpatch REQUIRED)

add_executable(myapp main.cc)
target_link_libraries(myapp PRIVATE iubpatch::iubpatch)
```

### pkg-config

If you have pkg-config available:

```cmake
find_package(PkgConfig REQUIRED)
pkg_check_modules(IUBPATCH REQUIRED IMPORTED_TARGET iubpatch)

add_executable(myapp main.cc)
target_compile_features(myapp PRIVATE cxx_std_20)
target_link_libraries(myapp PRIVATE PkgConfig::IUBPATCH)
```

### FetchContent

To include IUBPatchLib directly in your project:

```cmake
include(FetchContent)

FetchContent_Declare(
    iubpatch
    GIT_REPOSITORY https://github.com/advnpzn/IUBPatchLib.git
    GIT_TAG master
)

FetchContent_MakeAvailable(iubpatch)

add_executable(myapp main.cc)
target_link_libraries(myapp PRIVATE iubpatch::iubpatch)
```

## Example Usage in Code

```cpp
#include <iubpatch/apply.h>
#include <iostream>

int main() {
    auto result = iubpatch::apply_patch(
        "game.ips", 
        "game.rom", 
        "game_patched.rom"
    );
    
    if (result) {
        std::cout << "Patch applied!\n";
        return 0;
    } else {
        std::cerr << "Error: " << result.error().message << "\n";
        return 1;
    }
}
```

## CMake Variables

After `find_package(iubpatch)`, the following variables are available:

- `iubpatch_FOUND` - TRUE if found
- `iubpatch_VERSION` - Version string
- `iubpatch_INCLUDE_DIRS` - Include directories
- `iubpatch_LIBRARIES` - Libraries to link (iubpatch::iubpatch)
- `iubpatch_WITH_MMAP` - Whether mmap support is enabled

## Checking Version

```cmake
find_package(iubpatch 0.4 CONFIG REQUIRED)

message(STATUS "Using IUBPatchLib ${iubpatch_VERSION}")
```

### Library API

```cpp
#include <iubpatch/apply.h>
#include <iubpatch/create.h>
#include <iostream>

int main() {
    iubpatch::CreateOptions create;
    create.metadata = "Example edit";
    iubpatch::Bytes source{1, 2, 3}, target{1, 9, 3};
    auto encoded = iubpatch::create_patch(source, target, create);
    if (!encoded) return 1;

    auto patch = iubpatch::load_patch_from_view(encoded.value());
    if (!patch) return 1;
    auto output = patch.value()->apply_view(source);
    if (!output || output.value() != target) return 1;

    auto info = patch.value()->get_metadata();
    if (!info) return 1;
    std::cout << iubpatch::format_to_string(info->format) << "\n";
}
```

For a single in-memory application, call `iubpatch::apply_patch(patch_bytes, source_bytes)` to get an owned target. Both input spans are borrowed for the call. Load a patch object when inspecting metadata or applying it repeatedly.

Memory creation defaults to BPS. File creation infers the format from the lowercase output extension. IPS32 uses four-byte offsets. UPS creation includes the XOR data for truncated tails. The BPS encoder runs a linear pass using source reads, literals and repeated target bytes. Level 0 emits BPS literals, level 1 reuses matching source bytes, and level 2 also encodes repetitions. For IPS the same levels disable fill encoding or select thresholds of eight or four repeated bytes. UPS has a single encoding strategy. BPS metadata is optional.

The file APIs borrow mapped inputs when available. `use_mmap`, `max_mmap_size` (zero means unlimited), and `io_buffer_size` (buffered read chunk size) apply to both patch and source reads. Decoded patch objects own their records and can outlive the input view. `max_output_size` bounds target allocation in bytes, with zero meaning unlimited. Source size checks for UPS and BPS are enabled by default. Either `validate_src_size = false` or `allow_size_mismatch = true` relaxes the size check. CRC checks remain independent and enabled by default.

Validation reconstructs the target in memory and checks the same records and CRCs as application. File output is staged in the destination directory and replaced after a successful close. `--backup` saves the original source bytes at `<source>.bak`, including when the output is a separate file. Existing regular output permissions are preserved. New POSIX files are created with owner-only permissions.

Patch metadata reports exact byte counts through `std::optional<std::size_t> src_size` and `target_size`. An engaged zero means an empty file. For IPS and IPS32 without a size trailer, the final length is `std::max(original_size, metadata.minimum_target_size)`. With a trailer, its exact size applies even when it truncates earlier edits.

Format detection and metadata expose IPS32 as `Format::IPS32`.

Version 0.4 changes the shared library ABI to SONAME 2. Rebuild C++ consumers and check the optional sizes before reading them. Migrate `verify_output(path)` to `verify_output(path, expected_bytes)` or `verify_output(patch_path, original_source_path, output_path)`. Both compare file contents and length and return `ErrorCode::OutputMismatch` for a difference. The patch-based overload reconstructs the expected target in memory, honors the application size and checksum options, and leaves all files untouched.

### Command-Line Tool

```bash
# Create a patch from an original and an edited file
iubpatch-cli create game.rom edited.rom game.bps

# Apply a patch
iubpatch-cli apply game.ips game.rom game_patched.rom

# Get patch information
iubpatch-cli info game.bps

# Validate patch
iubpatch-cli validate game.ups game.rom

# Verify an existing output using the original ROM
iubpatch-cli verify game.ups game.rom game_patched.rom

# Apply with options
iubpatch-cli apply game.bps game.rom game_patched.rom --backup --no-mmap
```

## Tests and benchmarks

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_BENCHMARKS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
build/bench/iubpatch_bench
python3 bench/bench_cli.py build/tools/iubpatch-cli
```

The Linux comparison covers four other patchers, 32 held-out workloads and both file and in-memory application. It includes the raw samples, checksum acceptance probes and reproducible build instructions. [Competitive benchmark](bench/competition/README.md)

The earlier 0.2.0 comparison is in the [benchmark results](bench/RESULTS.md).

The CLI benchmark checks the output bytes on every run and reports median wall time across seven measured runs after one warm-up. On Linux with GNU time it also reports peak resident memory. Use `--mib` and `--runs` to change the input size and sample count. Pass `--baseline /path/to/old/iubpatch-cli` for alternating before-and-after runs. The in-memory benchmarks cover parsing and application of sparse UPS and BPS patches at 1 and 32 MiB.

## License
Check this for [LICENSE](LICENSE).

## Contributing

Contributions welcome! Please create an issue or raise a PR. I will review and merge it given that the tests pass.

## References

- [IPS File Format](https://zerosoft.zophar.net/ips.php)
- [UPS Format Specification](https://www.romhacking.net/documents/392/)
- [BPS Format Specification](https://github.com/blakesmith/rombp/blob/master/docs/bps_spec.md)
