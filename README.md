# rvsim

A RISC-V (RV32IM) processor simulator. Goal: run a C program on a chosen hardware design and
show where the cycles go.

## Status
Done: the single-cycle reference, a five-stage pipeline, and an out-of-order core with a
load-store queue.
Next: the cache replacement study.

## The model
* Five stages (IF ID EX MEM WB) with forwarding; one stall after a load whose value is used at once.
* Branches and jumps resolve in EX, so a wrong guess costs 2 cycles.
* Local two-level direction predictor, 64-entry branch target buffer, 8-entry return address stack.
* Multiply takes 3 cycles in EX, divide 20.
* Separate instruction and data caches, **each with its own L1 and L2** (the L2 is not shared).
  L1 1 KiB 2-way, L2 8 KiB 4-way, 16-byte lines, exclusive, round-robin, write-back, no allocation
  on a write miss. An L2 hit costs 10 extra cycles and memory 100, for loads and stores alike
  (unless a write buffer is enabled).
* Options beyond the lab design, all off by default:
  `--write-buffer N` (stores drain one at a time, loads can be forwarded, and ecall and fence
  wait for the buffer to empty), `--write-allocate`, and `--shared-l2` (one L2, sized by `--l2`).
  The buffer updates cache state when a store enters it, and its drains never delay a load that
  does not depend on them, which is slightly optimistic.
* Writing a dirty line back to memory costs nothing.
* Every cycle is charged to one cause and one instruction, so the parts add up to the total.
* ecall and fence wait for older instructions and refetch younger ones.

The default caches are very small, so programs spend much of their time on data misses. Try
`--l1 32 --l2 256`. Cycle counts are for comparing designs, not for predicting a real chip.

## The out-of-order core (`--ooo`)
* Tomasulo's algorithm with a reorder buffer: issue, execute, write result, commit.
* Registers are renamed to reorder buffer entries. A station is held until the result is written.
* Fetch, one decode cycle, then issue. What is produced in one cycle is used from the next.
* A wrong branch guess is repaired when the branch executes; fetch restarts the next cycle.
  The predictor is trained then too, including by branches that are later squashed.
* `--width` sets fetch, issue, result bus and commit, and the number of arithmetic units.
  Multiply is pipelined; divide is not. Cache misses overlap, up to `--mshrs` for loads.
* The loads and stores in the reorder buffer form the load-store queue. A store's address can be
  computed before its data. A store forwards to a younger load that it fully covers, and writes
  the cache at commit. A partly overlapping load waits for the commit.
* `--loads` picks when a load may go ahead of an older store: `strict` (never, the default),
  `wait` (once all older store addresses are known) or `speculate` (at once; if a store then
  turns out to overlap, the load and everything after it are redone).
* Cycle accounting is by commit slot: an unused slot is charged to whatever is holding up the
  oldest instruction, so "waiting on execution" includes dependences.

## Cache replacement
    ./rvsim --cache-study build/matmul-O2.elf                  # every policy, and Belady's optimum
    ./rvsim --ooo --l2-policy drrip --write-allocate build/matmul-O2.elf   # cycles with one policy

By default the hierarchy is the lab's: exclusive, round-robin. `--l2-policy rr|lru|plru|srrip|drrip|duel3|ship`
switches to a non-exclusive L2 (lines are filled into both levels; the L1 stays round-robin and
write-back) with that policy. `--l2-ways` and `--l2` set its shape. `--cache-study` looks at data
accesses in program order and assumes write-allocate. `duel3` is DRRIP's set dueling with LRU as a
third choice, and `ship` predicts reuse from the instruction that asks for the line. Belady's optimum needs the whole access
sequence in advance, so it exists only there.

Defaults: width 1, 64-entry reorder buffer, 16 reservation stations, 1 load per cycle,
8 miss registers, 2 cycles for a load that hits.

## Build and test
Needs a C++20 compiler, make, git, and a RISC-V C compiler: either clang with lld, or Zig,
installed locally with `make zig` (needs Python 3).

    make
    ./rvsim build/sort-O2.elf              # where the cycles went
    ./rvsim --check build/sort-O2.elf      # and compare with the reference
    ./rvsim --l1 32 --l2 256 build/matmul-O2.elf
    make test        # first run downloads the official riscv-tests (pinned commit)

## What the tests check
* The official rv32ui and rv32um instruction tests on the pipeline, compared with the reference
  after every instruction. They use a small replacement environment (`tests/env`) that reports
  results by system call; the privileged tests are not run.
* Hand-computed cycle counts for small cases (`tests/timing`).
* 1000 random programs in 5 hardware settings, compared with the reference.
* The cache options and replacement policies (`tests/cache.cpp`): small cases worked by hand, LRU
  against a plain second version, Belady against an exhaustive search, and no policy beating it.
  The timing model and the cache study must count the same L2 misses.
* The out-of-order core: the official tests and C programs against the reference, 1000 more
  random programs (with late-known addresses, to exercise forwarding and redos), and hand-worked schedules (`tests/ooo_timing.cpp`).
* Each C program, at -O0 and -O2, against the native build.

## Not supported
Floating point, atomics, compressed instructions, CSRs, interrupts, virtual memory, an
operating system, and the C library. Programs get `exit` and `write` system calls only.
