# Results and write-up notes

Only measured numbers go here. Programs are built at `-O2` with Zig 0.14.1.

**Hardware unless stated:** five-stage pipeline, branch predictor on, 16-byte lines, L1 2-way,
L2 4-way, separate instruction and data hierarchies, L2 hit +10 cycles, memory +100 cycles,
no write buffer, no allocation on a write miss.
**Small** = 1 KiB L1, 8 KiB L2 (lab defaults). **Large** = 32 KiB L1, 256 KiB L2.

## Baseline

| Program | Cycles, small | CPI | Cycles, large | CPI |
|---|---|---|---|---|
| Matrix multiply (64x64) | 30,812,793 | 15.99 | 4,264,633 | 2.21 |
| Linked list (4096 nodes, 20 passes) | 5,903,063 | 10.59 | 1,586,963 | 2.85 |
| Quicksort (20,000 numbers) | 9,873,844 | 2.71 | 6,722,294 | 1.85 |

The two quicksort figures were reproduced on an Apple Silicon Mac.

## What the branch predictor is worth

Extra cycles when it is turned off:

| Program | Small | Large |
|---|---|---|
| Matrix multiply | +1.7% | +12.5% |
| Linked list | +2.9% | +10.8% |
| Quicksort | +5.6% | +8.2% |

The predictor matters more, in relative terms, once memory stops dominating.

## Investigation 1: why is quicksort still 39% data cache with large caches?

**Observation.** 2,632,480 of 6,722,294 cycles were data cache misses, although the 80 KB array
fits in the 256 KiB L2.

**Cause.** 2,000,000 of those cycles come from one store instruction in `main`, the loop that
fills the array: 20,000 stores at 100 cycles each. A write miss does not load the line, and
there is no write buffer, so every store waits for memory.

**Experiments (not run yet).** Add each separately, then both.

| Change | My prediction | Measured |
|---|---|---|
| Write-allocate | | |
| Write buffer | | |
| Both | | |

**Conclusion.** (after the experiments)

## Planned investigations

2. **Matrix multiply:** loop order against a bigger cache. Which buys more?
3. **Linked list against array:** what out-of-order execution can and cannot hide.
4. **Cache replacement:** round-robin, LRU, tree pseudo-LRU, SRRIP, DRRIP and Belady's optimum.
   Needs a non-exclusive L2.
5. **Load scheduling:** strict order, waiting for store addresses, or speculating.

## Outline of the final write-up

1. What the simulator does, in three sentences, with one example report.
2. How it is checked: official tests, hand-computed cycle counts, random programs, comparison
   with a reference after every instruction.
3. Two or three investigations: question, prediction, measurement, explanation.
4. What came from the coursework and what was added.
5. Limits: not calibrated against real hardware, no operating system or floating point.
