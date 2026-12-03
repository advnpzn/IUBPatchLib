#include "format_bench.h"

static void BM_UPS_Parse(benchmark::State& state) {
    benchmark_patch(state, iubpatch::CreateOptions::Format::UPS, true);
}
BENCHMARK(BM_UPS_Parse)->Arg(1 << 20)->Arg(32 << 20);

static void BM_UPS_Apply(benchmark::State& state) {
    benchmark_patch(state, iubpatch::CreateOptions::Format::UPS, false);
}
BENCHMARK(BM_UPS_Apply)->Arg(1 << 20)->Arg(32 << 20);
