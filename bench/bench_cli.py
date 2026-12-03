"""Measure end-to-end apply on reproducible inputs using one warm-up per case."""
import argparse
from pathlib import Path
import statistics
import struct
import subprocess
import sys
import tempfile
import time
import zlib


def number(value):
    data = bytearray()
    while value >= 128:
        data.append(value & 127)
        value = (value >> 7) - 1
    data.append(128 | value)
    return data


def footer(data, source, target):
    body = data + struct.pack("<II", zlib.crc32(source), zlib.crc32(target))
    return body + struct.pack("<I", zlib.crc32(body))


def measure(binaries, work, name, flags, expected, runs):
    rss = work / "rss"
    measure_rss = sys.platform.startswith("linux") and Path("/usr/bin/time").exists()
    samples = {label: ([], []) for label, _ in binaries}
    for i in range(runs + 1):
        # Alternate execution order so drifting host load affects both builds.
        for label, cli in (binaries if i % 2 == 0 else reversed(binaries)):
            output = work / (label + ".out")
            command = [cli, "apply", work / name, work / "source", output, *flags]
            if measure_rss:
                command = ["/usr/bin/time", "-f", "%M", "-o", rss, *command]
            start = time.perf_counter()
            subprocess.run(command, stdout=subprocess.DEVNULL, check=True)
            elapsed_ms = (time.perf_counter() - start) * 1000
            if output.read_bytes() != expected:
                raise ValueError(f"Wrong output from {label} on {name}")
            if i:
                times, peaks = samples[label]
                times.append(elapsed_ms)
                if measure_rss:
                    peaks.append(int(rss.read_text()) / 1024)
    for label, (times, peaks) in samples.items():
        peak = f", {statistics.median(peaks):.1f} MiB peak RSS" if peaks else ""
        print(f"{label} {name} {' '.join(flags) or 'default'}: {statistics.median(times):.1f} ms{peak}",
              flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cli", type=Path)
    parser.add_argument("--baseline", type=Path, help="compare with another CLI in alternating order")
    parser.add_argument("--runs", type=int, default=7)
    parser.add_argument("--mib", type=int, default=32)
    args = parser.parse_args()
    if args.runs < 1 or args.mib < 1:
        parser.error("runs and mib must be positive")
    binaries = [("current", args.cli.resolve())]
    if args.baseline:
        binaries.insert(0, ("baseline", args.baseline.resolve()))
    source = bytes(range(256)) * (args.mib * 4096)
    target = bytearray(source)
    target[1] = 255
    size = len(source)
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        (work / "source").write_bytes(source)
        (work / "edit.ips").write_bytes(b"PATCH" + bytes.fromhex("000001 0001 ff") + b"EOF")
        (work / "edit.ups").write_bytes(footer(b"UPS1" + number(size) + number(size)
                                               + number(1) + bytes([254, 0]), source, target))
        (work / "identity.bps").write_bytes(footer(b"BPS1" + number(size) + number(size)
                                                   + number(0) + number((size - 1) << 2), source, source))
        for name, expected in [("edit.ips", target), ("edit.ups", target), ("identity.bps", source)]:
            measure(binaries, work, name, [], expected, args.runs)
            if not name.endswith(".ips"):
                measure(binaries, work, name, ["--no-checksum"], expected, args.runs)


if __name__ == "__main__":
    main()
