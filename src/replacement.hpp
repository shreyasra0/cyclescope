#pragma once
// A set-associative cache level with a choice of replacement policy, and Belady's optimum for
// comparison. Lines are identified by line number (address / line size).
#include <cstdint>
#include <stdexcept>
#include <unordered_map>
#include <vector>

// Lab: the exclusive two-level cache from the cache lab, not handled here.
enum class Policy { Lab, RoundRobin, LRU, TreePLRU, SRRIP, DRRIP, Duel3, SHiP, Shadow3, BRRIP };   // BRRIP: used by Shadow3 only
inline const char* policy_name(Policy p) {
    static const char* n[] = {"lab (exclusive)", "round-robin", "LRU", "tree pseudo-LRU", "SRRIP", "DRRIP", "three-way duel", "SHiP", "shadow duel", "BRRIP"};
    return n[(int)p];
}

class Level {
    struct Line { bool valid = false, dirty = false; uint64_t line = 0; uint64_t used = 0; int rrpv = 3;
                  uint16_t sig = 0; bool reused = false; };   // sig and reused: SHiP only
    unsigned sets_, ways_;
    Policy policy_;
    std::vector<Line> lines_;                 // sets_ x ways_
    std::vector<unsigned> next_;              // round-robin pointer per set
    std::vector<uint64_t> tree_;              // pseudo-LRU bits per set, node 1 is the root
    uint64_t clock_ = 0;
    int psel_ = 512;                          // DRRIP: above the middle means SRRIP is missing more
    unsigned fills_ = 0;
    unsigned group_misses_[3] = {};           // Duel3: recent misses of the LRU, SRRIP and BRRIP leaders
    unsigned signatures_ = 1024;              // 16384 in a large cache, as SHiP was published
    std::vector<uint8_t> reuse_;              // SHiP: 3-bit counter per signature
    // Shadow3: tag arrays running each rule on the sampled sets, and their recent misses
    static constexpr unsigned kEvery = 8, kFirst = 3, kMostSampled = 32;
    std::vector<Level> shadows_;
    unsigned every_ = kEvery, first_ = kFirst;

    // Show the access to the shadows, then answer with the rule all real sets should use.
    int shadow_rule(uint64_t line, unsigned set) {
        if (set % every_ == first_) {
            const uint64_t sampled = sets_ / every_;
            const uint64_t there = line / sets_ * sampled + set / every_;   // same tag, smaller cache
            for (int r = 0; r < 3; r++)
                if (!shadows_[r].access(there, false).hit && ++group_misses_[r] >= 1024)
                    for (unsigned& m : group_misses_) m /= 2;
        }
        int best = 0;
        for (int r = 1; r < 3; r++)
            if (group_misses_[r] < group_misses_[best]) best = r;
        return best;
    }
    uint16_t signature(uint32_t pc) const { return (pc >> 2) % signatures_; }

    // Duel3: the rule this set uses for a miss: 0 = LRU, 1 = SRRIP, 2 = BRRIP
    int rule(unsigned set) {
        const unsigned period = sets_ >= 64 ? 32 : sets_ >= 6 ? sets_ / 2 : 0;
        if (!period) return 0;
        const unsigned k = set % period;
        if (k < 3) {                           // a sample set: count its miss
            if (++group_misses_[k] >= 1024)
                for (unsigned& m : group_misses_) m /= 2;
            return (int)k;
        }
        int best = 0;
        for (int r = 1; r < 3; r++)
            if (group_misses_[r] < group_misses_[best]) best = r;
        return best;
    }

    // DRRIP set dueling: a few sets always use SRRIP, a few always BRRIP, the rest follow
    int leader(unsigned set) const {
        const unsigned period = sets_ >= 64 ? 32 : sets_ >= 4 ? sets_ / 2 : 0;
        if (!period) return 0;
        return set % period == 0 ? 1 : set % period == 1 ? 2 : 0;   // 1 = SRRIP, 2 = BRRIP
    }
    void touch(unsigned set, unsigned way) {
        lines_[set * ways_ + way].used = ++clock_;
        if (policy_ == Policy::TreePLRU) {
            unsigned node = 1, low = 0, size = ways_;
            while (size > 1) {                 // point every bit on the path away from this way
                size /= 2;
                const bool right = way >= low + size;
                if (right) tree_[set] &= ~(1ull << node); else tree_[set] |= 1ull << node;
                node = 2 * node + right;
                if (right) low += size;
            }
        }
    }
    unsigned victim(unsigned set, int duel) {
        Line* s = &lines_[set * ways_];
        for (unsigned w = 0; w < ways_; w++)
            if (!s[w].valid) return w;
        Policy how = policy_;
        if (how == Policy::Duel3 || how == Policy::Shadow3) how = duel == 0 ? Policy::LRU : Policy::SRRIP;
        switch (how) {
            case Policy::RoundRobin: case Policy::Lab: {
                const unsigned w = next_[set];
                next_[set] = (w + 1) % ways_;
                return w;
            }
            case Policy::LRU: {
                unsigned oldest = 0;
                for (unsigned w = 1; w < ways_; w++)
                    if (s[w].used < s[oldest].used) oldest = w;
                return oldest;
            }
            case Policy::TreePLRU: {
                unsigned node = 1, low = 0, size = ways_;
                while (size > 1) {
                    size /= 2;
                    const bool right = tree_[set] >> node & 1;
                    node = 2 * node + right;
                    if (right) low += size;
                }
                return low;
            }
            case Policy::SRRIP: case Policy::DRRIP: case Policy::Duel3: case Policy::SHiP:
            case Policy::Shadow3: case Policy::BRRIP:
                while (true) {                 // first line predicted to be reused furthest away
                    for (unsigned w = 0; w < ways_; w++)
                        if (s[w].rrpv == 3) return w;
                    for (unsigned w = 0; w < ways_; w++) ++s[w].rrpv;
                }
        }
        return 0;
    }
    int insertion_rrpv(unsigned set, int duel, uint16_t sig) {
        if (policy_ == Policy::Duel3 || policy_ == Policy::Shadow3) return duel == 2 && ++fills_ % 32 != 0 ? 3 : 2;
        if (policy_ == Policy::BRRIP) return ++fills_ % 32 == 0 ? 2 : 3;
        if (policy_ == Policy::SHiP) return reuse_[sig] == 0 ? 3 : 2;
        if (policy_ != Policy::DRRIP) return 2;
        const int l = leader(set);
        if (l == 1 && psel_ < 1023) ++psel_;   // a miss in an SRRIP leader
        if (l == 2 && psel_ > 0) --psel_;
        const bool bimodal = l == 2 || (l == 0 && psel_ > 512);
        if (!bimodal) return 2;
        return ++fills_ % 32 == 0 ? 2 : 3;     // BRRIP: nearly always expect no reuse
    }

public:
    struct Result { bool hit = false, wrote_back = false, evicted = false; uint64_t victim = 0; };

    Level(double kib, unsigned ways, unsigned block, Policy policy) : ways_(ways), policy_(policy) {
        const unsigned total = (unsigned)(kib * 1024 / block);
        if (ways_ == 0) ways_ = total;                  // fully associative
        sets_ = total / ways_;
        if (!sets_) throw std::runtime_error("cache has no sets: too many ways for its size");
        if (policy == Policy::TreePLRU && (ways_ & (ways_ - 1) || ways_ > 32))
            throw std::runtime_error("tree pseudo-LRU needs a power of two number of ways, at most 32");
        lines_.resize((size_t)sets_ * ways_);
        next_.resize(sets_);
        tree_.resize(sets_);
        if (sets_ >= 1024) signatures_ = 16384;
        reuse_.assign(signatures_, 1);
        if (policy == Policy::Shadow3) {
            if (sets_ < kEvery) { every_ = 1; first_ = 0; }          // tiny cache: sample every set
            else if (sets_ / kEvery > kMostSampled) every_ = sets_ / kMostSampled;
            for (Policy p : {Policy::LRU, Policy::SRRIP, Policy::BRRIP})
                shadows_.emplace_back(sets_ / every_ * ways_ * block / 1024.0, ways_, block, p);
        }
    }
    unsigned sets() const { return sets_; }
    unsigned ways() const { return ways_; }
    // the way that would be replaced next, and a line's re-reference value: for tests
    int rrpv(unsigned set, unsigned way) const { return lines_[set * ways_ + way].rrpv; }

    bool contains(uint64_t line) const {
        const unsigned set = line % sets_;
        for (unsigned w = 0; w < ways_; w++)
            if (lines_[set * ways_ + w].valid && lines_[set * ways_ + w].line == line) return true;
        return false;
    }
    // Look up a line and fill it on a miss unless allocate is false. pc: the instruction
    // asking, which only SHiP looks at.
    Result access(uint64_t line, bool write, bool allocate = true, uint32_t pc = 0) {
        const unsigned set = line % sets_;
        const int chosen = policy_ == Policy::Shadow3 ? shadow_rule(line, set) : 0;
        for (unsigned w = 0; w < ways_; w++) {
            Line& l = lines_[set * ways_ + w];
            if (l.valid && l.line == line) {
                l.dirty = l.dirty || write;
                l.rrpv = 0;
                l.reused = true;
                if (policy_ == Policy::SHiP && reuse_[l.sig] < 7) ++reuse_[l.sig];
                touch(set, w);
                return {true};
            }
        }
        if (!allocate) return {};
        const int duel = policy_ == Policy::Duel3 ? rule(set) : policy_ == Policy::Shadow3 ? chosen : 0;
        const unsigned w = victim(set, duel);
        Line& l = lines_[set * ways_ + w];
        Result r{false, l.valid && l.dirty, l.valid, l.line};
        if (policy_ == Policy::SHiP && l.valid && !l.reused && reuse_[l.sig] > 0) --reuse_[l.sig];
        const uint16_t sig = signature(pc);
        l = {true, write, line, 0, insertion_rrpv(set, duel, sig), sig, false};
        touch(set, w);
        return r;
    }
    // A dirty line arriving from the level above: it does not count as a use.
    void write_back(uint64_t line) {
        const unsigned set = line % sets_;
        for (unsigned w = 0; w < ways_; w++) {
            Line& l = lines_[set * ways_ + w];
            if (l.valid && l.line == line) l.dirty = true;
        }
    }
};

// Belady's optimum: on a miss in a full set, evict the line whose next use is furthest away.
// It needs the whole access sequence in advance, so it is a limit and not a design.
inline uint64_t belady_misses(const std::vector<uint64_t>& stream, unsigned sets, unsigned ways,
                             size_t count_from = 0, std::vector<uint8_t>* hits = nullptr) {
    if (hits) hits->assign(stream.size(), 0);
    const size_t never = stream.size();
    std::vector<size_t> next(stream.size(), never);
    std::unordered_map<uint64_t, size_t> later;
    for (size_t i = stream.size(); i-- > 0;) {
        auto it = later.find(stream[i]);
        if (it != later.end()) next[i] = it->second;
        later[stream[i]] = i;
    }
    struct Held { uint64_t line; size_t next; };
    std::vector<std::vector<Held>> cache(sets);
    uint64_t misses = 0;
    for (size_t i = 0; i < stream.size(); i++) {
        auto& s = cache[stream[i] % sets];
        bool hit = false;
        for (Held& h : s)
            if (h.line == stream[i]) { h.next = next[i]; hit = true; break; }
        if (hit) { if (hits) (*hits)[i] = 1; continue; }
        misses += i >= count_from;
        if (s.size() < ways) { s.push_back({stream[i], next[i]}); continue; }
        size_t far = 0;
        for (size_t w = 1; w < s.size(); w++)
            if (s[w].next > s[far].next) far = w;
        s[far] = {stream[i], next[i]};
    }
    return misses;
}
