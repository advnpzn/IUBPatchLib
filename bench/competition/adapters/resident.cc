#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>
#ifdef USE_FLIPS
#include "libips.h"
#include "libbps.h"
#include "libups.h"
#else
#include "iubpatch/apply.h"
#endif

using Bytes = std::vector<uint8_t>;
static Bytes read(const char* name) {
    std::ifstream file(name, std::ios::binary | std::ios::ate);
    file.exceptions(std::ios::badbit | std::ios::failbit);
    Bytes data(file.tellg());
    file.seekg(0);
    file.read(reinterpret_cast<char*>(data.data()), data.size());
    return data;
}

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    auto source = read(argv[1]), patch = read(argv[2]), expected = read(argv[3]);
#ifndef USE_FLIPS
    std::unique_ptr<iubpatch::Patch> cached;
    if (argc == 5) {
        auto parsed = iubpatch::load_patch_from_view(patch);
        if (!parsed) {
            for (std::string line; std::getline(std::cin, line);)
                std::cout << "reject" << std::endl;
            return 0;
        }
        cached = std::move(parsed.value());
    }
#endif
    for (std::string line; std::getline(std::cin, line);) {
        using Clock = std::chrono::steady_clock;
        const auto begin = Clock::now();
#ifdef USE_FLIPS
        mem input{source.data(), source.size()}, data{patch.data(), patch.size()}, output{};
        bool ok = false;
        if (patch.size() >= 5 && !memcmp(data.ptr, "PATCH", 5))
            ok = ips_apply(data, input, &output) <= ips_scrambled;
        else if (patch.size() >= 4 && !memcmp(data.ptr, "UPS1", 4))
            ok = ups_apply(data, input, &output) == ups_ok;
        else if (patch.size() >= 4 && !memcmp(data.ptr, "BPS1", 4))
            ok = bps_apply(data, input, &output, nullptr, false) == bps_ok;
        const auto end = Clock::now();
        std::unique_ptr<uint8_t, decltype(&free)> owned(output.ptr, free);
        bool same = ok && output.len == expected.size() &&
            (expected.empty() || (owned && !memcmp(owned.get(), expected.data(), output.len)));
#else
        auto output = cached ? cached->apply_view(source) : iubpatch::apply_patch(patch, source);
        const auto end = Clock::now();
        const bool ok = bool(output);
        const bool same = ok && output.value() == expected;
#endif
        if (same) std::cout << std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin).count();
        else std::cout << (ok ? "wrong" : "reject");
        std::cout << std::endl;
    }
}
