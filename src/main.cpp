#include <cstdio>
#include <exception>
#include "cpu.hpp"
#include "elf.hpp"

int main(int argc, char** argv) {
    if (argc != 2) { std::fprintf(stderr, "usage: rvsim program.elf\n"); return 2; }
    try {
        Cpu cpu;
        cpu.reset(load_elf(argv[1], cpu.mem));
        cpu.run();
        std::fwrite(cpu.output.data(), 1, cpu.output.size(), stdout);
        std::fprintf(stderr, "[%llu instructions, exit code %d]\n", (unsigned long long)cpu.instructions, cpu.exit_code);
        return cpu.exit_code;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "rvsim: %s\n", e.what());
        return 1;
    }
}
