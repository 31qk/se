#pragma once
// Deterministic hash-based PRNG (SplitMix64). Everything procedural in the
// universe is seeded from a 64-bit value, so the same seed always reproduces
// the same cosmos. Hash helpers turn coordinates/indices into seeds.
#include <cstdint>

namespace se {

inline uint64_t splitmix64(uint64_t& state){
    uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// Mix several integers into one seed (order-dependent). The SplitMix64
// finalizer at the end is required: the combining steps alone leave sibling
// inputs (b vs b+1) differing in only ~4 low bits, which visibly correlates
// any consumer that slices bits straight out of the seed — e.g. the terrain
// noise offsets (system.cpp / planet_render.cpp) gave every planet in a
// system nearly the same continent layout before the finalizer was added.
inline uint64_t hashSeed(uint64_t a, uint64_t b = 0, uint64_t c = 0){
    uint64_t s = a * 0x9E3779B97F4A7C15ull + 0xD1B54A32D192ED03ull;
    s ^= b + 0x9E3779B97F4A7C15ull + (s << 6) + (s >> 2);
    s ^= c + 0x9E3779B97F4A7C15ull + (s << 6) + (s >> 2);
    s = (s ^ (s >> 30)) * 0xBF58476D1CE4E5B9ull;
    s = (s ^ (s >> 27)) * 0x94D049BB133111EBull;
    return s ^ (s >> 31);
}

struct Rng {
    uint64_t state;
    explicit Rng(uint64_t seed = 0x123456789ABCDEFull) : state(seed ? seed : 1) {}

    uint64_t nextU64(){ return splitmix64(state); }

    // Uniform double in [0,1).
    double next(){ return (nextU64() >> 11) * (1.0 / 9007199254740992.0); }
    // Uniform double in [lo,hi).
    double range(double lo, double hi){ return lo + (hi - lo) * next(); }
    // Uniform int in [lo,hi]. A hi < lo call answers lo (instead of the
    // modulo-by-zero UB it used to be); the span math is done in uint64 so
    // extreme bounds cannot signed-overflow.
    int    rangeI(int lo, int hi){
        if(hi <= lo) return lo;
        uint64_t span = (uint64_t)((int64_t)hi - (int64_t)lo) + 1;
        return (int)((int64_t)lo + (int64_t)(nextU64() % span));
    }
    // Bell-shaped via sum of uniforms (Irwin-Hall n=4), cheap and good enough
    // for scatter. NOTE: standard deviation is 0.5, not 1 (multiply by 2 for a
    // unit-ish normal); range is hard-bounded to [-1.73, 1.73].
    double gaussian(){ return (next() + next() + next() + next() - 2.0) * 0.866; }
};

} // namespace se
