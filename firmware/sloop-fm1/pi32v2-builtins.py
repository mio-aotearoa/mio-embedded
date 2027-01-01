#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Build compiler-rt's builtins for pi32v2 after LLVM is installed, the same way
# tidelands/pi32v2-llvm's .github/pi32v2/package.py builtins() does: compiler-rt's
# generic builtins, the pi32v2-isa runtime (atomics, sync) and the fast-math
# functions, in lib/clang/*/lib/pi32v2/libclang_rt.builtins.a.
import argparse
import concurrent.futures
import os
import re
import subprocess
from pathlib import Path


def run(*cmd):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    subprocess.run([str(c) for c in cmd], check=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--llvm", type=Path, required=True)
    ap.add_argument("--src", type=Path, required=True)
    ap.add_argument("--isa", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    a = ap.parse_args()

    clang = a.llvm / "bin" / "clang"
    ar = a.llvm / "bin" / "llvm-ar"
    rt = a.src / "compiler-rt" / "lib" / "builtins"
    listing = re.search(r"set\(GENERIC_SOURCES(.*?)\)", (rt / "CMakeLists.txt").read_text(), re.S).group(1)
    jobs = [(rt / f, "", ["-fno-builtin"]) for f in listing.split() if f.endswith(".c")]
    jobs += [(f, "", []) for f in sorted((a.isa / "tools" / "llvm" / "runtime").glob("*.c"))]
    fast = rt / "pi32v2" / "fastmath.c"
    if fast.exists():
        jobs += [
            (fast, "-" + n, ["-mcpu=ac791n", f"-DL_{n}"])
            for n in re.findall(r"^#ifdef L_(\w+)", fast.read_text(), re.M)
        ]
    a.work.mkdir(parents=True, exist_ok=True)

    def compile_(job):
        f, suffix, extra = job
        obj = a.work / (f.parent.name + "-" + f.stem + suffix + ".o")
        run(clang, "--target=pi32v2", "-O2", "-ffreestanding", *extra, "-c", f, "-o", obj)
        return obj

    with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        objs = list(pool.map(compile_, jobs))
    resource = Path(
        subprocess.run(
            [str(clang), "-print-resource-dir"], check=True, capture_output=True, text=True
        ).stdout.strip()
    )
    lib = resource / "lib" / "pi32v2"
    lib.mkdir(parents=True, exist_ok=True)
    out = lib / "libclang_rt.builtins.a"
    out.unlink(missing_ok=True)
    run(ar, "rcs", out, *objs)
    print(f"builtins: {len(objs)} objects in {out}")


if __name__ == "__main__":
    main()
