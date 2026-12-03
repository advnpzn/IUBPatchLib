# Patch application benchmarks

The competitive benchmark uses a later working tree and a separate corpus. [Results and methodology](competition/README.md)

Measured on 2026-12-03 on an x86-64 Ubuntu 26.04 host with an AMD EPYC 7K62 CPU. Both CLIs were built with GCC 15.2, CMake Release (`-O3 -DNDEBUG`), shared libraries and mmap support enabled. The baseline was commit `52f9aae`. The candidate was the 0.3.0 working tree.

## End-to-end CLI

Each input was 32 MiB on Linux tmpfs. The harness checks every output byte after each run. Times include process startup, opening the patch and source, reconstruction, verification when enabled, writing the output and closing it. Each binary had its own output file. The harness alternated execution order, discarded one warm-up per binary and reported the median of 11 timed runs per case.

| Workload | 0.2.0 | 0.3.0 | Speedup |
| --- | ---: | ---: | ---: |
| IPS, single edit | 98.9 ms | 49.2 ms | 2.01x |
| UPS, single edit, default verification | 267.9 ms | 80.7 ms | 3.32x |
| UPS, single edit, verification disabled | 96.1 ms | 47.3 ms | 2.03x |
| BPS, identity, default verification | 261.5 ms | 99.0 ms | 2.64x |
| BPS, identity, verification disabled | 89.1 ms | 49.4 ms | 1.80x |

Median peak RSS reported by GNU time was 67.9 MiB for the baseline and 67.8 MiB for the candidate across these workloads. The mapped source and the decoded target can both be resident. The largest time savings occurred with CRC verification enabled. Storage latency, cache residency, and patch contents will affect results on other systems.

```bash
python3 bench/bench_cli.py /path/to/new/iubpatch-cli \
    --baseline /path/to/old/iubpatch-cli --mib 32 --runs 11
```

## In-memory application

Google Benchmark applied a preloaded patch with one changed byte per 4 KiB. Inputs and expected outputs were checked before timing. Figures are median wall time over five repetitions with both source and target CRC checks enabled.

| Format | 1 MiB | 32 MiB |
| --- | ---: | ---: |
| UPS | 0.96 ms | 58.4 ms |
| BPS | 0.99 ms | 68.1 ms |

The original UPS and BPS microbenchmarks used empty inputs, so the table reports absolute times for the new workload.

```bash
build/bench/iubpatch_bench --benchmark_min_time=0.1s \
    --benchmark_repetitions=5 --benchmark_report_aggregates_only=true
```
