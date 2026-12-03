"""Apply independently produced patches in both directions and compare target bytes."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("work", type=Path)
    parser.add_argument("corpus", type=Path)
    args = parser.parse_args()
    work = args.work.resolve()
    ours = work/"release/tools/iubpatch-cli"
    go = work/"go-cli"
    flips = work/"flips/flips"
    with tempfile.TemporaryDirectory(dir=work) as directory:
        tmp = Path(directory)
        for case in ("fill", "grow", "shrink", "homebrew"):
            src = args.corpus.resolve()/case/"source.bin"
            target = src.with_name("target.bin")
            expected = target.read_bytes()
            for fmt in ("ips", "ips32", "ups", "bps"):
                for encoder, decoder in [("go","ours"),("ours","go")] + (
                        [("flips","ours"),("ours","flips")] if fmt in ("ips","bps") else []):
                    patch, out = tmp/("patch."+fmt), tmp/"out.bin"
                    patch.unlink(missing_ok=True)
                    out.unlink(missing_ok=True)
                    create = {
                        "ours":[ours,"create",src,target,patch],
                        "go":[go,"create",src,target,"-f",fmt,"-o",patch],
                        "flips":[flips,"--create","--"+fmt,src,target,patch]
                    }
                    apply = {"ours":[ours,"apply",patch,src,out],"go":[go,"apply",src,patch,"-v","-o",out],
                             "flips":[flips,"--apply",patch,src,out]}
                    subprocess.run(create[encoder],check=True,capture_output=True,cwd=tmp)
                    subprocess.run(apply[decoder],check=True,capture_output=True,cwd=tmp)
                    if out.read_bytes() != expected:
                        raise ValueError(f"{case} {fmt} {encoder} -> {decoder}")
                    print(case,fmt,encoder,decoder,"ok")


if __name__ == "__main__":
    main()
