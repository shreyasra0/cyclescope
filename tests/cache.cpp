// The options added on top of the lab cache.
#include <cstdio>
#include "../src/cache.hpp"

int main() {
    int fails = 0;
    auto check = [&](bool ok, const char* what) { if (!ok) { std::printf("FAIL cache: %s\n", what); ++fails; } };
    const CacheConfig c;   // 1 KiB 2-way L1: addresses 512 apart share a set
    for (bool shared : {false, true}) {
        Cache i(c), d(c, false, shared ? &i : nullptr);
        for (unsigned a : {0u, 512u, 1024u}) i.read(a);          // the third pushes line 0 to L2
        check(d.read(0) == (shared ? Served::L2 : Served::Memory), "data side sees the L2 only when shared");
    }
    {
        Cache no(c), yes(c, true);
        no.write(0); yes.write(0);
        check(no.read(0) == Served::Memory, "no-write-allocate leaves the line out");
        check(yes.read(0) == Served::L1, "write-allocate brings the line in");
    }
    if (!fails) std::printf("cache options: passed\n");
    return fails;
}
