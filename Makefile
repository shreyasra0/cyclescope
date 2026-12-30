CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra
RVCC = sh tools/rvcc
RVFLAGS = -mno-relax -ffreestanding -fno-builtin -nostdlib -static -Iruntime -Wl,-T,runtime/link.ld
RT = runtime/crt0.S runtime/rt.c

all: rvsim programs
rvsim: src/main.cpp $(wildcard src/*.hpp)
	$(CXX) $(CXXFLAGS) src/main.cpp -o rvsim
build/%-O0.elf: programs/%.c $(RT) runtime/link.ld runtime/rt.h tools/rvcc
	@mkdir -p build
	$(RVCC) $(RVFLAGS) -O0 $(RT) $< -o $@
build/%-O2.elf: programs/%.c $(RT) runtime/link.ld runtime/rt.h tools/rvcc
	@mkdir -p build
	$(RVCC) $(RVFLAGS) -O2 $(RT) $< -o $@
programs: $(patsubst programs/%.c,build/%-O2.elf,$(wildcard programs/*.c))
test: rvsim
	sh tests/run.sh
bench: all
	sh tools/bench.sh
clean:
	rm -rf rvsim build
zig:
	python3 -m venv .venv
	.venv/bin/pip install -q ziglang==0.14.1
.PHONY: all programs test bench clean zig
