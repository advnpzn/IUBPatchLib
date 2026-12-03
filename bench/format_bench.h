#pragma once
#include <benchmark/benchmark.h>
#include "iubpatch/create.h"

inline void benchmark_patch(benchmark::State& state, iubpatch::CreateOptions::Format format, bool parse) {
    iubpatch::Bytes source(static_cast<std::size_t>(state.range(0)));
    for (std::size_t i = 0; i < source.size(); ++i)
        source[i] = static_cast<iubpatch::Byte>(i);
    auto target = source;
    for (std::size_t i = 19; i < target.size(); i += 4096)
        target[i] ^= 0x55;
    iubpatch::CreateOptions options;
    options.format = format;
    auto encoded = iubpatch::create_patch(source, target, options);
    if (!encoded) { state.SkipWithError("Cannot encode workload"); return; }
    auto loaded = iubpatch::load_patch_from_memory(encoded.value());
    if (!loaded) { state.SkipWithError("Cannot load workload"); return; }
    auto checked = loaded.value()->apply(source);
    if (!checked || checked.value() != target) { state.SkipWithError("Wrong target"); return; }
    for (auto _ : state) {
        if (parse) {
            auto result = iubpatch::load_patch_from_memory(encoded.value());
            benchmark::DoNotOptimize(result);
        } else {
            auto result = loaded.value()->apply(source);
            benchmark::DoNotOptimize(result);
        }
    }
    const auto size = parse ? encoded.value().size() : target.size();
    state.SetBytesProcessed(state.iterations() * static_cast<int64_t>(size));
}
