# rvsim

A cycle-level RISC-V (RV32IM) processor simulator written in C++. Give it a C program and a
hardware design, and it shows **where every cycle went**.

It models a five-stage pipeline and an out-of-order core (register renaming, reorder buffer,
load-store queue with speculation), with branch prediction and two levels of cache.

## Main result: what won on small programs did not win on benchmarks

I compared cache replacement policies twice: on small C programs with an 8 KiB cache, and on
SPEC CPU 2017 traces with a 2 MiB cache.

![L2 misses against LRU for three policies, on small programs and on SPEC traces](docs/replacement.png)

* **Small programs:** a design of mine, `shadow3`, was at or near the best on most. It picks
  between LRU and two other policies by trying all three on sample sets.
* **SPEC traces:** SHiP, a published policy, had the fewest misses on every trace where the
  policy mattered, although it was the worst of the three on three of the seven small programs.
* **The lesson:** a design judged only on programs written for the study can look much better
  than it is.

Predictions (including the wrong one), all numbers and limits: [RESULTS.md](RESULTS.md),
investigations 5 to 8.

## Try it
Needs a C++20 compiler, make, git, and a RISC-V C compiler: clang with lld, or Zig, installed
locally with `make zig` (needs Python 3).

    git clone https://github.com/shreyasra0/cyclescope.git && cd cyclescope
    make zig      # only if your compiler cannot target RISC-V (for example Apple clang)
    make
    ./rvsim --ooo --width 4 build/matmul-O2.elf

    6621123 cycles, 1927135 instructions, CPI 3.44, IPC 0.29 (out-of-order, width 4)

    Where the commit slots went
      useful work              7.3%
      waiting on execution     6.7%
      multiply/divide         11.2%
      data cache miss         74.7%
      ...

Compare every replacement policy with the best possible (Belady's optimum):

    ./rvsim --cache-study --l2-ways 8 build/list-O2.elf

Run one design with one policy (the setting behind the chart):

    ./rvsim --ooo --width 4 --loads speculate --write-allocate --write-buffer 8 \
            --l2-ways 8 --l2-policy duel3 build/matmul-O2.elf

Compare several designs, on one program or many. The options given directly are the baseline, and
each `--vs` adds to them:

    ./rvsim --ooo --vs "--width 4" --vs "--width 4 --loads speculate" build/matmul-O2.elf build/list-O2.elf

Study the replacement policies on standard benchmark traces at realistic cache sizes (downloads
several large files into `traces/`):

    sh tools/traces.sh

`make bench` measures how fast the simulator itself runs.

To use your own program, put it in `programs/`, run `make`, and pass `build/<name>-O2.elf`.
Print results with `print_line` from `rt.h`. `./rvsim` with no arguments lists every option.

## How it is checked
`make test` (several minutes; the first run downloads the official tests):

* The official RISC-V integer and multiply/divide tests, on both cores, compared with a simple
  reference simulator after every instruction.
* Cycle counts and schedules worked out by hand for small cases.
* 1000 random programs per core in several hardware settings, against the reference.
* C programs at `-O0` and `-O2`, against the same source built natively.
* Replacement policies against small worked cases; no policy may beat Belady.

## Origin
It grew from my graduate computer architecture labs (NYU ECE 6913): the two-level cache, the
two-level branch predictor, the register file and the structure of the pipeline come from them.
Added beyond the labs: RISC-V and real compiled C, cycle accounting, the write buffer, the
out-of-order core and load-store queue, the replacement policies and study, and the tests.

## Limits
No floating point, atomics, compressed instructions, virtual memory, operating system or C
library, and only one core. It has not been calibrated against real hardware, so use it to
compare designs, not to predict how fast a chip will run.

Details of the model: [MODEL.md](MODEL.md).

## Layout
    src/        the simulator
    programs/   C programs to run on it
    runtime/    start-up code and printing for those programs
    tests/      see "How it is checked"
    tools/      compiler wrapper, chart script
