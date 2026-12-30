19 traces, 10 with at least 1 MPKI under LRU at 2 MiB.
Left out: 600.perlbench_s-1273B, 603.bwaves_s-1080B, 621.wrf_s-575B, 625.x264_s-33B, 631.deepsjeng_s-928B, 638.imagick_s-4128B, 641.leela_s-1052B, 644.nab_s-12459B, 648.exchange2_s-1227B.

**Misses against LRU, geometric mean**

| LLC | srrip | drrip | duel3 | shadow3 | ship | ship1 | belady |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 MiB | -1.6% | -0.8% | +0.8% | -0.5% | -3.9% | +2.5% | -20.9% |
| 2 MiB | -2.5% | -2.5% | -0.6% | -3.1% | -5.8% | +0.6% | -21.4% |
| 4 MiB | -1.7% | -3.4% | -3.2% | -4.1% | -5.8% | -0.3% | -17.8% |
| 8 MiB | -0.1% | -1.8% | -1.2% | -1.6% | -2.0% | +1.0% | -10.3% |

**Each trace at 2 MiB**

| Trace | MPKI (LRU) | DRRIP | shadow3 | SHiP | SHiP, one signature | Belady | pc_info |
|---|---:|---:|---:|---:|---:|---:|---:|
| 605.mcf_s-1152B | 18.70 | -6.4% | -6.7% | -11.5% | -6.5% | -21.1% | 0.84 |
| 607.cactuBSSN_s-2421B | 5.68 | +5.4% | +0.0% | +0.8% | +1.1% | -0.0% | 0.78 |
| 619.lbm_s-2676B | 36.03 | +0.2% | +0.0% | +2.0% | +8.2% | -7.1% | 0.08 |
| 620.omnetpp_s-141B | 10.57 | -0.6% | -1.1% | -2.8% | +3.0% | -25.5% | 0.55 |
| 623.xalancbmk_s-325B | 1.41 | -6.1% | -11.5% | -17.4% | -13.6% | -26.9% | 0.75 |
| 627.cam4_s-490B | 4.34 | -5.5% | +0.1% | -16.8% | -4.7% | -50.5% | 0.57 |
| 628.pop2_s-17B | 3.15 | -2.5% | -3.0% | +0.5% | +21.6% | -12.5% | 0.85 |
| 649.fotonik3d_s-10881B | 15.33 | +4.6% | +0.0% | +2.7% | +23.0% | -0.0% | 0.98 |
| 654.roms_s-1007B | 6.13 | -6.8% | -0.7% | -3.0% | -10.9% | -12.5% | 0.18 |
| 657.xz_s-2302B | 1.59 | -6.9% | -7.4% | -9.7% | -8.0% | -40.7% | 0.03 |

**Predictions**

1. SHiP leads DRRIP by 5% or more on 3 traces; on 2 of them one signature loses over half of that lead. Traces where it does not: 623.xalancbmk_s-325B.
2. Rank correlation of SHiP's lead over DRRIP with pc_info: +0.10 (10 traces; predicted 0.5 or more).
3. pc_info where SHiP did badly: matmul 0.03, sort 0.29, list 0.00; median of the SPEC traces 0.66.
4. SHiP averages fewer misses than DRRIP and shadow3 at: 1 MiB, 2 MiB, 4 MiB, 8 MiB.

**Small programs, same pipeline (8 KiB LLC), against LRU**

| Program | DRRIP | shadow3 | SHiP | SHiP, one signature | pc_info |
|---|---:|---:|---:|---:|---:|
| thrash | -50.5% | -57.6% | -57.7% | -57.7% | 0.00 |
| scan | -7.7% | -9.5% | -16.9% | +47.3% | 0.98 |
| matmul | -36.4% | -41.3% | -26.7% | -34.9% | 0.03 |
| sort | +12.1% | +1.4% | +7.1% | +9.4% | 0.29 |
| list | -18.3% | -20.8% | -21.2% | -21.4% | 0.00 |
| search | -1.9% | -7.4% | -8.3% | -8.2% | 0.01 |
| hash | -1.3% | -1.5% | -1.7% | -1.0% | 0.02 |
