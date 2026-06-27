#pragma once
// 3D Perlin gradient noise + fractal variants, seeded deterministically.
// Used on the CPU for terrain/biome generation and as the reference that the
// GPU planet shader mirrors.
#include <cstdint>

namespace se {

class Noise {
public:
    explicit Noise(uint64_t seed = 1);

    double perlin(double x, double y, double z) const;                 // [-1, 1]
    double fbm   (double x, double y, double z, int octaves,
                  double lacunarity = 2.0, double gain = 0.5) const;    // ~[-1, 1]
    double ridged(double x, double y, double z, int octaves,
                  double lacunarity = 2.0, double gain = 0.5) const;    // ~[0, 1]

private:
    int perm_[512];
    static double fade(double t){ return t * t * t * (t * (t * 6 - 15) + 10); }
    static double grad(int hash, double x, double y, double z);
};

} // namespace se
