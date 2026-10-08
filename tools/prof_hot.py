#!/usr/bin/env python3
"""Resolve a PSXPORT_PROF host-PC sample file into a per-symbol profile.

hostprof.cpp's own header has promised this tool since it was written ("tools/prof_hot.py does the
symbol mapping with nm, which keeps this file free of any symbol-table parsing"). It did not exist.
Neither did a working profiler: hostprof_init() was compiled but CALLED FROM NOWHERE, so
`PSXPORT_PROF=1` came back from the exit audit as "set for this whole run and NOTHING ever read it".
Both are fixed together, because a profiler with no reader and a reader with no profiler are the same
amount of evidence: none.

This works in host addresses and needs the exact binary that produced the samples. Guest-execution
telemetry belongs to the executor counters rather than this host-symbol profiler.

    tools/prof_hot.py scratch/raw/prof_host.txt scratch/bin/tomba2_port [--top N]

UNRESOLVED SAMPLES ARE REPORTED, NOT HIDDEN. A host PC can land outside every text symbol nm knows
about (PLT stubs, a stripped vendored object, JIT-less trampolines). Folding those into "the nearest
preceding symbol" is how a 20% bucket ends up attributed to `data_start` and read as a hot function.
They get their own line, with the count, so a profile that resolves badly says so.
"""
import argparse
import bisect
import collections
import subprocess
import sys
from pathlib import Path


def load_symbols(binary):
    """Text symbols, sorted by address, with the END of the text region for range checking."""
    out = subprocess.run(["nm", "-C", "--defined-only", "-S", str(binary)],
                         capture_output=True, text=True, check=True).stdout
    syms = []
    for line in out.splitlines():
        parts = line.split(None, 3)
        if len(parts) < 3:
            continue
        # with -S: "addr size type name"; without a size: "addr type name"
        try:
            addr = int(parts[0], 16)
        except ValueError:
            continue
        if len(parts) >= 4 and parts[2] in "tTwW":
            syms.append((addr, int(parts[1], 16), parts[3]))
        elif parts[1] in "tTwW":
            syms.append((addr, 0, parts[2]))
    syms.sort()
    return syms


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("samples", help="PSXPORT_PROF_OUT file (default scratch/raw/prof_host.txt)")
    ap.add_argument("binary", help="the executable that produced them — symbols must match")
    ap.add_argument("--top", type=int, default=25)
    args = ap.parse_args()

    for p in (args.samples, args.binary):
        if not Path(p).is_file():
            print(f"REFUSED: {p} does not exist", file=sys.stderr)
            return 2

    syms = load_symbols(args.binary)
    if not syms:
        print(f"REFUSED: nm found no text symbols in {args.binary} — a stripped binary cannot be "
              f"profiled by symbol", file=sys.stderr)
        return 2
    addrs = [a for a, _, _ in syms]

    # The module map the profiler captured at dump time (`# map lo hi path`). Without it a sample
    # outside the executable can only be called "unresolved", which reads as a hole in the profile
    # instead of "this much time is in the GPU driver".
    modules = []
    with open(args.samples, encoding="utf-8") as sample_file:
        for line in sample_file:
            if line.startswith("# map "):
                _, _, lo, hi, path = line.rstrip("\n").split(" ", 4)
                modules.append((int(lo, 16), int(hi, 16), path))
    modules.sort()
    mod_lo = [m[0] for m in modules]

    def module_index(addr):
        i = bisect.bisect_right(mod_lo, addr) - 1
        return i if (i >= 0 and addr < modules[i][1]) else None

    def module_of(addr):
        i = module_index(addr)
        return modules[i][2].rsplit("/", 1)[-1] if i is not None else None

    # DYNAMIC SYMBOLS OF THE SHARED OBJECTS TOO. "[libc.so.6] 19.6%" is a better answer than
    # "unresolved", but it still is not one you can act on — `memcpy` and `malloc` demand completely
    # different fixes. nm -D gives the exported symbols; the runtime address is the mapping base plus
    # the symbol's file offset, which holds because these are position-independent objects mapped at
    # their first executable segment.
    dyn_cache = {}

    def dyn_symbol(addr):
        i = module_index(addr)
        if i is None:
            return None
        lo, _, path = modules[i]
        if path not in dyn_cache:
            table = []
            # PREFER THE DEBUGINFO when the system can supply it. A stripped distro library exports
            # only its public names, and its hot paths are usually IFUNC-resolved internals that sit
            # nowhere near them — which is why the plain -D table could not name libc's memcpy. Fedora
            # ships debuginfod and it needs no root; if it is unavailable this falls straight back to
            # the dynamic table and simply resolves less.
            src, flag = path, "-D"
            try:
                got = subprocess.run(["debuginfod-find", "debuginfo", path],
                                     check=False, capture_output=True, text=True, timeout=60)
                if got.returncode == 0 and got.stdout.strip():
                    src, flag = got.stdout.strip(), "--defined-only"
            except (OSError, subprocess.SubprocessError):
                src, flag = path, "-D"
            try:
                out = subprocess.run(["nm", "-C", "--defined-only", "-S", "--no-demangle", flag, src]
                                     if flag == "-D" else ["nm", "-C", "--defined-only", "-S", src],
                                     check=False, capture_output=True, text=True, timeout=30).stdout
                for ln in out.splitlines():
                    q = ln.split(None, 3)
                    # Require a SIZE column. Without it there is no way to know whether a sample is
                    # inside the symbol or merely after it, and a shared object is full of gaps.
                    if len(q) >= 4 and q[2] in "tTwWi":
                        try:
                            table.append((int(q[0], 16), int(q[1], 16), q[3]))
                        except ValueError:
                            pass
            except (OSError, subprocess.SubprocessError):
                table = []
            table.sort()
            dyn_cache[path] = (table, [a for a, _, _ in table])
        table, keys = dyn_cache[path]
        if not table:
            return None
        off = addr - lo
        j = bisect.bisect_right(keys, off) - 1
        # STRICTLY INSIDE the symbol's own extent, or no name at all. Falling back to "the nearest
        # preceding export" is how this first reported 15.6% of the frame in libc's
        # `_dl_mcount_wrapper` — a profiling hook that cannot be hot. An honest "[quote removed]" beats a
        # confident wrong function, and libc's real hot paths are IFUNC-resolved so they often are not
        # where the exported name sits.
        if j >= 0 and table[j][1] and off < table[j][0] + table[j][1]:
            return table[j][2]
        return None

    total = 0
    hits = collections.Counter()
    unresolved = 0
    # Set from the first data line: 3 columns = memcensus (bytes), 2 = hostprof (samples).
    unit = "samples"
    with open(args.samples, encoding="utf-8") as sample_file:
        sample_lines = list(sample_file)
    for line in sample_lines:
        if line.startswith("#") or not line.strip():
            continue
        parts = line.split()
        addr = int(parts[0], 16)
        # TWO INPUT SHAPES, ONE RESOLVER. hostprof writes `addr samples`; memcensus (the
        # --wrap=memcpy call-site census) writes `addr calls bytes`. Both ask this tool the same
        # question — turn a host address into a name — so they share it rather than growing a second
        # copy of the symbol/module machinery. With a third column the ranking is BY BYTES, because
        # "which call sites move the bytes" is exactly what that instrument was built to answer.
        if len(parts) >= 3:
            n = int(parts[2])
            unit = "bytes"
        else:
            n = int(parts[1])
        total += n
        i = bisect.bisect_right(addrs, addr) - 1
        if i < 0:
            sym = dyn_symbol(addr)
            mod = module_of(addr) or "unknown module"
            hits[f"[{mod}] {sym}" if sym else f"[{mod}]"] += n
            unresolved += n
            continue
        start, size, name = syms[i]
        # A symbol with a known size bounds its own range; without one, accept only a modest gap so a
        # PC far past the last symbol is not silently credited to it.
        if (size and addr >= start + size) or (not size and addr - start > 0x10000):
            # Outside every symbol of the executable. Name the module AND, where the object exports
            # symbols, the function inside it — "[libc.so.6] __memmove_avx_unaligned_erms" is
            # actionable; "unresolved" is not.
            sym = dyn_symbol(addr)
            mod = module_of(addr) or "unknown module"
            hits[f"[{mod}] {sym}" if sym else f"[{mod}]"] += n
            unresolved += n
            continue
        hits[name] += n

    if total == 0:
        print(f"REFUSED: {args.samples} holds no {unit} — nothing to report", file=sys.stderr)
        return 2

    resolved = total - unresolved
    print(f"# {args.samples}: {total} {unit}, {resolved} resolved ({100*resolved/total:.1f}%), "
          f"{unresolved} unresolved ({100*unresolved/total:.1f}%) over {len(syms)} text symbols")
    if unresolved and unresolved / total > 0.05:
        print(f"# NOTE: {100*unresolved/total:.1f}% of {unit} fell outside every known text symbol. "
              f"Percentages below are of the TOTAL, so they still sum honestly, but a large unresolved "
              f"share means the ranking is incomplete — not that the named functions are cheap.")
    print(f"\n{'%tot':>6}  {unit:>12}  symbol")
    for name, n in hits.most_common(args.top):
        print(f"{100*n/total:6.2f}  {n:12d}  {name}")
    if unresolved:
        print(f"\n{100*unresolved/total:6.2f}  {unresolved:12d}  of the above are outside every text symbol "
              f"(shown as [module]); {len(modules)} executable mapping(s) were captured")
    return 0


if __name__ == "__main__":
    sys.exit(main())
