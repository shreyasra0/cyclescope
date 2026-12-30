#!/usr/bin/env python3
"""Compare rvsim's trace study with ChampSim on identical made-up traces.

    python3 tools/champsim_check.py DIR

DIR holds four ChampSim builds named champsim_lru, champsim_srrip, champsim_drrip and
champsim_ship, configured with L1D 64 sets x 8 ways, L2 512 x 8 LRU, LLC 2048 x 16, no
prefetchers, and page randomisation switched off (shuffle_pages in src/vmem.cc). Writes
about 2 GB of traces to a temporary folder; takes tens of minutes."""
import os, random, re, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

REC = struct.Struct('<QBB2B4B2Q4Q')
LOADS, FILL, LINES = 600_000, 9, 32768          # LINES: a 2 MiB cache of 64-byte lines
PATTERNS = ['loop', 'scan_hot', 'uniform', 'skewed', 'phases']

def pattern(name, r):
    """Endless (instruction address, line number) pairs."""
    if name == 'loop':                          # a cycle a quarter larger than the cache
        i = 0
        while True:
            yield 0x1000, i % (LINES * 5 // 4); i += 1
    elif name == 'scan_hot':                    # a hot set that fits, mixed with a scan
        fresh = 1 << 20
        while True:
            for _ in range(4):
                yield 0x2000 + 4 * r.randrange(4), r.randrange(LINES // 2)
            yield 0x3000, fresh; fresh += 1
    elif name == 'uniform':                     # random lines from twice the cache
        while True:
            yield 0x4000 + 4 * r.randrange(8), r.randrange(2 * LINES)
    elif name == 'skewed':                      # some lines used far more than others
        while True:
            line = int((8 * LINES) * r.random() ** 3)
            yield 0x5000 + 4 * r.randrange(8), line
    else:                                       # alternates between loop and skewed
        a, b = pattern('loop', r), pattern('skewed', r)
        while True:
            for gen in (a, b):
                for _ in range(50_000):
                    yield next(gen)

def write(name, path):
    """Each load is followed by plain instructions, or ChampSim reports a deadlock."""
    source = pattern(name, random.Random(1))
    filler = b''.join(REC.pack(0x100 + 4 * i, *[0] * 14) for i in range(FILL))
    with open(path, 'wb') as f:
        for _ in range(LOADS):
            pc, line = next(source)
            f.write(REC.pack(pc, *[0] * 10, 0x10000000 + 64 * line, 0, 0, 0) + filler)

def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    builds = os.path.abspath(sys.argv[1])
    rvsim = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'rvsim')
    with tempfile.TemporaryDirectory() as d, ThreadPoolExecutor(os.cpu_count()) as pool:
        print(f'{"trace":9s} {"policy":6s} {"rvsim":>8s} {"ChampSim":>9s} {"diff":>7s}')
        for name in PATTERNS:
            trace = os.path.join(d, name)
            write(name, trace)
            ours = subprocess.run([rvsim, '--trace', trace, '--warmup', '1', '--instructions', '5'],
                                  check=True, capture_output=True, text=True).stdout
            def champsim(policy):
                return subprocess.run([os.path.join(builds, 'champsim_' + policy),
                                       '--warmup-instructions', '1000000',
                                       '--simulation-instructions', '5000000', trace],
                                      check=True, capture_output=True, text=True).stdout
            policies = [('lru', 'LRU'), ('srrip', 'SRRIP'), ('drrip', 'DRRIP'), ('ship', 'SHiP')]
            for (p, label), out in zip(policies, pool.map(champsim, [p for p, _ in policies])):
                a = int(re.search(rf'^\s+{label}\s+(\d+)', ours, re.M).group(1))
                b = int(re.search(r'cpu0->LLC LOAD\s+ACCESS:\s+\d+ HIT:\s+\d+ MISS:\s+(\d+)', out).group(1))
                print(f'{name:9s} {label:6s} {a:8d} {b:9d} {100 * (b / a - 1):+6.1f}%')
            os.remove(trace)

if __name__ == '__main__':
    main()
