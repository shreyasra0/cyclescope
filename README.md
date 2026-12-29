# rvsim

A RISC-V (RV32IM) processor simulator. Goal: run a C program on a chosen hardware design and
show where the cycles go.

## Status
Done: the single-cycle reference. It executes programs but does not count cycles yet.
Next: the pipeline, caches and branch predictor; then the out-of-order core; then the
cache replacement study.

## Build and test
Needs a C++20 compiler, make, git, and a RISC-V C compiler: either clang with lld, or Zig,
installed locally with `make zig` (needs Python 3).

    make
    ./rvsim build/sort-O2.elf
    make test        # first run downloads the official riscv-tests (pinned commit)

## What the tests check
* The official rv32ui and rv32um instruction tests, with a small replacement environment
  (`tests/env`) that reports results by system call. The privileged tests are not run.
* Each C program, at -O0 and -O2, prints the same output as the native build.

## Not supported
Floating point, atomics, compressed instructions, CSRs, interrupts, virtual memory, an
operating system, and the C library. Programs get `exit` and `write` system calls only.
