#!/usr/bin/env python3
"""Run the replacement study on many traces at several cache sizes. Only the standard library.

    python3 tools/sweep.py            list the traces it would use and their size
    python3 tools/sweep.py --run      download, check and study them, one at a time
    python3 tools/sweep.py --small    the same analysis on the small programs (no download)

One trace per SPEC CPU 2017 benchmark in the Zenodo record, the first by name, so none is
picked by hand. Rows go to results/spec.csv; a trace already there is skipped, so an
interrupted run can simply be started again. Each download is deleted once studied
(--keep to keep it)."""
import argparse, hashlib, json, lzma, os, re, subprocess, sys, tempfile

RECORD = 'https://zenodo.org/api/records/15104056'
SIZES = '2048,1024,4096,8192'
HEADER = 'name,llc_kib,policy,misses,instructions,reach,pcs,pcs90,reused,pc_info\n'
PROGRAMS = ['thrash', 'scan', 'matmul', 'sort', 'list', 'search', 'hash']

def select(listing):
    chosen = {}
    for f in sorted(listing['files'], key=lambda f: f['key']):
        m = re.match(r'(6\d\d\.\w+?)-\d+B\.champsimtrace\.xz$', f['key'])
        if m:
            chosen.setdefault(m.group(1), f)
    return list(chosen.values())

def md5(path):
    h = hashlib.md5()
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()

def study(path, name, extra):
    """Unpack into rvsim, which stops reading when it has enough instructions."""
    with tempfile.TemporaryFile('w+') as out:
        p = subprocess.Popen(['./rvsim', '--trace', '-', '--llc', SIZES, '--csv', name] + extra,
                             stdin=subprocess.PIPE, stdout=out)
        try:
            with lzma.open(path) as f:
                for block in iter(lambda: f.read(1 << 20), b''):
                    p.stdin.write(block)
            p.stdin.close()
        except BrokenPipeError:
            pass
        if p.wait() != 0:
            raise RuntimeError('rvsim failed')
        out.seek(0)
        return out.read()

def small():
    rows = [HEADER]
    with tempfile.TemporaryDirectory() as d:
        for name in PROGRAMS:
            trace = os.path.join(d, name)
            subprocess.run(['./rvsim', '--dump-trace', trace, f'build/{name}-O2.elf'], check=True,
                           capture_output=True)
            rows.append(subprocess.run(
                ['./rvsim', '--trace', trace, '--trace-l1', '1', '--trace-l2', '0', '--llc', '8',
                 '--llc-ways', '8', '--warmup', '0', '--csv', name],
                check=True, capture_output=True, text=True).stdout)
            print('studied', name)
    with open('results/small.csv', 'w') as f:
        f.write(''.join(rows))

def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--run', action='store_true')
    a.add_argument('--small', action='store_true')
    a.add_argument('--keep', action='store_true')
    a.add_argument('--list', help=argparse.SUPPRESS)          # a saved file list, for testing
    args = a.parse_args()
    os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    if not os.path.exists('rvsim'):
        sys.exit('run make first')
    os.makedirs('results', exist_ok=True)
    if args.small:
        return small()
    os.makedirs('traces', exist_ok=True)
    if args.list:
        listing = json.load(open(args.list))
    else:
        print('reading the file list from Zenodo (up to 2 minutes)...', flush=True)
        r = subprocess.run(['curl', '-fsSL', '--max-time', '120', RECORD], capture_output=True, text=True)
        if r.returncode:
            sys.exit(f'could not read the file list from Zenodo: {r.stderr.strip()}')
        listing = json.loads(r.stdout)
    files = select(listing)
    if not files:
        sys.exit('no SPEC CPU 2017 traces in the file list')
    out = 'results/spec.csv'
    done = set()
    if os.path.exists(out):
        done = {line.split(',')[0] for line in open(out)}
    else:
        open(out, 'w').write(HEADER)
    name_of = lambda f: f['key'].replace('.champsimtrace.xz', '')
    todo = [f for f in files if name_of(f) not in done]
    print(f'{len(files)} benchmarks, {len(todo)} still to study:')
    for f in todo:
        print(f'  {name_of(f):28s} {f["size"] / 1e6:7.0f} MB')
    print(f'total download {sum(f["size"] for f in todo) / 1e9:.1f} GB, the largest '
          f'{max((f["size"] for f in todo), default=0) / 1e9:.1f} GB')
    if not args.run:
        print('nothing downloaded; add --run to go ahead')
        return
    failed = []
    for i, f in enumerate(todo, 1):
        name, path = name_of(f), os.path.join('traces', f['key'])
        had = os.path.exists(path)
        print(f'[{i}/{len(todo)}] {name}', flush=True)
        try:
            if not had:
                url = f'https://zenodo.org/records/15104056/files/{f["key"]}?download=1'
                subprocess.run(['curl', '-f', '-L', '-C', '-', '-o', path + '.part', url], check=True)
                os.rename(path + '.part', path)
            if md5(path) != f['checksum'].split(':')[-1]:
                os.remove(path)
                raise RuntimeError('checksum does not match')
            rows = study(path, name, [])
            with open(out, 'a') as o:
                o.write(rows)
            if not had and not args.keep:
                os.remove(path)
        except (OSError, RuntimeError, lzma.LZMAError, subprocess.CalledProcessError) as e:
            print(f'  failed: {e}')
            failed.append(name)
    if failed:
        sys.exit('failed, run again to retry: ' + ' '.join(failed))
    print('done: results/spec.csv')

if __name__ == '__main__':
    main()
