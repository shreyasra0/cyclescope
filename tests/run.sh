#!/bin/sh
# 1. official RISC-V instruction tests  2. C programs: simulator output against native output
set -e
cd "$(dirname "$0")/.."
PIN=d11abcf43810c3f3abcb3e033d4b7de165cd07e7
if [ ! -d build/riscv-tests ]; then
    mkdir -p build
    git init -q build/riscv-tests
    git -C build/riscv-tests fetch -q --depth 1 https://github.com/riscv-software-src/riscv-tests $PIN
    git -C build/riscv-tests checkout -q FETCH_HEAD
fi
mkdir -p build/isa
pass=0; fail=0
for src in build/riscv-tests/isa/rv32ui/*.S build/riscv-tests/isa/rv32um/*.S; do
    name=$(basename "$(dirname "$src")")-$(basename "$src" .S)
    if clang --target=riscv32 -march=rv32im_zifencei -mabi=ilp32 -mno-relax -nostdlib -static -fuse-ld=lld \
         -Itests/env -Ibuild/riscv-tests/isa/macros/scalar -Wl,-T,runtime/link.ld "$src" -o build/isa/$name \
       && ./rvsim build/isa/$name >/dev/null 2>build/isa/$name.log; then
        pass=$((pass+1))
    else
        fail=$((fail+1)); echo "FAIL $name: $(cat build/isa/$name.log 2>/dev/null)"
    fi
done
echo "instruction tests: $pass passed, $fail failed"
for src in programs/*.c; do
    n=$(basename "$src" .c)
    cc -O2 -Iruntime "$src" -o build/$n.native
    ./build/$n.native > build/$n.expected
    for opt in O0 O2; do
        make -s build/$n-$opt.elf
        ./rvsim build/$n-$opt.elf > build/$n.got 2>build/$n.log
        if cmp -s build/$n.expected build/$n.got; then echo "ok   $n -$opt  $(cat build/$n.log)"
        else echo "FAIL $n -$opt"; fail=$((fail+1)); fi
    done
done
[ $fail -eq 0 ] && echo PASS
