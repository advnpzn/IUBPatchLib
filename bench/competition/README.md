# Competitive patch application benchmark

The primary comparison measures end-to-end CLI application on warm ext4 files and in-memory application to a newly owned target. Each candidate receives identical source and patch bytes. The harness checks every successful result byte for byte against an independently prepared target outside the timer.

## Confirmation results

The final release build completed all 64 workload and interface combinations. Across 5,292 recorded, byte-checked timings, IUBPatchLib had the lowest median in 47 of 64 combinations. Against every eligible rival within each individual workload, 45 were wins, 10 had a faster rival and 9 were inconclusive under the stated thresholds.

Each row below shows the closest measured rival on its supported cases. The category decision checks all eligible rivals, including comparisons with partial coverage.

| Interface | Format | Closest rival | Matched cases | Rival time / IUB time | Paired 95% interval | Category |
| --- | --- | --- | ---: | ---: | ---: | --- |
| CLI | IPS | Flips | 8/8 | 1.51x | 1.41-1.59 | win |
| CLI | IPS32 | RomPatcher.go | 8/8 | 1.94x | 1.84-2.00 | win |
| CLI | UPS | Rust rompatcher | 6/8 | 1.62x | 1.56-1.67 | win |
| CLI | BPS | Rust rompatcher | 8/8 | 1.63x | 1.57-1.71 | win |
| Library | IPS | Flips | 8/8 | 1.37x | 1.23-1.45 | win |
| Library | IPS32 | RomPatcher.go | 8/8 | 9.23x | 7.85-10.19 | win |
| Library | UPS | Rust rompatcher | 6/8 | 1.65x | 1.56-1.76 | win |
| Library | BPS | Rust rompatcher | 8/8 | 1.57x | 1.50-1.71 | win |

On the 32 KiB BPS fill, the Rust CLI took 1.12 ms and IUBPatchLib took 2.05 ms. On the 32 MiB sparse UPS ext4 case, IUBPatchLib took 31.16 ms and Go took 63.66 ms. Median peak RSS was 36.52 MiB for IUBPatchLib and 5.31 MiB for Go on that case. The ext4 filesystem rejected reflink cloning on this host, so these measurements cover the copy fallback.

The workload table gives wall time, CPU time, peak RSS, intervals and every rejection. The score table includes every eligible rival. [All scores](results/scores.csv), [Per-workload results](results/workloads.csv), [Raw paired samples](results/confirm.csv.gz)

Only Go and IUBPatchLib accepted the IPS32 corpus. The JavaScript CLI accepted bad source and target CRCs for UPS and BPS even with its verification flag enabled. Its verified library path is included. Rust rejected the shrinking UPS workload and the size-reducing homebrew UPS patch.

## Additional measurements

The 32 MiB single-edit tmpfs diagnostic repeats the original Go comparison. All input, patch and output files are on tmpfs. Times below are medians over 11 runs of each CLI with default verification. The earlier local 0.3.0 executable has SHA-256 `462b0392caa27f11cfc3e7e345ccc179783c53fdfe2ef79663a1e40fbd194f35`.

| Format | Earlier IUB CLI | Final IUB CLI | Go CLI |
| --- | ---: | ---: | ---: |
| IPS | 50.0 ms | 24.7 ms | 27.5 ms |
| IPS32 | 49.6 ms | 24.5 ms | 27.2 ms |
| UPS | 80.5 ms | 30.4 ms | 49.0 ms |
| BPS | 82.0 ms | 32.2 ms | 49.3 ms |

The single-core run covers dense and sparse cases on ext4. The reuse run measures applying an already parsed patch to independently owned output over seven rounds on the same workloads. These diagnostics use the first holdout. [tmpfs samples](results/tmpfs.csv.gz), [single-core samples](results/one-core.csv.gz), [reused-patch samples](results/reuse.csv.gz)

Forty-eight cross-implementation checks passed on the training corpus. They cover patches created by Go and IUBPatchLib in both directions for all four formats, plus Flips in both directions for IPS and BPS. Run `python3 bench/competition/interop.py "$work" "$work/tune"` to repeat them.

## Reproduction

Use a Linux x86-64 checkout with a C++20 compiler, C compiler, CMake, Ninja, Make, Git, Python 3.9+, Node/npm, Go and Rust/Cargo. The recorded run used Ubuntu 26.04, Linux 7.0.0-15-generic, an AMD EPYC 7K62 VM, GCC 15.2.0, CMake 4.2.3, Go 1.26.8, Rust 1.95.0 and Node 26.13.1. CPUs 0 through 3 were available to each primary process. The system had 11.7 GiB RAM and Linux transparent huge pages in madvise mode.

```sh
work="$PWD/build/speed"
bench/competition/prepare.sh "$work"
python3 bench/competition/corpus.py "$work/tune" tune
python3 bench/competition/corpus.py "$work/held" held
python3 bench/competition/corpus.py "$work/confirm" confirm
(cd "$work" && sha256sum -c ../../bench/competition/manifests.sha256)
python3 bench/competition/run.py "$work" "$work/confirm" "$work/confirm.csv"
python3 bench/competition/score.py "$work/confirm.csv" --workloads "$work/workloads.csv" > "$work/scores.csv"
```

`prepare.sh` pins the competitor source revisions and Node dependencies. C++ builds use Release optimization, Go uses its normal optimized build, and Rust uses release optimization level 3. All CLI adapters invoke the upstream command. Resident adapters use each project's public library interface. Rust's UPS API takes separate calls to check input and output CRCs. Go and IUBPatchLib also expose reusable patch objects for the separate reuse diagnostic. [Flips](https://github.com/Sir-Walrus/Flips/tree/ff216a75df0987047a67d7923567dc4482ce07ac), [RomPatcher.go](https://github.com/olsonb97/RomPatcher.go/tree/e12c9ba012daa37084851c219c7fa0a82542fa4f), [Rust rompatcher](https://github.com/ddCeka/rompatcher/tree/908323f9aa771389c7d2b0cce9471b1a795c98bd), [RomPatcher.js](https://github.com/marcrobledo/RomPatcher.js/tree/4f17297cd1dc0835a0b0747497fa15f5f63f1623)

## Workloads and measurement

Each frozen corpus has eight cases per format. Independent seeds generate fill, dense replacement, growth, shrinkage, mixed edits, a single edit in 32 MiB, and 24 edits in 128 MiB. Classic IPS edits stay within the addressable range even when the target is larger. The mixed BPS case exercises backward source-relative addressing and overlapping target copies. The eighth case is a released Game Boy Color homebrew revision. Training uses uCity 1.1 to 1.2. The initial holdout uses 1.2 to 1.3. The confirmation corpus uses a third random seed and uCity 0.5-beta to 1.0. Both confirmation revisions were selected before timing the direct decoders. Generation downloads the original releases, verifies their SHA-256 digests, and encodes patches in Python. The repository stores the generator and hashes. [uCity releases](https://github.com/AntonioND/ucity/releases)

Each workload has one warm-up and 21 measured rounds. A fixed seed randomizes case order and competitor order within each round. A fresh child opens the files, applies the patch and closes its output in the CLI test. It writes a new file for every sample. OS page cache is warm and there is no durability barrier. The in-memory timer starts after inputs and the reference target are resident, and includes format detection, parsing, verification and producing an independent output. It ends before comparison and releasing the returned output. The harness records unsupported inputs, incorrect outputs and failed checksum probes alongside samples.

UPS and BPS require source, target and patch CRC verification. Before measuring, three independent probes change each CRC in turn. The source and target probes repair the enclosing patch CRC. Producing an output disqualifies that route for the applicable format. IPS and IPS32 carry no CRC fields. Flips can return warnings with valid IPS output. The harness accepts a completed output only if it matches the reference.

The score for each workload is the rival median divided by the IUBPatchLib median. Geometric means give equal weight to each family, with growth and shrinkage sharing one family. Scores above 1 favor IUBPatchLib. Each bootstrap draw resamples paired round indices within each workload, then recomputes all medians and the family-weighted score. The interval is the 2.5th to 97.5th percentile over 4,000 draws. It describes repeated timings on this corpus. A win requires at least 5% lower elapsed time and a lower confidence bound above 1. A loss uses the reciprocal rule. Partial coverage is reported separately.

CLI CPU time and peak RSS come from wait4 in a small resident launcher. Library CPU measurements include comparison and protocol overhead, at the resolution of Linux process ticks. Library peak RSS includes both resident inputs and the independent reference. Benchmark wall times exclude harness comparisons in both modes.

## First benchmark and follow-up

The first candidate achieved the CLI win criterion for all four formats. IPS library application against Flips measured 1.084x (95% interval 0.950-1.158). UPS library application against Rust measured 0.979x (0.922-1.038) on seven supported cases. These two comparisons prompted the direct in-memory decoders. The original measurements are preserved. [Initial scores](results/initial-scores.csv), [initial workload results](results/initial-workloads.csv), [initial samples](results/initial.csv.gz)

IPS now decodes ordinary records directly into the owned output and checks ambiguous end markers against record boundaries. UPS applies each XOR run from the borrowed patch. Both implementations use the same record stream validation as their reusable patch objects. The confirmation run compares the revised release against the same four revisions using the same scheduling, verification and scoring rules.

Rechecking the two initially inconclusive comparisons on the original holdout also favored the direct decoders. Against Flips on IPS, the library measured 1.27x (1.21-1.32) over all eight cases. Against Rust on UPS, it measured 1.86x (1.81-1.92) on seven. These are retests of previously seen workloads. [IPS retest samples](results/retest-ips.csv.gz), [UPS retest samples](results/retest-ups.csv.gz)

## Implementation

On x86-64 with PCLMUL and SSE4.2, the checksum implementation folds four IEEE CRC-32 lanes in parallel. Slicing by eight handles the tail and supplies the portable implementation. Linux uses the calling thread and up to three additional threads for large CRCs, subject to available CPU affinity and an 8 MiB minimum chunk size. During tuning, the median for a 128 MiB BPS library apply moved from 100.9 to 73.3 ms across seven recorded repetitions with worker dispatch enabled. [Chromium folding kernel and constants](https://github.com/chromium/chromium/blob/53a2b53baf52fcd73b1a5029dcc8aaae5663ff0b/third_party/zlib/crc32_simd.c)

For an equal-length UPS edit, the verified source CRC and target CRC differ by the raw CRC of the XOR mask with an initial state of zero. A run ending at byte offset E contributes its raw CRC shifted by the target length minus E zero bytes. The implementation combines those contributions over GF(2) and checks the result against the declared target CRC. A sparse BPS file containing same-position source reads and literals uses the corresponding source/literal XOR. Dense changes, size changes, and BPS commands that depend on previous output take the general reconstruction path.

Linux sparse file application stages a reflink when supported by the source and destination. The fallback tries a kernel range copy, then writes remaining bytes in bounded chunks. Edits target the temporary file, and publication follows the checked close and rename. The mapped source supplies the same open file descriptor used for cloning or copying. Backups use the existing transaction path. BPS in-memory application reserves the completed size and appends validated source and literal runs. Target-copy expansion preserves sequential overlap semantics.
