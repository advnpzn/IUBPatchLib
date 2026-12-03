"""Linux wall-clock and resource measurements. See README.md for protocol."""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import random
import struct
import subprocess as sp
import tempfile
import zlib

ADAPTERS = Path(__file__).resolve().parent / "adapters"
TOOLS = ("ours", "flips", "go", "rust", "js")


def commands(work, tool, mode, source, patch, target, scratch):
    if mode == "cli":
        dest = scratch / "out.bin"
        if tool in ("ours", "baseline"):
            exe = work / ("release/tools/iubpatch-cli" if tool == "ours" else "baseline-cli")
            return [exe, "apply", patch, source, dest], dest
        if tool == "flips":
            return [work/"flips/flips", "--apply", patch, source, dest], dest
        if tool == "go":
            return [work/"go-cli", "apply", source, patch, "-v", "-o", dest], dest
        if tool == "rust":
            return [work/"rusttarget/release/rompatcher", source, patch, dest, "--verify"], dest
        return ["node", work/"js-rom/index.js", "patch", source, patch, "-v", "-s"], scratch/"source (patched).bin"
    executables = {
        "ours": [work/"mem-ours"], "flips": [work/"mem-flips"], "go": [work/"mem-go"],
        "rust": [work/"rusttarget/release/examples/iub_bench"],
        "js": ["node", ADAPTERS/"resident.js", work/"js-rom"]
    }
    return executables[tool] + [source, patch, target] + (["reuse"] if mode == "reuse" else []), None


def equals(file, expected):
    if file.stat().st_size != len(expected):
        return False
    view = memoryview(expected)
    with file.open("rb") as f:
        for pos in range(0, len(view), 1 << 20):
            if f.read(1 << 20) != view[pos:pos+(1 << 20)].tobytes():
                return False
    return True


def process_usage(pid):
    # Includes the independent comparison and protocol. Small CPU values are quantized.
    status = Path(f"/proc/{pid}/status").read_text().splitlines()
    peak = int(next(line for line in status if line.startswith("VmHWM:")).split()[1])
    stat = Path(f"/proc/{pid}/stat").read_text().split(") ", 1)[1].split()
    return int(stat[11]) + int(stat[12]), peak


class Sample:
    def __init__(self, work, tool, mode, source, patch, target, scratch, expected):
        self.command, self.dest = commands(work, tool, mode, source, patch, target, scratch)
        self.scratch, self.expected = scratch, expected
        if self.dest:
            self.command = [work/"launch"] + self.command
        self.p = sp.Popen(self.command, cwd=scratch, stdin=sp.PIPE, stdout=sp.PIPE,
                          stderr=sp.DEVNULL, text=True)

    def close(self):
        if self.p:
            self.p.stdin.close()
            self.p.wait(timeout=120)
            self.p.stdout.close()

    def once(self):
        if self.dest:
            self.dest.unlink(missing_ok=True)
            self.p.stdin.write("run\n")
            self.p.stdin.flush()
            code, elapsed, cpu, rss = map(int, self.p.stdout.readline().split())
            if not self.dest.exists():
                return "reject" if code >= 0 else "crash", 0, 0
            if not equals(self.dest, self.expected):
                return "wrong", 0, 0
            return elapsed, cpu, rss
        ticks, _ = process_usage(self.p.pid)
        try:
            self.p.stdin.write("run\n")
            self.p.stdin.flush()
            reply = self.p.stdout.readline().strip()
        except BrokenPipeError:
            reply = ""
        if not reply.isdecimal():
            return reply or "crash", 0, 0
        after, rss = process_usage(self.p.pid)
        return int(reply), int((after-ticks)*1e9/os.sysconf("SC_CLK_TCK")), rss


def controls(work, root, scratch, tools, modes):
    failures = {}
    case = root/"fill"
    expected = (case/"target.bin").read_bytes()
    for fmt in ("ups", "bps"):
        valid = (case/("patch."+fmt)).read_bytes()
        for check in ("source", "target", "patch"):
            data = bytearray(valid)
            field = {"source": -12, "target": -8, "patch": -4}[check]
            data[field] ^= 1
            if check != "patch":
                data[-4:] = struct.pack("<I", zlib.crc32(data[:-4]))
            patch = scratch/("probe."+fmt)
            patch.write_bytes(data)
            for mode in modes:
                for tool in tools:
                    if mode == "reuse" and tool not in ("ours", "go"):
                        continue
                    if mode != "cli" and tool == "baseline":
                        continue
                    s = Sample(work, tool, mode, case/"source.bin", patch, case/"target.bin", scratch, expected)
                    try:
                        value, _, _ = s.once()
                    finally:
                        s.close()
                    if value != "reject":
                        failures.setdefault((mode, tool, fmt), []).append(check)
    return failures


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("work", type=Path)
    parser.add_argument("corpus", type=Path)
    parser.add_argument("samples", type=Path)
    parser.add_argument("--tools", nargs="+", default=list(TOOLS))
    parser.add_argument("--modes", nargs="+", default=["cli", "library"])
    parser.add_argument("--cases", nargs="+")
    parser.add_argument("--formats", nargs="+")
    parser.add_argument("--rounds", type=int, default=21)
    parser.add_argument("--cores", type=int, default=4)
    parser.add_argument("--scratch", type=Path)
    args = parser.parse_args()
    root, work = args.corpus.resolve(), args.work.resolve()
    cpus = sorted(os.sched_getaffinity(0))[:args.cores]
    os.sched_setaffinity(0, cpus)
    os.environ["GOMAXPROCS"] = str(len(cpus))
    rows = json.loads((root/"manifest.json").read_text())
    rng = random.Random(103122)
    rng.shuffle(rows)
    args.samples.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.scratch or root.parent) as tmp, args.samples.open("w") as log:
        scratch = Path(tmp).resolve()
        failures = controls(work, root, scratch, args.tools, args.modes)
        writer = csv.writer(log)
        writer.writerow(["case", "family", "format", "mode", "tool", "round", "ns", "cpu_ns", "rss_kib", "status"])
        for row in rows:
            name, family, fmt = row["case"], row["family"], row["format"]
            if args.cases and name not in args.cases or args.formats and fmt not in args.formats:
                continue
            case = root/name
            patch, target = case/("patch."+fmt), case/"target.bin"
            expected = target.read_bytes()
            assert hashlib.sha256(expected).hexdigest() == row["target"]
            assert hashlib.sha256(patch.read_bytes()).hexdigest() == row["patch"]
            for mode in args.modes:
                active = {}
                for tool in args.tools:
                    if (mode == "reuse" and tool not in ("ours","go")) or (mode != "cli" and tool == "baseline"):
                        continue
                    sample = Sample(work, tool, mode, case/"source.bin", patch, target, scratch, expected)
                    value, _, _ = sample.once()
                    missed = failures.get((mode,tool,fmt), [])
                    if not isinstance(value, int) or missed:
                        status = value if not isinstance(value, int) else "unchecked-" + "-".join(missed)
                        writer.writerow([name,family,fmt,mode,tool,0,"","","",status])
                        sample.close()
                        if tool == "ours":
                            raise RuntimeError(f"{name} {fmt} {mode}: {status}")
                    else:
                        active[tool] = sample
                for i in range(args.rounds):
                    order = list(active)
                    rng.shuffle(order)
                    for tool in order:
                        value, cpu, rss = active[tool].once()
                        if not isinstance(value,int):
                            raise RuntimeError(f"{tool}/{name}/{fmt}: {value}")
                        writer.writerow([name,family,fmt,mode,tool,i+1,value,cpu,rss,"ok"])
                for sample in active.values():
                    sample.close()
                log.flush()
                print(name, fmt, mode, *active, flush=True)


if __name__ == "__main__":
    main()
