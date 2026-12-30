#!/usr/bin/env python3
"""Summarise results/spec.csv and results/small.csv, and score the predictions of
RESULTS.md, investigation 9. Writes results/summary.md."""
import collections, csv, math, os, statistics

POLICIES = ['lru', 'srrip', 'drrip', 'duel3', 'shadow3', 'ship', 'ship1', 'belady']

def read(path):
    table = collections.defaultdict(dict)          # (name, size) -> policy -> row
    if os.path.exists(path):
        for r in csv.DictReader(open(path)):
            table[r['name'], int(r['llc_kib'])][r['policy']] = r
    return table

def misses(t, key, p):
    return int(t[key][p]['misses'])

def ranks(xs):
    order = sorted(range(len(xs)), key=xs.__getitem__)
    out = [0.0] * len(xs)
    i = 0
    while i < len(xs):
        j = i
        while j + 1 < len(xs) and xs[order[j + 1]] == xs[order[i]]:
            j += 1
        for k in range(i, j + 1):
            out[order[k]] = (i + j) / 2
        i = j + 1
    return out

def spearman(a, b):
    a, b = ranks(a), ranks(b)
    if len(a) < 3 or len(set(a)) < 2 or len(set(b)) < 2:
        return float('nan')
    return statistics.correlation(a, b) if hasattr(statistics, 'correlation') else pearson(a, b)

def pearson(a, b):
    ma, mb = statistics.mean(a), statistics.mean(b)
    top = sum((x - ma) * (y - mb) for x, y in zip(a, b))
    return top / math.sqrt(sum((x - ma) ** 2 for x in a) * sum((y - mb) ** 2 for y in b))

def main():
    os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    spec, small = read('results/spec.csv'), read('results/small.csv')
    if not spec:
        raise SystemExit('no results/spec.csv: run tools/sweep.py --run first')
    names = sorted({n for n, _ in spec})
    # traces where the cache matters: at least 1 miss per thousand instructions, LRU, 2 MiB
    used = [n for n in names if (n, 2048) in spec and
            1000 * misses(spec, (n, 2048), 'lru') / int(spec[n, 2048]['lru']['instructions']) >= 1]
    out = [f'{len(names)} traces, {len(used)} with at least 1 MPKI under LRU at 2 MiB.',
           'Left out: ' + (', '.join(n for n in names if n not in used) or 'none') + '.', '',
           '**Misses against LRU, geometric mean**', '',
           '| LLC | ' + ' | '.join(POLICIES[1:]) + ' |', '|' + '---:|' * len(POLICIES)]
    means = {}
    for size in sorted({s for _, s in spec}):
        for p in POLICIES[1:]:
            ratios = [max(misses(spec, (n, size), p), 1) / max(misses(spec, (n, size), 'lru'), 1) for n in used]
            means[size, p] = math.exp(sum(map(math.log, ratios)) / len(ratios)) if ratios else float('nan')
        out.append(f'| {size // 1024} MiB | ' + ' | '.join(f'{100 * (means[size, p] - 1):+.1f}%' for p in POLICIES[1:]) + ' |')

    out += ['', '**Each trace at 2 MiB**', '',
            '| Trace | MPKI (LRU) | DRRIP | shadow3 | SHiP | SHiP, one signature | Belady | pc_info |',
            '|---|---:|---:|---:|---:|---:|---:|---:|']
    lead, info, big, lost = [], [], [], []
    for n in used:
        k = (n, 2048)
        base = max(misses(spec, k, 'lru'), 1)
        d, s, one = (misses(spec, k, p) for p in ('drrip', 'ship', 'ship1'))
        pc = float(spec[k]['lru']['pc_info'])
        lead.append((d - s) / max(d, 1))
        info.append(pc)
        if s <= 0.95 * d:
            big.append(n)
            if (one - s) > 0.5 * (d - s):
                lost.append(n)
        cells = ' | '.join(f'{100 * (misses(spec, k, p) / base - 1):+.1f}%' for p in ('drrip', 'shadow3', 'ship', 'ship1', 'belady'))
        out.append(f'| {n} | {1000 * base / int(spec[k]["lru"]["instructions"]):.2f} | {cells} | {pc:.2f} |')

    out += ['', '**Predictions**', '']
    out.append(f'1. SHiP leads DRRIP by 5% or more on {len(big)} traces; on {len(lost)} of them one signature '
               'loses over half of that lead. Traces where it does not: '
               + (', '.join(n for n in big if n not in lost) or 'none') + '.')
    out.append(f'2. Rank correlation of SHiP\'s lead over DRRIP with pc_info: {spearman(info, lead):+.2f} '
               f'({len(used)} traces; predicted 0.5 or more).')
    bad = [n for n in ('matmul', 'sort', 'list') if (n, 8) in small]
    if bad and info:
        out.append('3. pc_info where SHiP did badly: '
                   + ', '.join(f'{n} {float(small[n, 8]["lru"]["pc_info"]):.2f}' for n in bad)
                   + f'; median of the SPEC traces {statistics.median(info):.2f}.')
    wins = [s // 1024 for s in sorted({s for _, s in spec})
            if means[s, 'ship'] < means[s, 'drrip'] and means[s, 'ship'] < means[s, 'shadow3']]
    out.append('4. SHiP averages fewer misses than DRRIP and shadow3 at: '
               + (', '.join(f'{m} MiB' for m in wins) or 'no size') + '.')

    if small:
        out += ['', '**Small programs, same pipeline (8 KiB LLC), against LRU**', '',
                '| Program | DRRIP | shadow3 | SHiP | SHiP, one signature | pc_info |', '|---|---:|---:|---:|---:|---:|']
        for (n, size) in small:
            base = max(misses(small, (n, size), 'lru'), 1)
            cells = ' | '.join(f'{100 * (misses(small, (n, size), p) / base - 1):+.1f}%' for p in ('drrip', 'shadow3', 'ship', 'ship1'))
            out.append(f'| {n} | {cells} | {float(small[n, size]["lru"]["pc_info"]):.2f} |')
    text = '\n'.join(out) + '\n'
    open('results/summary.md', 'w').write(text)
    print(text)

if __name__ == '__main__':
    main()
