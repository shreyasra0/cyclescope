#!/bin/sh
# 1. official RISC-V instruction tests   2. hand-computed cycle counts
# 3. random programs                     4. C programs against their native output
set -e
cd "$(dirname "$0")/.."
PIN=d11abcf43810c3f3abcb3e033d4b7de165cd07e7
if [ ! -d build/riscv-tests ]; then
    mkdir -p build
    git init -q build/riscv-tests
    git -C build/riscv-tests fetch -q --depth 1 https://github.com/riscv-software-src/riscv-tests $PIN
    git -C build/riscv-tests checkout -q FETCH_HEAD
fi
mkdir -p build/isa build/timing
fail=0
asm() { sh tools/rvcc -mno-relax -nostdlib -static "$@" -Wl,-T,runtime/link.ld; }

pass=0
for src in build/riscv-tests/isa/rv32ui/*.S build/riscv-tests/isa/rv32um/*.S; do
    name=$(basename "$(dirname "$src")")-$(basename "$src" .S)
    # --check: the pipeline is compared with the reference after every instruction
    if asm -Itests/env -Ibuild/riscv-tests/isa/macros/scalar "$src" -o build/isa/$name \
       && ./rvsim --check build/isa/$name >/dev/null 2>build/isa/$name.log \
       && ./rvsim --check --no-predictor build/isa/$name >/dev/null 2>>build/isa/$name.log \
       && ./rvsim --check --write-buffer 4 --write-allocate --shared-l2 build/isa/$name >/dev/null 2>>build/isa/$name.log \
       && ./rvsim --check --ooo build/isa/$name >/dev/null 2>>build/isa/$name.log \
       && ./rvsim --check --ooo --width 4 --write-buffer 8 build/isa/$name >/dev/null 2>>build/isa/$name.log \
       && ./rvsim --check --ooo --width 4 --loads speculate build/isa/$name >/dev/null 2>>build/isa/$name.log \
       && ./rvsim --check --ooo --l2-policy drrip --write-allocate build/isa/$name >/dev/null 2>>build/isa/$name.log; then
        pass=$((pass+1))
    else
        fail=$((fail+1)); echo "FAIL $name: $(cat build/isa/$name.log 2>/dev/null)"
    fi
done
echo "instruction tests: $pass passed"

pass=0
for src in tests/timing/*.S; do
    name=$(basename "$src" .S)
    asm "$src" -o build/timing/$name
    flags=$(sed -n 's/^# flags: //p' "$src")
    ./rvsim --stats $flags build/timing/$name > build/timing/$name.out
    ok=1
    for e in $(sed -n 's/^# expect: //p' "$src"); do
        key=${e%=*}
        case $key in
            cycles) k=cycles ;; useful) k=cause0 ;; loaduse) k=cause1 ;; branch) k=cause2 ;; jump) k=cause3 ;;
            muldiv) k=cause4 ;; icache) k=cause5 ;; dcache) k=cause6 ;; system) k=cause7 ;; start) k=cause8 ;; storebuf) k=cause9 ;;
        esac
        got=$(awk -v k=$k '$1==k {print $2}' build/timing/$name.out)
        [ "$got" = "${e#*=}" ] || { echo "FAIL timing $name: $key expected ${e#*=}, got $got"; ok=0; }
    done
    if [ $ok = 1 ]; then pass=$((pass+1)); else fail=$((fail+1)); fi
done
echo "timing cases: $pass passed"

${CXX:-c++} -std=c++20 -O2 tests/random.cpp -o build/random 2>build/random.log || { cat build/random.log; exit 1; }
./build/random || fail=$((fail+1))
${CXX:-c++} -std=c++20 -O2 tests/cache.cpp -o build/cachetest
./build/cachetest || fail=$((fail+1))
${CXX:-c++} -std=c++20 -O2 tests/trace.cpp -o build/tracetest
./build/tracetest || fail=$((fail+1))
${CXX:-c++} -std=c++20 -O2 tests/ooo_timing.cpp -o build/ooo_timing
./build/ooo_timing || fail=$((fail+1))

for src in programs/*.c; do
    n=$(basename "$src" .c)
    ${CC:-cc} -O2 -Iruntime "$src" -o build/$n.native
    ./build/$n.native > build/$n.expected
    for opt in O0 O2; do
        make -s build/$n-$opt.elf
        if ./rvsim --check --stats build/$n-$opt.elf > build/$n.out 2>build/$n.log \
           && grep -v -e '^cycles' -e '^cause' -e '^l2misses' build/$n.out | cmp -s - build/$n.expected; then
            echo "ok   $n -$opt"
        else echo "FAIL $n -$opt: $(cat build/$n.log)"; fail=$((fail+1)); fi
        ./rvsim --check --stats --write-buffer 8 --write-allocate --shared-l2 build/$n-$opt.elf >/dev/null 2>build/$n.log \
            || { echo "FAIL $n -$opt with the new options: $(cat build/$n.log)"; fail=$((fail+1)); }
        for core in "--ooo" "--ooo --width 4 --write-buffer 8 --write-allocate" "--ooo --width 4 --loads wait" "--ooo --width 4 --loads speculate"; do
            ./rvsim --check --stats $core build/$n-$opt.elf >/dev/null 2>build/$n.log \
                || { echo "FAIL $n -$opt $core: $(cat build/$n.log)"; fail=$((fail+1)); }
        done
    done
done
# the timing model and the trace-driven study must count the same L2 misses
for n in sort matmul list; do
    ./rvsim --cache-study --l2-ways 8 build/$n-O2.elf > build/$n.study
    for pair in lru:LRU srrip:SRRIP drrip:DRRIP duel3:three-way ship:SHiP shadow3:shadow; do
        a=$(./rvsim --stats --l2-ways 8 --write-allocate --l2-policy ${pair%:*} build/$n-O2.elf | awk '$1=="l2misses" {print $2}')
        b=$(awk -v p=${pair#*:} '$1==p {print ($1=="three-way" || $1=="shadow") ? $3 : $2}' build/$n.study)
        [ "$a" = "$b" ] || { echo "FAIL $n ${pair#*:}: pipeline $a misses, study $b"; fail=$((fail+1)); }
    done
done
echo "cache study: compared with the pipeline on 3 programs"
# the comparison must report the same cycles as running each design by itself
./rvsim --ooo --vs "--width 4" --vs "--l2-policy drrip" build/list-O2.elf > build/compare.txt || fail=$((fail+1))
for design in "" "--width 4" "--l2-policy drrip"; do
    c=$(./rvsim --ooo $design build/list-O2.elf | awk '$2=="cycles," {print $1}')
    grep -q " $c " build/compare.txt || { echo "FAIL compare: $c cycles for '$design' not in the table"; fail=$((fail+1)); }
done
if ./rvsim --vs "--nonsense" build/list-O2.elf >/dev/null 2>&1; then echo "FAIL compare: bad design accepted"; fail=$((fail+1)); fi
echo "design comparison: checked"
[ $fail -eq 0 ] && echo PASS
