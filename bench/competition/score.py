"""Pair by format, workload and round. Bootstrap the fixed corpus within each case."""
import argparse
from collections import defaultdict
import csv
import gzip
from math import exp, log
from pathlib import Path
from random import Random
from statistics import median
import sys


def interval(values):
    values.sort()
    return values[int(.025*len(values))], values[int(.975*len(values))]


def outcome(ratio, low, high):
    if ratio >= 1/.95 and low > 1:
        return "win"
    if ratio <= .95 and high < 1:
        return "loss"
    return "inconclusive"


def report(samples, destination, replications, workload_report=None):
    opener = gzip.open if samples.suffix == ".gz" else open
    with opener(samples, "rt") as src:
        records = list(csv.DictReader(src))
    times, families = defaultdict(dict), {}
    cases = defaultdict(set)
    tools = set()
    for r in records:
        mode, fmt, case, tool = (r[k] for k in ("mode","format","case","tool"))
        tools.add(tool)
        cases[mode,fmt].add(case)
        families[case] = r["family"]
        if r["status"] == "ok":
            times[mode,fmt,case,tool][int(r["round"])] = int(r["ns"])
    if workload_report:
        write_cases(records, times, workload_report, replications)
    scores = csv.writer(destination)
    scores.writerow(["mode","format","rival","cases","eligible_cases","speedup","ci_low","ci_high","decision"])
    rng = Random(718239)
    for (mode,fmt), all_cases in sorted(cases.items()):
        for rival in sorted(tools - {"ours"}):
            matched = []
            for case in sorted(all_cases):
                a, b = times[mode,fmt,case,"ours"], times[mode,fmt,case,rival]
                if not a or not b:
                    continue
                if a.keys() != b.keys():
                    raise ValueError(f"Incomplete paired rounds for {case}/{rival}")
                pairs = [(a[i],b[i]) for i in sorted(a)]
                matched.append((families[case], pairs))
            if not matched:
                continue
            def estimate(groups):
                by_family = defaultdict(list)
                for family, pairs in groups:
                    by_family[family].append(log(median(y for _,y in pairs) / median(x for x,_ in pairs)))
                return exp(sum(sum(v)/len(v) for v in by_family.values()) / len(by_family))
            point = estimate(matched)
            boot = []
            for _ in range(replications):
                boot.append(estimate((family,rng.choices(pairs,k=len(pairs))) for family,pairs in matched))
            low, high = interval(boot)
            scores.writerow([mode,fmt,rival,len(matched),len(all_cases),f"{point:.4f}",f"{low:.4f}",
                             f"{high:.4f}",outcome(point,low,high)])


def write_cases(records, times, destination, replications):
    groups = defaultdict(list)
    for row in records:
        groups[tuple(row[k] for k in ("mode", "format", "case", "tool"))].append(row)
    rng = Random(9821)
    with destination.open("w") as output:
        writer = csv.writer(output)
        writer.writerow(["mode","format","case","tool","median_ms","median_cpu_ms","median_peak_mib",
                         "speedup","ci_low","ci_high","decision"])
        for (mode, fmt, case, tool), rows in sorted(groups.items()):
            if rows[0]["status"] != "ok":
                writer.writerow([mode,fmt,case,tool,"","","","","","",rows[0]["status"]])
                continue
            def med(key):
                return median(int(row[key]) for row in rows)
            columns = [mode,fmt,case,tool,f"{med('ns')/1e6:.4f}",f"{med('cpu_ns')/1e6:.3f}",
                       f"{med('rss_kib')/1024:.2f}"]
            if tool == "ours":
                writer.writerow(columns + ["1","","","reference"])
                continue
            reference = times[mode,fmt,case,"ours"]
            pairs = [(reference[int(row["round"])],int(row["ns"])) for row in rows]
            def ratio(draw):
                return median(y for _,y in draw) / median(x for x,_ in draw)
            point = ratio(pairs)
            low, high = interval([ratio(rng.choices(pairs,k=len(pairs))) for _ in range(replications)])
            writer.writerow(columns + [f"{point:.4f}",f"{low:.4f}",f"{high:.4f}",outcome(point,low,high)])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("samples", type=Path)
    parser.add_argument("--replications", type=int, default=4000)
    parser.add_argument("--workloads", type=Path)
    args = parser.parse_args()
    report(args.samples,sys.stdout,args.replications,args.workloads)
