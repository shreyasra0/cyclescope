CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra
RVFLAGS = --target=riscv32 -march=rv32im -mabi=ilp32 -ffreestanding -fno-builtin -nostdlib -static -fuse-ld=lld -Iruntime -Wl,-T,runtime/link.ld
RT = runtime/crt0.S runtime/rt.c

all: rvsim programs
rvsim: src/main.cpp $(wildcard src/*.hpp)
	$(CXX) $(CXXFLAGS) src/main.cpp -o rvsim
build/%-O0.elf: programs/%.c $(RT) runtime/link.ld runtime/rt.h
	@mkdir -p build
	clang $(RVFLAGS) -O0 $(RT) $< -o $@
build/%-O2.elf: programs/%.c $(RT) runtime/link.ld runtime/rt.h
	@mkdir -p build
	clang $(RVFLAGS) -O2 $(RT) $< -o $@
programs: $(patsubst programs/%.c,build/%-O2.elf,$(wildcard programs/*.c))
test: rvsim
	sh tests/run.sh
clean:
	rm -rf rvsim build
.PHONY: all programs test clean
