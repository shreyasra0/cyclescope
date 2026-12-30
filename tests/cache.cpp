// The cache options added on top of the lab cache, and the replacement policies.
#include <algorithm>
#include <cstdio>
#include <deque>
#include <random>
#include <set>
#include <vector>
#include "../src/cache.hpp"

static int fails = 0;
static void check(bool ok, const char* what) { if (!ok) { std::printf("FAIL cache: %s\n", what); ++fails; } }

// one set of `ways` lines: how many of the accesses miss
static int misses(Policy p, unsigned ways, const std::vector<uint64_t>& stream) {
    Level l(1, ways, 1024 / ways, p);   // 1 KiB with `ways` lines is exactly one set
    int m = 0;
    for (uint64_t x : stream) m += !l.access(x, false).hit;
    return m;
}
// a second, deliberately plain LRU to compare with
static uint64_t plain_lru(const std::vector<uint64_t>& stream, unsigned sets, unsigned ways) {
    std::vector<std::deque<uint64_t>> s(sets);
    uint64_t m = 0;
    for (uint64_t x : stream) {
        auto& q = s[x % sets];
        auto it = std::find(q.begin(), q.end(), x);
        if (it != q.end()) q.erase(it);
        else { ++m; if (q.size() == ways) q.pop_back(); }
        q.push_front(x);
    }
    return m;
}
// fewest misses over every possible choice of victim (one set, small inputs only)
static int best_possible(const std::vector<uint64_t>& s, size_t i, std::set<uint64_t> held, unsigned ways) {
    if (i == s.size()) return 0;
    if (held.count(s[i])) return best_possible(s, i + 1, held, ways);
    if (held.size() < ways) { held.insert(s[i]); return 1 + best_possible(s, i + 1, held, ways); }
    int best = 1 << 20;
    for (uint64_t out : held) {
        auto next = held;
        next.erase(out);
        next.insert(s[i]);
        best = std::min(best, 1 + best_possible(s, i + 1, next, ways));
    }
    return best;
}

int main() {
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
    {
        CacheConfig n = c;
        n.l2_policy = Policy::LRU;
        Cache d(n);
        for (unsigned a : {0u, 512u, 1024u}) d.read(a);          // line 0 leaves L1 but stays in L2
        check(d.read(0) == Served::L2, "non-exclusive L2 keeps lines that L1 holds or held");
    }
    // 2 ways, lines A=0 B=1 C=2 ...: A B A C leaves A and C under LRU, C and B under round-robin
    check(misses(Policy::LRU, 2, {0, 1, 0, 2, 0}) == 3, "LRU keeps the recently used line");
    check(misses(Policy::RoundRobin, 2, {0, 1, 0, 2, 0}) == 4, "round-robin evicts in turn");
    // a loop over 3 lines in 2 ways never hits under LRU
    check(misses(Policy::LRU, 2, {0, 1, 2, 0, 1, 2, 0, 1, 2}) == 9, "LRU thrashes on a loop");
    // 4 ways, two lines in use, then four lines seen once: SRRIP keeps the two, LRU does not
    const std::vector<uint64_t> scan = {0, 1, 0, 1, 10, 11, 12, 13, 0, 1};
    check(misses(Policy::LRU, 4, scan) == 8, "LRU loses the working set to a scan");
    check(misses(Policy::SRRIP, 4, scan) == 6, "SRRIP keeps the working set through a scan");

    // too few sets to take samples: the duel is plain LRU
    check(misses(Policy::Duel3, 4, scan) == misses(Policy::LRU, 4, scan), "duel3 without samples is LRU");
    {
        // SHiP: after instruction 0x100 has brought in lines that were never reused, its lines
        // go in as "far off"; another instruction's still go in as usual
        Level l(1, 4, 256, Policy::SHiP);
        for (uint32_t x = 0; x < 6; x++) l.access(x, false, true, 0x100);
        l.access(20, false, true, 0x100);
        int far = 0, near = 0;
        for (unsigned w = 0; w < 4; w++) far += l.rrpv(0, w) == 3;
        l.access(21, false, true, 0x200);
        for (unsigned w = 0; w < 4; w++) near += l.rrpv(0, w) == 2;
        check(far >= 1 && near >= 1, "SHiP inserts by instruction");
    }
    // shadow3 in one set: the shadows see the same stream, so on a loop bigger than the cache it
    // must end up doing better than LRU, which never hits
    {
        std::vector<uint64_t> loop;
        for (int i = 0; i < 6000; i++) loop.push_back(i % 6);
        check(misses(Policy::LRU, 4, loop) == 6000, "LRU never hits a loop that is too big");
        check(misses(Policy::Shadow3, 4, loop) < 4000, "shadow3 finds the rule that does hit");
        check(misses(Policy::Shadow3, 4, {0, 1, 0, 1, 0, 1}) == 2, "shadow3 hits when everything fits");
    }
    std::mt19937 g(3);
    for (int trial = 0; trial < 300; trial++) {
        std::vector<uint64_t> s(12);
        for (auto& x : s) x = g() % 5;
        const uint64_t opt = belady_misses(s, 1, 3);
        check(opt == (uint64_t)best_possible(s, 0, {}, 3), "Belady equals the exhaustive best");
    }
    for (int trial = 0; trial < 100; trial++) {
        std::vector<uint64_t> s(4000);
        for (auto& x : s) x = g() % (16 + trial);
        const uint64_t opt = belady_misses(s, 4, 4);
        for (Policy p : {Policy::RoundRobin, Policy::LRU, Policy::TreePLRU, Policy::SRRIP, Policy::DRRIP,
                         Policy::Duel3, Policy::SHiP, Policy::Shadow3}) {
            Level l(1, 4, 64, p);                                // 1 KiB, 4-way, 64 B: 4 sets
            uint64_t m = 0;
            for (uint64_t x : s) m += !l.access(x, false).hit;
            check(opt <= m, "no policy beats Belady");
            if (p == Policy::LRU) check(m == plain_lru(s, 4, 4), "LRU matches the plain version");
        }
    }
    if (!fails) std::printf("cache options and replacement policies: passed\n");
    return fails != 0;
}
