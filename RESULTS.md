# Results and write-up notes

Only measured numbers go here. Programs are built at `-O2` with Zig 0.14.1.

**Hardware unless stated:** five-stage pipeline, branch predictor on, 16-byte lines, L1 2-way,
L2 4-way, separate instruction and data hierarchies, L2 hit +10 cycles, memory +100 cycles,
no write buffer, no allocation on a write miss (both are now options).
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

**Experiments.** Large caches, `-O2`; fewer cycles than the baseline.

| Program | Write-allocate | 8-entry write buffer | Both |
|---|---|---|---|
| Quicksort | 29.4% | 4.9% | 34.2% |
| Matrix multiply | 26.7% | 10.2% | 30.1% |
| Linked list | 51.8% | 3.7% | 55.1% |

**Where write-allocate helps quicksort** (data cache miss cycles):

| Source | Without | With |
|---|---|---|
| The store that fills the array | 2,000,000 | 500,000 |
| Loads | 616,530 | 151,230 |

1. The fill loop misses once per 16-byte line instead of once per 4-byte element.
2. The filled lines are now in the caches, so later loads find them there instead of in memory.

**Why the write buffer alone does little.** The fill loop issues stores faster than memory
finishes them, so the buffer fills and the pipeline waits anyway. Its data cache stall turns
into a "store buffer" stall. With write-allocate, sizes above 4 entries make little difference
for quicksort (4,425,174 cycles at 4 entries, 4,421,155 at 64).

**Conclusion.** The store cost came mainly from the write-miss policy, not from the lack of a
buffer.

## Side result: sharing the L2 made no difference here

With the same L2 size, one shared L2 and separate ones gave identical cycle counts on all three
programs, whose code is tiny. A large change in matrix multiply (30,812,793 to 8,228,733 cycles)
came from growing the data side of the L2 from 8 to 16 KiB, about the size of one of its
matrices, and not from sharing.

## Investigation 3: what can out-of-order execution hide?

Cycles. "Lab" = lab cache sizes, no new options. "Large" = 32/256 KiB, write-allocate, 8-entry
write buffer. Loads wait for all older stores (`--loads strict`).

| Program | Caches | Pipeline | Out-of-order, width 1 | Out-of-order, width 4 |
|---|---|---|---|---|
| Matrix multiply | Lab | 30,812,793 | 6,767,437 | 6,621,123 |
| Matrix multiply | Large | 2,981,336 | 2,143,283 | 896,688 |
| Linked list | Lab | 5,903,063 | 5,738,238 | 5,602,912 |
| Linked list | Large | 711,974 | 711,815 | 708,462 |
| Quicksort | Lab | 9,873,844 | 8,390,926 | 6,952,844 |
| Quicksort | Large | 4,423,589 | 4,771,904 | 3,396,771 |

* **Matrix multiply** gains most. My reading: its load addresses do not depend on earlier loads,
  so misses can overlap.
* **Linked list** barely moves: each load needs the address returned by the one before it.
* **Width-1 out-of-order is slower than the pipeline on quicksort with large caches.** Likely
  causes are the longer path after a wrong guess and loads waiting for stores; not yet measured
  separately.

## Investigation 4: how much is it worth to let loads pass stores?

Out-of-order, width 4, large caches. Cycles.

| Program | Strict | Wait for store addresses | Speculate |
|---|---|---|---|
| Quicksort `-O0` | 12,611,312 | 7,998,332 | 7,066,598 |
| Matrix multiply `-O0` | 8,702,288 | 3,555,942 | 3,540,709 |
| Linked list `-O0` | 2,107,164 | 1,060,078 | 1,056,931 |
| Quicksort `-O2` | 3,396,771 | 3,361,210 | 3,361,209 |
| Matrix multiply `-O2` | 896,688 | 883,080 | 883,049 |
| Linked list `-O2` | 708,462 | 708,437 | 708,437 |

* **At `-O0` the policy matters a great deal** (speculation takes 44% to 59% fewer cycles than
  strict). Variables live on the stack, so stores are constantly followed by loads: quicksort
  forwards about 1.5 million loads when speculating.
* **At `-O2` it barely matters** (at most 1.5%). The compiler keeps values in registers, and
  almost nothing is forwarded.
* **Speculation beats waiting only on quicksort `-O0`** (12% fewer cycles). Elsewhere store
  addresses are known early enough that waiting costs almost nothing.
* **Almost no redos** occurred (one, in the linked list at `-O0`), so these programs do not test
  the cost of guessing wrong. A program that does is still needed.

## Investigation 5: does the replacement policy matter?

**Setup.** A non-exclusive L2 (8 KiB, 8-way, 16-byte lines) behind the 1 KiB L1. `--cache-study`
replays the program's data accesses through each policy and through Belady's optimum, which
knows the future and so gives the fewest misses possible. All programs at `-O2`. `thrash` and
`scan` are synthetic programs written for this question.

L2 misses, as percent above Belady (lower is better):

| Program | Round-robin | LRU | Tree PLRU | SRRIP | DRRIP |
|---|---|---|---|---|---|
| `thrash` (12 KiB sweep) | 170.5 | 170.5 | 170.5 | 170.5 | **19.4** |
| `scan` (table + long reads) | 21.4 | 21.4 | 21.4 | 21.4 | **11.2** |
| Matrix multiply | 79.1 | 79.0 | 79.0 | 77.5 | **9.4** |
| Quicksort | 18.8 | **18.7** | 20.0 | 24.9 | 29.4 |
| Linked list | 20.5 | 20.5 | 20.5 | 63.5 | 64.6 |

Cycles (write-allocate, 8-entry write buffer):

| Program | Pipeline LRU | Pipeline DRRIP | Change | OoO width 4 LRU | OoO DRRIP | Change |
|---|---|---|---|---|---|---|
| `thrash` | 9,605,987 | 5,706,107 | -41% | 4,958,484 | 3,340,725 | -33% |
| `scan` | 14,087,964 | 13,342,944 | -5% | 6,788,132 | 6,288,711 | -7% |
| Matrix multiply | 29,775,766 | 20,167,906 | -32% | 5,538,404 | 4,250,037 | -23% |
| Quicksort | 7,871,836 | 8,178,308 | +4% | 5,028,938 | 5,197,716 | +3% |
| Linked list | 5,248,490 | 6,673,726 | +27% | 5,001,787 | 6,426,846 | +28% |

* **No policy wins everywhere.** DRRIP removes a third of matrix multiply's cycles on the
  pipeline and adds more than a quarter to the linked list.
* **Why the linked list suffers.** Each line holds two nodes, and the traversal order visits
  them about 341 steps apart, then not again until the next pass. SRRIP treats a second use as a
  sign of more to come and protects the line, which by then is dead. Checked by changing one
  rule (a hit no longer promotes the line all the way): SRRIP's misses drop to exactly LRU's.
* **The out-of-order core hides part of the difference.** On matrix multiply DRRIP saves 9.6
  million cycles on the pipeline and 1.3 million on the 4-wide core, because misses overlap.
* The lab's exclusive round-robin hierarchy and a non-exclusive LRU L2 are within 0.1% of each
  other in cycles on matrix multiply and quicksort, and identical on `thrash` and the list
  (4-way L2). The differences above come from the policy, not the change of hierarchy.
* The ranking is the same with a 4-way L2.

### How long a scan can each policy survive?

`scan` with the length of the one-off read varied. The table in use takes 4 of the 8 ways in
each set.

| New lines per set in one scan | LRU | SRRIP | DRRIP |
|---|---|---|---|
| 4 | 1.6 | 1.6 | 3.9 |
| 8 | 34.6 | 1.6 | 2.1 |
| 12 | 26.4 | 1.6 | 2.8 |
| 16 | 21.4 | 21.4 | 11.2 |
| 32 | 12.4 | 12.4 | 4.1 |

LRU loses the table as soon as the table and the scan together exceed the 8 ways. SRRIP keeps it
up to about three times that length, and fails once the scan is long enough to age the table out.

## Investigation 6: can one policy get DRRIP's gains without the linked list's loss?

**Two candidates.** *Three-way dueling* (`duel3`): DRRIP's sample sets, plus a third group that
runs LRU; the other sets follow whichever group misses least. *SHiP*: a table remembers, for each
load or store instruction, whether the lines it brings in get reused, and lines from instructions
whose lines do not are inserted as "reuse far off".

**Predictions, written before running** (percent above Belady, 8-way):
* `duel3` brings the linked list close to LRU (within a few points of 20.5) and stays close to
  DRRIP on `thrash` and matrix multiply, a little worse because more sets are samples.
* SHiP does **not** fix the linked list. It changes where a line is inserted, and the list's
  problem is what a hit does to a line.
* SHiP helps `thrash` and matrix multiply less reliably than DRRIP.

**Results.** L2 misses, percent above Belady (8 KiB, 8-way). `search` (binary searches) and
`hash` (counting by key) were written after both designs were finished, and neither design was
changed afterwards.

| Program | LRU | DRRIP | `duel3` | SHiP |
|---|---|---|---|---|
| `thrash` | 170.5 | 19.4 | 24.3 | **14.3** |
| `scan` | 21.4 | 11.2 | 8.9 | **0.8** |
| Matrix multiply | 79.0 | **9.4** | 11.8 | 32.5 |
| Quicksort | **18.7** | 29.4 | 21.7 | 35.0 |
| Linked list | **20.5** | 64.6 | 24.1 | 88.8 |
| `search` (new) | 63.9 | 54.9 | 63.9 | **53.4** |
| `hash` (new) | 78.3 | 72.3 | 77.2 | **70.9** |

Change in cycles against LRU, out-of-order core of width 4:

| Program | DRRIP | `duel3` | SHiP |
|---|---|---|---|
| `thrash` | -33% | -32% | -36% |
| `scan` | -7% | -6% | -11% |
| Matrix multiply | -23% | -22% | -18% |
| Quicksort | +3% | +1% | +4% |
| Linked list | +28% | +2% | +44% |
| `search` | -3% | 0% | -3% |
| `hash` | 0% | 0% | -1% |
| **Worst case** | **+28%** | **+2%** | **+44%** |

**Predictions against results.** All three held. `duel3` fixes most of the linked list's loss
(24.1 against LRU's 20.5) and keeps nearly all of DRRIP's gain. SHiP makes the list worse, and
loses much of the gain on matrix multiply while beating DRRIP on `thrash` and `scan`.

**Where `duel3` fails: `search`.** It ties LRU although SRRIP and DRRIP do better. Binary search
probes the middle, then quarters, which are power-of-two distances apart, so they fall in the
same cache set: set 0 alone has 38% of the misses. That set is one of the two that `duel3`
reserves for sampling LRU, so it is stuck with LRU whatever wins elsewhere. Its misses there
(17,513 against SRRIP's 15,172) account for the whole gap. Comparing miss counts from different
sample sets assumes the sets behave alike, and with 64 sets they do not. DRRIP's samples have the
same weakness; on this program set 0 happens to sample SRRIP.

**Storage** for the 512-line cache, beyond the data and tags: DRRIP 2 bits per line and one
counter (about 130 bytes); `duel3` also needs LRU order, 5 bits per line (about 320 bytes); SHiP
12 to 13 bits per line and a 1024-entry table (about 1.2 KiB). SHiP was designed for caches
hundreds of times larger, where its table is cheap.

The other two new-program sizes (4 and 16 KiB) give the same overall picture: no policy is best on
both, and all remain far above Belady.

## Simulator speed

How fast the simulator itself runs (`make bench`: three programs, best of three runs each).
Measured on a 2-core Linux machine with GCC `-O2`; other machines and compilers will differ.

| Out-of-order core, million simulated instructions per second | Width 1 | Width 4 |
|---|---|---|
| Before | 1.40 | 1.29 |
| 1. Reorder buffer in one block of memory, not `std::deque` | 1.80 | 1.81 |
| 2. Work lists instead of searching the whole buffer each cycle | 3.56 | 3.44 |

About 2.5 to 2.7 times faster. The pipeline, at about 13 million, was not changed.

The same comparison on a MacBook Air (Apple Silicon, Apple clang):

| Million simulated instructions per second | Before | After | Speed-up |
|---|---|---|---|
| Out-of-order, width 1 | 2.27 | 5.25 | 2.3x |
| Out-of-order, width 4 | 2.29 | 5.24 | 2.3x |
| Pipeline (not changed) | 19.98 | 19.54 | |

* **Found by profiling** (`valgrind --tool=callgrind`): `execute` and the container's indexing
  took most of the time. Each cycle searched all 64 entries several times.
* **Behaviour unchanged:** the full report, with per-function cycle breakdowns, is identical
  before and after for 84 combinations of program and hardware setting.
* **Tried and dropped:** jumping over cycles in which nothing happens. It changed some cycle
  counts, and gained little (about 20% at width 1, nothing at width 4).
* Compiler settings (`-O3`, link-time and profile-guided optimisation) moved the out-of-order
  speed by under 10%. Profile-guided optimisation made the pipeline about 40% faster.

## Investigation 7: fixing the sample sets (`shadow3`)

**Design.** `duel3` compares misses from different sets and locks each sample set to one policy.
`shadow3` keeps extra tag arrays (no data) that run LRU, SRRIP and BRRIP side by side on the
**same** one-in-eight sets, and every real set follows the one with fewest recent misses. The
sampled sets are numbers 3, 11, 19, ..., chosen to leave out set 0, where `search` is busiest.

**Predictions, written before running** (8 KiB 8-way, percent above Belady):
* The linked list stays near LRU (within 5 points of 20.5); `thrash` and matrix multiply are
  within 5 points of `duel3`.
* `search` improves on `duel3`'s 63.9 only if the sampled sets prefer SRRIP even though they
  are quiet ones. Less certain.
* The design is now frozen. The benchmark traces that follow are its fair test.

**Results** (8 KiB 8-way, percent above Belady):

| Program | LRU | DRRIP | `duel3` | `shadow3` |
|---|---|---|---|---|
| `thrash` | 170.5 | 19.4 | 24.3 | **14.5** |
| `scan` | 21.4 | 11.2 | **8.9** | 13.0 |
| Matrix multiply | 79.0 | 9.4 | 11.8 | **7.4** |
| Quicksort | **18.7** | 29.4 | 21.7 | 24.3 |
| Linked list | **20.5** | 64.6 | 24.1 | **20.5** |
| `search` | 63.9 | **54.9** | 63.9 | 55.5 |
| `hash` | 78.3 | 72.3 | 77.2 | **68.2** |

Cycles against LRU on the 4-wide core: `thrash` -35%, matrix multiply -25%, `scan` -1%,
quicksort +1%, linked list 0%, `search` -1%, `hash` 0%.

* The predictions held: the list is level with LRU, `thrash` and matrix multiply beat `duel3`,
  and `search` gains. It is worse than `duel3` on `scan` and quicksort, which was not predicted.
* Its worst case in cycles against LRU is +1.4%, against +2.3% for `duel3` and +28.5% for DRRIP.

**How much the choice of sampled sets matters** (percent above Belady):

| Sampled sets | `search` | `scan` | Other five |
|---|---|---|---|
| every 8th from 3 (chosen) | 55.5 | 13.0 | |
| every 8th from 0 | 50.9 | 13.6 | within 2 points |
| every 8th from 5 | 58.8 | 12.3 | of the chosen |
| every 4th from 1 | 62.2 | 13.0 | setting |
| every 16th from 3 | 60.4 | 9.5 | |

`search` still depends on which sets are sampled, because one set holds so much of its traffic.
The sampling was not changed after seeing this.

**Cost.** For 8 of 64 sets, three tag arrays of 8 entries each: 192 extra tags beside the 512
real ones, a large overhead for a cache this small. In a cache with thousands of sets the same
few dozen sampled sets would be a small fraction.

## Investigation 8: benchmark traces at realistic sizes

**Setup.** ChampSim traces of SPEC programs, data accesses only, through a 32 KiB L1 and a
256 KiB L2 into a 2 MiB 16-way last-level cache; 20 million instructions of warm-up, then 80
million counted. No design has been changed to suit them. Before any trace was run, two sizes
were set for large caches: `shadow3` samples at most 32 sets, and SHiP gets its published
16,384-entry table. Neither changes any result above.

**Predictions, written before running:**
* No policy is best on every trace.
* Belady is far below all of them on traces that miss a lot.
* `shadow3` is within 5% of the better of LRU and DRRIP in misses on every trace.
* SHiP does better here than on the small programs, relative to DRRIP.
* On some traces nothing matters: the data fits, or almost nothing is ever reused.

**Traces.** One region of each of five SPEC CPU 2017 programs, from the public copy at
https://zenodo.org/records/15104056 (`sh tools/traces.sh`).

**Results.** L2 here means the 2 MiB last-level cache. Misses per thousand instructions (MPKI):

| Trace | LRU | DRRIP | `duel3` | `shadow3` | SHiP | Belady |
|---|---|---|---|---|---|---|
| `mcf` | 18.70 | 17.50 | 17.54 | 17.44 | **16.55** | 14.76 |
| `omnetpp` | 10.57 | 10.50 | 10.55 | 10.45 | **10.27** | 7.87 |
| `xalancbmk` | 1.41 | 1.32 | 1.44 | 1.25 | **1.16** | 1.03 |
| `cam4` | 4.34 | 4.10 | 4.41 | 4.35 | **3.61** | 2.15 |
| `wrf` | 0.03 | 0.03 | 0.03 | 0.03 | 0.03 | 0.03 |

Change in misses against LRU:

| Trace | DRRIP | `duel3` | `shadow3` | SHiP | Belady |
|---|---|---|---|---|---|
| `mcf` | -6.4% | -6.2% | -6.7% | -11.5% | -21.1% |
| `omnetpp` | -0.6% | -0.1% | -1.1% | -2.8% | -25.5% |
| `xalancbmk` | -6.1% | +1.9% | -11.5% | -17.4% | -26.9% |
| `cam4` | -5.5% | +1.7% | +0.1% | -16.8% | -50.5% |

**Predictions against results:**

| Prediction | Outcome |
|---|---|
| No policy is best on every trace | **Wrong.** SHiP has the fewest misses on all four where policies differ |
| Belady is far below all of them | Mostly held: 11% to 41% fewer misses than SHiP |
| `shadow3` within 5% of the better of LRU and DRRIP | Held on four; **failed on `cam4`** (5.9% more) |
| SHiP does better here than on the small programs | Held, strongly |
| On some traces nothing matters | Held: `wrf` misses only on first use |

*(Investigation 9 found that part of this difference comes from the line size.)*

**What this changes.** The ranking from the small programs did not carry over. There SHiP was
the worst design on three of the seven; here it is the best. `shadow3`, which looked best on the
small programs, beats DRRIP on three traces and loses to it on `cam4`, and trails SHiP on all.

**Open.** Why `shadow3` stays at LRU's level on `cam4`, where SRRIP does 6% better, is not
known. Unrepresentative sample sets (32 of 2,048) are one possibility, not tested. Why SHiP does
so much better here is also untested: these programs have many more memory instructions to tell
apart than the small ones, which is a plausible reason.

**Limits.** Five programs, one region each. Data accesses only, no write-backs, no prefetcher.
Misses, not cycles.

## Investigation 9: When do small programs give the wrong answer?

Question: the small programs ranked SHiP worst on several workloads, and the SPEC traces
ranked it best. What property of a workload decides this?

Idea to test: SHiP learns per instruction whether a line will be used again. It can only do
better than a policy that ignores instructions if the instruction says something about
reuse. `pc_info` measures that: label each access by whether Belady would keep the line until
its next use, and take the share of wrong guesses that disappear when guessing per
instruction instead of once for the whole program.

Method: the same pipeline for both groups (`--dump-trace` writes a small program's accesses
as a trace). SPEC: one trace per benchmark in the Zenodo record, the first by name, so none
is picked by hand; LLC of 1, 2, 4 and 8 MiB. Averages are over traces with at least 1 miss per
thousand instructions under LRU at 2 MiB. `tools/sweep.py` runs it, `tools/analyze.py`
summarises it.

Predictions. The five-trace results of investigation 8 were already known; no `pc_info`, one
signature run or wider trace set existed yet:

1. On traces where SHiP has at least 5% fewer misses than DRRIP, giving SHiP one signature for
   all accesses loses most (over half) of that lead.
2. Across traces, SHiP's lead over DRRIP rises with `pc_info` (rank correlation 0.5 or more).
3. The small programs where SHiP did badly have lower `pc_info` than the typical SPEC trace.
4. Averaged over the wider set, SHiP still has fewer misses than DRRIP and `shadow3` at every
   cache size.

### Checking the simulator and the setup

**Is the simulator right?** `tools/champsim_check.py` runs the same made-up traces through this
simulator and through ChampSim, at the same cache geometry. LLC misses:

| Trace | Policy | rvsim | ChampSim | Difference |
|---|---|---:|---:|---:|
| loop | LRU | 500000 | 499997 | 0.0% |
| loop | SRRIP | 500000 | 123612 | -75.3% |
| loop | DRRIP | 134665 | 170532 | +26.6% |
| loop | SHiP | 122880 | 122880 | 0.0% |
| scan_hot | LRU | 105786 | 106060 | +0.3% |
| scan_hot | SRRIP | 100382 | 102857 | +2.5% |
| scan_hot | DRRIP | 100836 | 100656 | -0.2% |
| scan_hot | SHiP | 100157 | 100170 | 0.0% |
| uniform | LRU | 250257 | 250022 | -0.1% |
| uniform | SRRIP | 250191 | 244133 | -2.4% |
| uniform | DRRIP | 245092 | 247359 | +0.9% |
| uniform | SHiP | 249790 | 250171 | +0.2% |
| skewed | LRU | 318388 | 320698 | +0.7% |
| skewed | SRRIP | 303608 | 314259 | +3.5% |
| skewed | DRRIP | 303345 | 307416 | +1.3% |
| skewed | SHiP | 297671 | 299541 | +0.6% |
| phases | LRU | 365958 | 367661 | +0.5% |
| phases | SRRIP | 312046 | 204805 | -34.4% |
| phases | DRRIP | 219002 | 220392 | +0.6% |
| phases | SHiP | 247972 | 280081 | +12.9% |

* **LRU agrees within 0.7%**, so the cache geometry and the counting match.
* **SRRIP: a fault in ChampSim** (commit 5f0be14). The SRRIP module has no fill hook, and the
  cache only passes fills on to modules that have one, so a new line is never given its
  starting value. It keeps the evicted line's value and is the next to go. With the hook added,
  `loop` gives 499997 (rvsim 500000) and `phases` 315523 (rvsim 312046). The development branch
  (56f0d18) has an empty fill hook for SRRIP, which by reading the code has the same effect.
* **DRRIP on `loop`: not explained.** The other four traces agree within 1.3%. The gap on a
  pure loop stayed after a longer warm-up.
* **SHiP on `phases`:** ChampSim's SHiP learns from a separate sampler on a few sets; this one
  learns from every set. That is a different design choice, and probably the reason.

**A correction to investigations 5 to 8.** The small programs used 16-byte lines (the lab's
setting); the SPEC traces use 64-byte lines. The same programs, 8 KiB 8-way, changing only the
line size. Change against LRU with 64-byte lines:

| Program | DRRIP | shadow3 | SHiP |
|---|---:|---:|---:|
| thrash | -50% | -58% | -58% |
| scan | -8% | -9% | -17% |
| Matrix multiply | -35% | -38% | -29% |
| Quicksort | +13% | +3% | +6% |
| Linked list | -18% | -21% | -21% |
| search | -7% | -10% | -8% |
| hash | -1% | -2% | -1% |

With 16-byte lines SHiP was the worst of these three on matrix multiply, quicksort and the
linked list. With 64-byte lines that is true only of matrix multiply. The linked list goes from
SHiP's worst case (+57%) to a tie for best (-21%). So much of "small programs misled" was one
setting that differed between the two experiments, which I had not controlled.

**What the instruction address tells.** With the same pipeline for both groups, `pc_info` is
0.98 for `scan`, 0.29 for quicksort and 0.03 or less for the other five. On `scan`, SHiP with
one signature has 47% more misses than LRU instead of 17% fewer: there the address is
everything. On the other six, taking the address away changes little or even helps. A known
weakness of `pc_info`, noticed before the SPEC runs: it counts only changed guesses, so it
reads 0 when instructions differ in how often their lines are reused but all stay below half.

### The wider set: 19 traces, four cache sizes

Data: `results/spec.csv`; `python3 tools/analyze.py` writes `results/summary.md`. 10 traces
have at least 1 MPKI under LRU at 2 MiB. On the other 9 the policies barely differ there.

Misses against LRU, geometric mean of the 10:

| LLC | SRRIP | DRRIP | duel3 | shadow3 | SHiP | SHiP, one signature | Belady |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 MiB | -1.6% | -0.8% | +0.8% | -0.5% | -3.9% | +2.5% | -20.9% |
| 2 MiB | -2.5% | -2.5% | -0.6% | -3.1% | -5.8% | +0.6% | -21.4% |
| 4 MiB | -1.7% | -3.4% | -3.2% | -4.1% | -5.8% | -0.3% | -17.8% |
| 8 MiB | -0.1% | -1.8% | -1.2% | -1.6% | -2.0% | +1.0% | -10.3% |

| Prediction | Outcome |
|---|---|
| 1. One signature loses most of SHiP's lead | Held on 2 of the 3 traces with a lead; on `xalancbmk` most of it stayed |
| 2. The lead rises with `pc_info` (0.5 or more) | **Wrong:** rank correlation 0.10 |
| 3. Small programs where SHiP did badly have low `pc_info` | Held (0.29 or less, SPEC median 0.66), but it explains little given 2 |
| 4. SHiP averages best at every size | Held |

* **SHiP is best on average, not on every trace.** At 2 MiB it has the fewest misses on 5 of
  the 10 (`mcf`, `omnetpp`, `xalancbmk`, `cam4`, `xz`). SRRIP, DRRIP or LRU lead on the others.
  The five traces of investigation 8 suggested otherwise, and its "wrong" prediction, that no
  policy would be best everywhere, holds on the wider set.
* **The instruction address is where SHiP's average gain comes from.** With one signature it
  goes from 5.8% fewer misses than LRU to 0.6% more. Not on every trace: on `roms` it does
  better without the address.
* **Why `pc_info` failed.** It measures whether the address predicts reuse, not whether there
  is anything to gain. On `fotonik3d` it is 0.98, but LRU is already at Belady's limit. A look
  made after seeing the data: SHiP's lead has rank correlation 0.5 with the gap between LRU
  and Belady. With 10 traces that is too weak to claim; it is an idea to test on other traces.
* **`shadow3`** averages second or third best at 2, 4 and 8 MiB and is at most 0.1% worse than
  LRU on any trace at 2 MiB. At 1 MiB it is 17% worse than LRU on `cam4`, so it is not safe
  in general.

Limits: one stretch of 80 million instructions per benchmark, one trace each, 10 traces in the
averages, no prefetcher, misses and not running time.

## Planned investigations

2. **Matrix multiply:** loop order against a bigger cache. Which buys more?
3. **Linked list against array:** the array half of investigation 3.
4. **Benchmark traces:** the frozen designs at realistic sizes (`--trace`).
5. **A program where speculation goes wrong,** and a predictor for which loads should wait.

## Outline of the final write-up

1. What the simulator does, in three sentences, with one example report.
2. How it is checked: official tests, hand-computed cycle counts, random programs, comparison
   with a reference after every instruction.
3. Two or three investigations: question, prediction, measurement, explanation.
4. What came from the coursework and what was added.
5. Limits: not calibrated against real hardware, no operating system or floating point.
