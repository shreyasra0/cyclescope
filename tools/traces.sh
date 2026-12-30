#!/bin/sh
# Download five SPEC CPU 2017 traces made for ChampSim and run the replacement study on each.
# About 2.8 GB, from a public copy on Zenodo: https://zenodo.org/records/15104056
# They go in traces/, which git ignores. Results: traces/results.txt
#   sh tools/traces.sh            all five
#   sh tools/traces.sh NAME...    only these (names as below)
cd "$(dirname "$0")/.." || exit 1
url=https://zenodo.org/records/15104056/files
names=${*:-623.xalancbmk_s-325B 621.wrf_s-575B 627.cam4_s-490B 620.omnetpp_s-141B 605.mcf_s-1152B}
[ -x ./rvsim ] || { echo "run make first"; exit 1; }
mkdir -p traces
# checksums as listed on the Zenodo page
expected() {
    case $1 in
        605.mcf_s-1152B)      echo b2a44b59bbc054008c420de77b17cf42 ;;
        620.omnetpp_s-141B)   echo 6cdf4692ff2aa502299521e85d25601f ;;
        621.wrf_s-575B)       echo 5ec5bd634b05a01564934290ab304a19 ;;
        623.xalancbmk_s-325B) echo 8a7a5e3251cff8233202022d842ac3f2 ;;
        627.cam4_s-490B)      echo 4c8247b1ccf2e60ebb76f37d278009cc ;;
    esac
}
checksum() {
    if command -v md5sum >/dev/null 2>&1; then md5sum "$1" | cut -d' ' -f1; else md5 -q "$1"; fi
}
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
        curl -f -L -C - -o "$f.part" "$url/$n.champsimtrace.xz?download=1" || { echo "could not download $n"; continue; }
        want=$(expected "$n")
        if [ -n "$want" ] && [ "$(checksum "$f.part")" != "$want" ]; then
            echo "$n: the download does not match its checksum; delete $f.part and try again"; continue
        fi
        mv "$f.part" "$f"
    fi
    echo "running $n"
    { echo "== $n"; unpack "$f" | ./rvsim --trace -; } | tee traces/$n.txt
done
if ls traces/*B.txt >/dev/null 2>&1; then
    cat traces/*B.txt > traces/results.txt
    echo "results are in traces/results.txt"
else
    echo "no trace was run"; exit 1
fi
