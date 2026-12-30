#!/bin/sh
# Download five SPEC CPU 2017 traces made for ChampSim and run the replacement study on each.
# The files are large. They go in traces/, which git ignores. Results: traces/results.txt
#   sh tools/traces.sh            all five
#   sh tools/traces.sh NAME...    only these (names as below)
cd "$(dirname "$0")/.." || exit 1
url=https://dpc3.compas.cs.stonybrook.edu/champsim-traces/speccpu
names=${*:-605.mcf_s-1536B 620.omnetpp_s-141B 623.xalancbmk_s-165B 619.lbm_s-2676B 602.gcc_s-1850B}
[ -x ./rvsim ] || { echo "run make first"; exit 1; }
mkdir -p traces
unpack() {
    if command -v xz >/dev/null 2>&1; then xz -dc "$1" 2>/dev/null
    else python3 -c 'import lzma, shutil, sys
try: shutil.copyfileobj(lzma.open(sys.argv[1]), sys.stdout.buffer, 1 << 20)
except BrokenPipeError: sys.stderr.close()' "$1"
    fi
}
for n in $names; do
    f=traces/$n.champsimtrace.xz
    if [ ! -f "$f" ]; then
        echo "downloading $n"
        curl -f -L -C - -o "$f.part" "$url/$n.champsimtrace.xz" && mv "$f.part" "$f" || { echo "could not download $n"; continue; }
    fi
    echo "running $n"
    { echo "== $n"; unpack "$f" | ./rvsim --trace -; } | tee traces/$n.txt
done
cat traces/*B.txt > traces/results.txt
echo "all results are in traces/results.txt"
