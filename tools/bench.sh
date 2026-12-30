#!/bin/sh
# How fast the simulator itself runs: best of 3, in millions of simulated instructions and
# cycles per second of real time.   usage: sh tools/bench.sh [path to rvsim]
cd "$(dirname "$0")/.." || exit 1
bin=${1:-./rvsim}
python3 - "$bin" <<'PY'
import re, subprocess, sys, time
runs = [("pipeline", [], ["matmul", "sort", "hash"]),
        ("out-of-order, width 1", ["--ooo"], ["matmul", "sort", "hash"]),
        ("out-of-order, width 4", ["--ooo", "--width", "4", "--loads", "speculate"], ["matmul", "sort", "hash"])]
for label, flags, programs in runs:
    instructions = cycles = seconds = 0
    for name in programs:
        best = None
        for _ in range(3):
            start = time.perf_counter()
            out = subprocess.run([sys.argv[1], *flags, f"build/{name}-O2.elf"], capture_output=True, text=True, check=True).stdout
            took = time.perf_counter() - start
            best = took if best is None else min(best, took)
        c, i = map(int, re.search(r"(\d+) cycles, (\d+) instructions", out).groups())
        cycles, instructions, seconds = cycles + c, instructions + i, seconds + best
    print(f"{label:24} {instructions / seconds / 1e6:7.2f} M instructions/s {cycles / seconds / 1e6:8.2f} M cycles/s {seconds:6.2f} s")
PY
