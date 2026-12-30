#pragma once
// Two-level exclusive cache from the cache lab (cachesimulator.cpp): round-robin replacement,
// write-back, no allocation on a write miss. The Cache wrapper at the bottom adapts it to the
// pipeline. Only tags and state are modeled; the data lives in Memory.
#include <memory>
#include <string>
#include <vector>
#include "replacement.hpp"

#define NA 0 // no action
#define RH 1 // read hit
#define RM 2 // read miss
#define WH 3 // Write hit
#define WM 4 // write miss
#define NOWRITEMEM 5 // no write to memory
#define WRITEMEM 6   // write to memory

namespace lab {
using std::vector;

struct CacheBlock
{
    bool valid = false;
    bool dirty = false;
    unsigned int tag = 0;
    vector<unsigned char> data;
};

struct set
{
    vector<CacheBlock> ways;
    int counter = 0;
};

class cache
{
    int blockSizeInBytes = 0;
    vector<set> L1;
    std::shared_ptr<vector<set>> l2_store;   // two caches may share one L2
    vector<set>* L2;

public:
    int memoryState = NOWRITEMEM;
    std::shared_ptr<vector<set>> l2() const { return l2_store; }
    // L2 refers into l2_store, so switching keeps the same vector object and replaces the pointer
    void use_l2(std::shared_ptr<vector<set>> other) { l2_store = other; L2 = l2_store.get(); }

    cache(int L1BlockSize, int L1Associativity, int L1SizeInKiB,
          int L2Associativity, int L2SizeInKiB, std::shared_ptr<vector<set>> shared = nullptr)
        : l2_store(shared ? shared : std::make_shared<vector<set>>()), L2(l2_store.get()){
        blockSizeInBytes = L1BlockSize;

        long long L1TotalBlocks = (long long)L1SizeInKiB * 1024 / blockSizeInBytes;
        int L1NumberOfWays = L1Associativity;
        if (L1Associativity == 0)
        {
            L1NumberOfWays = (int)L1TotalBlocks;
        }
        int L1NumberOfSets = (int)(L1TotalBlocks / L1NumberOfWays);
        L1.resize(L1NumberOfSets);
        for (int setNumber = 0; setNumber < L1NumberOfSets; setNumber++)
        {
            L1[setNumber].ways.resize(L1NumberOfWays);
            for (int wayNumber = 0; wayNumber < L1NumberOfWays; wayNumber++)
            {
                L1[setNumber].ways[wayNumber].data.assign(blockSizeInBytes, 0);
            }
        }
        if (shared) return;
        long long L2TotalBlocks = (long long)L2SizeInKiB * 1024 / blockSizeInBytes;
        int L2NumberOfWays = L2Associativity;
        if (L2Associativity == 0)
        {
            L2NumberOfWays = (int)L2TotalBlocks;
        }
        int L2NumberOfSets = (int)(L2TotalBlocks / L2NumberOfWays);
        L2->resize(L2NumberOfSets);
        for (int setNumber = 0; setNumber < L2NumberOfSets; setNumber++)
        {
            (*L2)[setNumber].ways.resize(L2NumberOfWays);
            for (int wayNumber = 0; wayNumber < L2NumberOfWays; wayNumber++)
            {
                (*L2)[setNumber].ways[wayNumber].data.assign(blockSizeInBytes, 0);
            }
        }
    }

    auto write(auto addr){
                unsigned int address = addr;
        unsigned int blockNumber = address / blockSizeInBytes;
        unsigned int setNumber = blockNumber % L1.size();
        unsigned int tag = blockNumber / L1.size();
        for (int wayNumber = 0; wayNumber < (int)L1[setNumber].ways.size(); wayNumber++)
        {
            if (L1[setNumber].ways[wayNumber].valid == true && L1[setNumber].ways[wayNumber].tag == tag)
            {
                L1[setNumber].ways[wayNumber].dirty = true;
                return (int)WH;
            }
        }
        return (int)WM;
    }

    auto writeL2(auto addr){
                unsigned int address = addr;
        unsigned int blockNumber = address / blockSizeInBytes;
        unsigned int setNumber = blockNumber % L2->size();
        unsigned int tag = blockNumber / L2->size();
        for (int wayNumber = 0; wayNumber < (int)(*L2)[setNumber].ways.size(); wayNumber++)
        {
            if ((*L2)[setNumber].ways[wayNumber].valid == true && (*L2)[setNumber].ways[wayNumber].tag == tag)
            {
                (*L2)[setNumber].ways[wayNumber].dirty = true;
                memoryState = NOWRITEMEM;
                return (int)WH;
            }
        }
        memoryState = WRITEMEM;
        return (int)WM;
    }

    auto readL1(auto addr){
                unsigned int address = addr;
        unsigned int blockNumber = address / blockSizeInBytes;
        unsigned int setNumber = blockNumber % L1.size();
        unsigned int tag = blockNumber / L1.size();
        for (int wayNumber = 0; wayNumber < (int)L1[setNumber].ways.size(); wayNumber++)
        {
            if (L1[setNumber].ways[wayNumber].valid == true && L1[setNumber].ways[wayNumber].tag == tag)
            {
                return (int)RH;
            }
        }
        return (int)RM;
    }

    auto readL2(auto addr){
                unsigned int address = addr;
        unsigned int blockNumber = address / blockSizeInBytes;
        int readState = RM;
        memoryState = NOWRITEMEM;
        CacheBlock requestedBlock;
        requestedBlock.data.assign(blockSizeInBytes, 0);
        unsigned int L2SetNumber = blockNumber % L2->size();
        unsigned int L2Tag = blockNumber / L2->size();
        for (int wayNumber = 0; wayNumber < (int)(*L2)[L2SetNumber].ways.size(); wayNumber++)
        {
            if ((*L2)[L2SetNumber].ways[wayNumber].valid == true && (*L2)[L2SetNumber].ways[wayNumber].tag == L2Tag)
            {
                readState = RH;
                requestedBlock = (*L2)[L2SetNumber].ways[wayNumber];
                (*L2)[L2SetNumber].ways[wayNumber].valid = false;
                (*L2)[L2SetNumber].ways[wayNumber].dirty = false;
                break;
            }
        }
        unsigned int L1SetNumber = blockNumber % L1.size();
        requestedBlock.valid = true;
        requestedBlock.tag = blockNumber / L1.size();
        int emptyWayInL1 = -1;
        for (int wayNumber = 0; wayNumber < (int)L1[L1SetNumber].ways.size(); wayNumber++)
        {
            if (L1[L1SetNumber].ways[wayNumber].valid == false)
            {
                emptyWayInL1 = wayNumber;
                break;
            }
        }

        if (emptyWayInL1 != -1)
        {
            L1[L1SetNumber].ways[emptyWayInL1] = requestedBlock;
        }
        else
        {
            int wayToEvictInL1 = L1[L1SetNumber].counter;
            CacheBlock evictedBlock = L1[L1SetNumber].ways[wayToEvictInL1];
            L1[L1SetNumber].counter = (L1[L1SetNumber].counter + 1) % L1[L1SetNumber].ways.size();
            L1[L1SetNumber].ways[wayToEvictInL1] = requestedBlock;

            unsigned int evictedBlockNumber = evictedBlock.tag * L1.size() + L1SetNumber;
            unsigned int evictedL2SetNumber = evictedBlockNumber % L2->size();
            evictedBlock.tag = evictedBlockNumber / L2->size();

            int emptyWayInL2 = -1;
            for (int wayNumber = 0; wayNumber < (int)(*L2)[evictedL2SetNumber].ways.size(); wayNumber++)
            {
                if ((*L2)[evictedL2SetNumber].ways[wayNumber].valid == false)
                {
                    emptyWayInL2 = wayNumber;
                    break;
                }
            }

            if (emptyWayInL2 != -1)
            {
                (*L2)[evictedL2SetNumber].ways[emptyWayInL2] = evictedBlock;
            }
            else
            {
                int wayToEvictInL2 = (*L2)[evictedL2SetNumber].counter;
                if ((*L2)[evictedL2SetNumber].ways[wayToEvictInL2].dirty == true)
                {
                    memoryState = WRITEMEM;
                }
                (*L2)[evictedL2SetNumber].counter = ((*L2)[evictedL2SetNumber].counter + 1) % (*L2)[evictedL2SetNumber].ways.size();
                (*L2)[evictedL2SetNumber].ways[wayToEvictInL2] = evictedBlock;
            }
        }
        return readState;
    }
};
}  // namespace lab

// ---- new: adapter for the pipeline ----
struct CacheConfig { int block = 16, l1_ways = 2, l1_kib = 1, l2_ways = 4, l2_kib = 8;   // ways 0 = fully associative
                     Policy l2_policy = Policy::Lab; };
enum class Served { L1, L2, Memory };

// Either the lab's exclusive hierarchy, or (with an L2 policy chosen) a non-exclusive one:
// lines are filled into both levels, an L2 hit leaves the line in place, and the L1 stays
// round-robin and write-back.
class Cache {
    lab::cache c_;
    bool allocate_;   // on a write miss, bring the line into L1
    CacheConfig cfg_;
    Level l1_;
    std::shared_ptr<Level> l2_;

    Served hierarchy(unsigned addr, bool write) {
        const uint32_t line = addr / cfg_.block;
        const Level::Result first = l1_.access(line, write, !write || allocate_);
        if (first.wrote_back) l2_->write_back(first.victim);
        if (first.hit) return Served::L1;
        const bool stays_out = write && !allocate_;    // the store goes on to the L2
        return l2_->access(line, stays_out, true, pc).hit ? Served::L2 : Served::Memory;
    }

public:
    uint32_t pc = 0;   // the instruction making the next access (for SHiP)

    // share: a cache whose L2 this one should use instead of its own
    explicit Cache(const CacheConfig& c, bool write_allocate = false, const Cache* share = nullptr)
        : c_(c.block, c.l1_ways, c.l1_kib, c.l2_ways, c.l2_kib, share ? share->c_.l2() : nullptr),
          allocate_(write_allocate), cfg_(c), l1_(c.l1_kib, c.l1_ways, c.block, Policy::RoundRobin),
          l2_(share ? share->l2_
                    : std::make_shared<Level>(c.l2_kib, c.l2_ways, c.block,
                                              c.l2_policy == Policy::Lab ? Policy::LRU : c.l2_policy)) {}
    Served write(unsigned addr) {
        if (cfg_.l2_policy != Policy::Lab) return hierarchy(addr, true);
        if (c_.write(addr) == WH) return Served::L1;
        if (!allocate_) return c_.writeL2(addr) == WH ? Served::L2 : Served::Memory;
        const Served from = c_.readL2(addr) == RH ? Served::L2 : Served::Memory;
        c_.write(addr);   // now present: mark it dirty
        return from;
    }
    void share_l2(const Cache& other) { c_.use_l2(other.c_.l2()); l2_ = other.l2_; }
    Served read(unsigned addr) {
        if (cfg_.l2_policy != Policy::Lab) return hierarchy(addr, false);
        if (c_.readL1(addr) == RH) return Served::L1;
        return c_.readL2(addr) == RH ? Served::L2 : Served::Memory;
    }
};
