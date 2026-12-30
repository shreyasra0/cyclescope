# rvsim

A cycle-level RISC-V (RV32IM) processor simulator written in C++. Give it a C program and a
hardware design, and it shows **where every cycle went**.

It models a five-stage pipeline and an out-of-order core (register renaming, reorder buffer,
load-store queue with speculation), with branch prediction and two levels of cache.

## Main result: SHiP wins on average, through the instruction address

I compared cache replacement policies on 19 SPEC CPU 2017 traces at four cache sizes, and on
small C programs.

![Misses against LRU for three policies, on small programs and on SPEC traces](docs/replacement.png)

* **Average:** SHiP, a published policy, had the fewest misses at every size (5.8% below LRU
  at 2 MiB, over the 10 traces where misses matter).
* **Not everywhere:** at 2 MiB it was best on 5 of those 10.
* **Why it wins:** told that every access comes from one instruction, SHiP loses the whole
  average gain.
* **My design:** `shadow3` averages second or third at 2 MiB and above, but falls well behind
  LRU on one trace at 1 MiB.
* **Two mistakes I found:** the small programs first used a different line size from the
  traces, and conclusions from my first five traces did not all survive nineteen.
* **Checked against ChampSim:** LRU misses agree within 0.7% on made-up traces. The check also
  turned up a fault in ChampSim's SRRIP.

Predictions (including the wrong ones), all numbers and limits: [RESULTS.md](RESULTS.md),
investigations 5 to 9.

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

One trace per benchmark at four cache sizes, with what the instruction address says about
reuse, then a summary (the first command only lists what it would download):

    python3 tools/sweep.py
    python3 tools/sweep.py --run && python3 tools/sweep.py --small && python3 tools/analyze.py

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
    tools/      compiler wrapper, chart, trace and ChampSim check scripts
    results/    measurements written by the scripts
