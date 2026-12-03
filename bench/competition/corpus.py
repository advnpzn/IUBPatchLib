"""Frozen file-to-file and resident-input workloads. No patcher under test is an encoder."""
import argparse
import hashlib
import json
from pathlib import Path
import random
import struct
import urllib.request
import zlib

FORMATS = ("ips", "ips32", "ups", "bps")
UCITY = {
    "1.0": "0d608db175dd8ba22780be5df5fc17bf135876f6964f58ee141e4f8d81c62947",
    "0.5-beta": "cc3ea6ae37f17a10f0820b56bd2d395210c51ab6cf41e2320f83cd12ee23c3a2",
    "1.1": "c595935744aa0bccdffb620a0fb305c087c24741a86e01103a1bde0043f2ed93",
    "1.2": "39a254f95672c3dafe8ae0e12763366b990bc9993fab13bd0c8283b0459be102",
    "1.3": "9422ee2ca7b7ea1d46b58b2a429fff3f354dfd3e732dee1e7ae6220f148ce6e0",
}


def num(n):
    out = bytearray()
    while n >= 128:
        out.append(n & 127)
        n = (n >> 7) - 1
    out.append(n | 128)
    return out


def runs(a, b):
    """Differences with absent source bytes treated as zeros."""
    pos = 0
    while pos < len(b):
        end = min(pos + 65536, len(b))
        if end <= len(a) and a[pos:end] == b[pos:end]:
            pos = end
            continue
        while pos < end:
            if (a[pos] if pos < len(a) else 0) == b[pos]:
                pos += 1
                continue
            start = pos
            pos += 1
            while pos < len(b) and (a[pos] if pos < len(a) else 0) != b[pos]:
                pos += 1
            yield start, pos


def encode(fmt, a, b, edits, mixed):
    if fmt in ("ips", "ips32"):
        wide = fmt == "ips32"
        width = 4 if wide else 3
        out = bytearray(b"IPS32" if wide else b"PATCH")
        for lo, hi in edits:
            while lo < hi:
                if lo == (0x45454f46 if wide else 0x454f46):
                    lo -= 1
                n = min(65535, hi - lo)
                literal = b[lo:lo+n]
                out += lo.to_bytes(width, "big")
                if n >= 4 and literal == literal[:1] * n:
                    out += b"\0\0" + n.to_bytes(2, "big") + literal[:1]
                else:
                    out += n.to_bytes(2, "big") + literal
                lo += n
        out += b"EEOF" if wide else b"EOF"
        if len(a) != len(b):
            out += len(b).to_bytes(width, "big")
        return out
    if fmt == "ups":
        out = bytearray(b"UPS1") + num(len(a)) + num(len(b))
        pos = 0
        # UPS describes the XOR across the larger endpoint, including a truncated tail.
        for lo, hi in edits if len(a) <= len(b) else runs(b, a):
            out += num(lo - pos)
            out += bytes((a[i] if i < len(a) else 0) ^ (b[i] if i < len(b) else 0) for i in range(lo,hi))
            out.append(0)
            pos = hi + 1
    else:
        out = bytearray(b"BPS1") + num(len(a)) + num(len(b)) + num(0)
        def op(kind, n):
            return num((n-1)*4+kind)
        if mixed:
            # Two SourceCopy commands with a backwards delta, a literal and an overlapping TargetCopy.
            out += op(2, 512) + num(2048) + op(2, 512) + num((1536-128)*2+1)
            out += op(1, 1) + b"!" + op(3, 8191) + num(1024*2)
            out += op(0, len(b)-9216)
        else:
            pos = 0
            for lo, hi in edits:
                if lo > pos:
                    out += op(0, lo-pos)
                out += op(1, hi-lo) + b[lo:hi]
                pos = hi
            if pos < len(b):
                shared = min(len(a),len(b))
                if pos < shared:
                    out += op(0, shared-pos)
                if shared < len(b):
                    out += op(1,len(b)-max(shared,pos)) + b[max(shared,pos):]
    out += struct.pack("<II", zlib.crc32(a), zlib.crc32(b))
    out += struct.pack("<I", zlib.crc32(out))
    return out


def generate(root, split):
    seeds = {"tune": 314159, "held": 721094, "confirm": 55713804}
    releases = {"tune": ("1.1","1.2"), "held": ("1.2","1.3"), "confirm": ("0.5-beta","1.0")}
    rng = random.Random(seeds[split])
    root.mkdir(parents=True, exist_ok=True)
    def homebrew(tag):
        data = urllib.request.urlopen(f"https://github.com/AntonioND/ucity/releases/download/v{tag}/ucity.gbc").read()
        assert hashlib.sha256(data).hexdigest() == UCITY[tag]
        return data
    manifest = []
    for name, size in [("homebrew",0),("fill",32768),("dense",1<<20),("grow",2<<20),
                       ("shrink",2<<20),("mixed",256<<10),("sparse",32<<20),("large",128<<20)]:
        a = rng.randbytes(size)
        b = bytearray(a)
        if name == "homebrew":
            a, b = map(homebrew, releases[split])
        elif name == "fill":
            b[512:20000] = b"Q"*19488
        elif name == "dense":
            b[:] = rng.randbytes(size)
        elif name == "grow":
            b.extend(b"J"*16384)
        elif name == "shrink":
            del b[-16384:]
            b[17] ^= 77
        elif name == "mixed":
            b[:9216] = a[1024:1536] + a[128:640] + b"!"*8192
        else:
            for i in rng.sample(range(1, 0x400000), 1 if name == "sparse" else 24):
                b[i] ^= 211
        edits = list(runs(a,b))
        # A single literal for the dense BPS workload; IPS/UPS keep actual records.
        case = root/name
        case.mkdir(exist_ok=True)
        (case/"source.bin").write_bytes(a)
        (case/"target.bin").write_bytes(b)
        target_hash = hashlib.sha256(b).hexdigest()
        for fmt in FORMATS:
            bps_edits = [(0,len(b))] if name=="dense" else edits
            patch = encode(fmt,a,b,bps_edits if fmt=="bps" else edits,name=="mixed")
            (case/("patch."+fmt)).write_bytes(patch)
            manifest.append(dict(case=name, family="resize" if name in ("grow","shrink") else name,
                                 format=fmt,target=target_hash,patch=hashlib.sha256(patch).hexdigest()))
    (root/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("root",type=Path)
    p.add_argument("split",choices=["tune","held","confirm"])
    args=p.parse_args()
    generate(args.root,args.split)
