#include "procedural/noise.h"
#include "procedural/rng.h"
#include <cmath>

namespace se {

Noise::Noise(uint64_t seed){
    // Build a permutation of 0..255, shuffled deterministically (Fisher-Yates).
    int p[256];
    for(int i = 0; i < 256; i++) p[i] = i;
    Rng rng(seed ? seed : 1);
    for(int i = 255; i > 0; i--){
        int j = rng.rangeI(0, i);
        int tmp = p[i]; p[i] = p[j]; p[j] = tmp;
    }
    for(int i = 0; i < 512; i++) perm_[i] = p[i & 255];
}

double Noise::grad(int hash, double x, double y, double z){
    int h = hash & 15;
    double u = h < 8 ? x : y;
    double v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
    return ((h & 1) == 0 ? u : -u) + ((h & 2) == 0 ? v : -v);
}

double Noise::perlin(double x, double y, double z) const {
    // The lattice repeats every 256 units, so wrap the inputs first: it leaves
    // in-range values bit-identical and makes huge coordinates well-defined
    // (a bare (int)floor(x) is UB once |x| exceeds 2^31).
    x -= 256.0 * std::floor(x * (1.0 / 256.0));
    y -= 256.0 * std::floor(y * (1.0 / 256.0));
    z -= 256.0 * std::floor(z * (1.0 / 256.0));
    int X = (int)std::floor(x) & 255;
    int Y = (int)std::floor(y) & 255;
    int Z = (int)std::floor(z) & 255;
    x -= std::floor(x); y -= std::floor(y); z -= std::floor(z);
    double u = fade(x), v = fade(y), w = fade(z);

    const int* p = perm_;
    int A  = p[X] + Y,   AA = p[A] + Z,   AB = p[A + 1] + Z;
    int B  = p[X + 1] + Y, BA = p[B] + Z, BB = p[B + 1] + Z;

    auto lrp = [](double t, double a, double b){ return a + t * (b - a); };
    double res =
        lrp(w, lrp(v, lrp(u, grad(p[AA],   x,   y,   z),
                             grad(p[BA],   x-1, y,   z)),
                      lrp(u, grad(p[AB],   x,   y-1, z),
                             grad(p[BB],   x-1, y-1, z))),
               lrp(v, lrp(u, grad(p[AA+1], x,   y,   z-1),
                             grad(p[BA+1], x-1, y,   z-1)),
                      lrp(u, grad(p[AB+1], x,   y-1, z-1),
                             grad(p[BB+1], x-1, y-1, z-1))));
    return res; // already roughly in [-1, 1]
}

double Noise::fbm(double x, double y, double z, int octaves, double lac, double gain) const {
    double sum = 0.0, amp = 1.0, freq = 1.0, norm = 0.0;
    for(int i = 0; i < octaves; i++){
        sum  += amp * perlin(x * freq, y * freq, z * freq);
        norm += amp;
        amp  *= gain;
        freq *= lac;
    }
    return norm > 0 ? sum / norm : 0.0;
}

double Noise::ridged(double x, double y, double z, int octaves, double lac, double gain) const {
    double sum = 0.0, amp = 0.5, freq = 1.0, prev = 1.0, norm = 0.0;
    for(int i = 0; i < octaves; i++){
        double n = 1.0 - std::fabs(perlin(x * freq, y * freq, z * freq));
        n *= n;
        sum  += n * amp * prev;
        prev  = n;
        norm += amp;
        amp  *= gain;
        freq *= lac;
    }
    return norm > 0 ? sum / norm : 0.0;
}

} // namespace se
