#include "format_bench.h"

static void BM_BPS_Parse(benchmark::State& state) {
    benchmark_patch(state, iubpatch::CreateOptions::Format::BPS, true);
}
BENCHMARK(BM_BPS_Parse)->Arg(1 << 20)->Arg(32 << 20);

static void BM_BPS_Apply(benchmark::State& state) {
    benchmark_patch(state, iubpatch::CreateOptions::Format::BPS, false);
}
BENCHMARK(BM_BPS_Apply)->Arg(1 << 20)->Arg(32 << 20);
