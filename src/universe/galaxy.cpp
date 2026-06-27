#include "universe/galaxy.h"
#include "procedural/rng.h"
#include "procedural/blackbody.h"
#include <cmath>

namespace se {

// Push a colour away from grey to make the Planckian hue read at a glance. s>1
// boosts saturation; the result is clamped back into [0,1].
static vec3 saturate(vec3 c, float s){
    float l = 0.2126f*c.x + 0.7152f*c.y + 0.0722f*c.z;   // perceived luminance
    return vec3{ clampf(l + (c.x - l)*s, 0.f, 1.f),
                 clampf(l + (c.y - l)*s, 0.f, 1.f),
                 clampf(l + (c.z - l)*s, 0.f, 1.f) };
}

// Luminosity power law: a faint majority that melts into a smooth haze plus a
// brighter tail that resolves into points. The floor keeps even the faintest
// star a visible navigation beacon (every star is an enterable system).
static float drawLum(Rng& rng, double brightFloor, double tail){
    return (float)(brightFloor + tail * std::pow(rng.next(), 2.5));
}

const char* galaxyTypeName(GalaxyType t){
    switch(t){
        case GalaxyType::Spiral:       return "spiral";
        case GalaxyType::BarredSpiral: return "barred spiral";
        case GalaxyType::Elliptical:   return "elliptical";
        case GalaxyType::Irregular:    return "irregular";
        case GalaxyType::Lenticular:   return "lenticular";
        default:                       return "galaxy";
    }
}

// Type distribution roughly mirrors the local universe: spirals + barred spirals
// dominate, then ellipticals, then irregulars/lenticulars.
GalaxyType galaxyTypeFromSeed(uint64_t seed){
    Rng rng(hashSeed(seed, 0x6A1A77u));
    double r = rng.next();
    if(r < 0.34) return GalaxyType::Spiral;
    if(r < 0.60) return GalaxyType::BarredSpiral;
    if(r < 0.80) return GalaxyType::Elliptical;
    if(r < 0.92) return GalaxyType::Irregular;
    return GalaxyType::Lenticular;
}

// ---------------------------------------------------------------- generators --
// Each fills `out` with exactly `starCount` stars in the centered-local frame
// (origin = galaxy centre), with per-star planetary-system seeds. Orientation
// and the spatial index are applied afterwards by generate().

static void genSpiral(Rng& rng, std::vector<GalaxyStar>& out, uint64_t seed,
                      int starCount, double R){
    const int    arms       = 4;
    const double armWinding = 5.2;
    const double armSpread  = 0.21;
    const double thickness  = R * 0.013;

    for(int i = 0; i < starCount; i++){
        uint64_t starSeed = hashSeed(seed, (uint64_t)i + 1);
        if(rng.next() < 0.24){
            // Old, warm amber/gold bulge in a flattened (oblate) spheroid.
            double r = std::pow(rng.next(), 2.2) * R * 0.16;
            double u = rng.range(-1, 1), th = rng.range(0, TAU);
            double s = std::sqrt(std::max(0.0, 1 - u * u));
            dvec3 d{ s * std::cos(th), u * 0.42, s * std::sin(th) };
            vec3  col = saturate(starTint(rng.range(2900, 4600)), 1.9f);
            out.push_back({ d * r, col, drawLum(rng, 0.09, 0.8), starSeed });
        } else {
            double t = std::pow(rng.next(), 1.6);
            double r = t * R;
            int    arm = rng.rangeI(0, arms - 1);
            double base = arm * (TAU / arms);
            double angle = base + t * armWinding + rng.gaussian() * armSpread;
            double scatter = R * 0.011 * (0.4 + t);
            double x = r * std::cos(angle) + rng.gaussian() * scatter;
            double z = r * std::sin(angle) + rng.gaussian() * scatter;
            double y = rng.gaussian() * thickness * (1.0 - 0.5 * t);
            bool   hot  = rng.next() < 0.26;
            double temp = hot ? rng.range(9000, 22000) : rng.range(3300, 6800);
            vec3   col  = saturate(starTint(temp), hot ? 2.1f : 1.7f);
            out.push_back({ dvec3{x, y, z}, col,
                            hot ? drawLum(rng, 0.24, 1.5) : drawLum(rng, 0.11, 0.9), starSeed });
        }
    }
}

static void genBarredSpiral(Rng& rng, std::vector<GalaxyStar>& out, uint64_t seed,
                            int starCount, double R){
    const int    arms       = 2;
    const double armWinding = 3.4;     // looser than a grand-design spiral
    const double armSpread  = 0.32;
    const double thickness  = R * 0.013;
    const double barLen     = R * 0.34;

    for(int i = 0; i < starCount; i++){
        uint64_t starSeed = hashSeed(seed, (uint64_t)i + 1);
        double p = rng.next();
        if(p < 0.18){
            // Central bar: elongated along local x, amber/orange old population,
            // tapering toward the tips.
            double along = rng.range(-1, 1);
            double taper = 1.0 - 0.45 * std::fabs(along);
            double x = along * barLen;
            double z = rng.gaussian() * R * 0.085 * taper;
            double y = rng.gaussian() * R * 0.05  * taper;
            vec3   col = saturate(starTint(rng.range(3200, 5500)), 1.9f);
            out.push_back({ dvec3{x, y, z}, col, drawLum(rng, 0.10, 0.7), starSeed });
        } else if(p < 0.30){
            // Warm rounded bulge around the bar centre.
            double r = std::pow(rng.next(), 2.1) * R * 0.12;
            double u = rng.range(-1, 1), th = rng.range(0, TAU);
            double s = std::sqrt(std::max(0.0, 1 - u * u));
            dvec3  d{ s * std::cos(th), u * 0.5, s * std::sin(th) };
            vec3   col = saturate(starTint(rng.range(3500, 5000)), 1.8f);
            out.push_back({ d * r, col, drawLum(rng, 0.09, 0.7), starSeed });
        } else {
            // Arms springing from the two bar ends (base angle 0 / PI).
            double t = std::pow(rng.next(), 1.3);
            double r = barLen + t * (R - barLen);
            int    arm = rng.rangeI(0, arms - 1);
            double base = arm * PI;
            double angle = base + t * armWinding + rng.gaussian() * armSpread;
            double scatter = R * 0.014 * (0.4 + t);
            double x = r * std::cos(angle) + rng.gaussian() * scatter;
            double z = r * std::sin(angle) + rng.gaussian() * scatter;
            double y = rng.gaussian() * thickness * (1.0 - 0.5 * t);
            bool   hot  = rng.next() < 0.22;
            double temp = hot ? rng.range(10000, 24000) : rng.range(4000, 8000);
            vec3   col  = saturate(starTint(temp), hot ? 2.0f : 1.7f);
            out.push_back({ dvec3{x, y, z}, col,
                            hot ? drawLum(rng, 0.22, 1.4) : drawLum(rng, 0.11, 0.9), starSeed });
        }
    }
}

static void genElliptical(Rng& rng, std::vector<GalaxyStar>& out, uint64_t seed,
                          int starCount, double R){
    // Triaxial spheroid of old red/amber stars; no disk, no arms. Strong central
    // concentration (de Vaucouleurs-like) via a steep radial power.
    const double ax = 1.00, ay = 0.62, az = 0.82;   // triaxial axis ratios
    for(int i = 0; i < starCount; i++){
        uint64_t starSeed = hashSeed(seed, (uint64_t)i + 1);
        double r = std::pow(rng.next(), 2.4) * R * 0.62;
        double u = rng.range(-1, 1), th = rng.range(0, TAU);
        double s = std::sqrt(std::max(0.0, 1 - u * u));
        dvec3  d{ s * std::cos(th) * ax, u * ay, s * std::sin(th) * az };
        double temp = clampd(rng.range(2500, 5500), 2500, 5500);
        vec3   col  = saturate(starTint(temp), 1.7f);
        out.push_back({ d * r, col, drawLum(rng, 0.08, 0.55), starSeed });
    }
}

static void genIrregular(Rng& rng, std::vector<GalaxyStar>& out, uint64_t seed,
                         int starCount, double R){
    // Clumpy, asymmetric: scatter star-forming knots through a lumpy halo, with
    // a minority of diffuse field stars. Blue knots dominate (active formation).
    const int nClump = rng.rangeI(26, 50);
    std::vector<dvec3> clump; clump.reserve(nClump);
    for(int c = 0; c < nClump; c++){
        double r = std::pow(rng.next(), 1.2) * R * 0.72;
        double u = rng.range(-1, 1), th = rng.range(0, TAU);
        double s = std::sqrt(std::max(0.0, 1 - u * u));
        clump.push_back(dvec3{ s*std::cos(th)*r, u*r*0.45, s*std::sin(th)*r });
    }
    for(int i = 0; i < starCount; i++){
        uint64_t starSeed = hashSeed(seed, (uint64_t)i + 1);
        dvec3 pos;
        if(rng.next() < 0.18){
            // Diffuse field across the lumpy halo.
            double r = std::pow(rng.next(), 1.3) * R * 0.8;
            double u = rng.range(-1, 1), th = rng.range(0, TAU);
            double s = std::sqrt(std::max(0.0, 1 - u * u));
            pos = dvec3{ s*std::cos(th)*r, u*r*0.4, s*std::sin(th)*r };
        } else {
            const dvec3& c = clump[rng.rangeI(0, nClump - 1)];
            double cr = R * 0.07;
            pos = c + dvec3{ rng.gaussian()*cr, rng.gaussian()*cr*0.7, rng.gaussian()*cr };
        }
        bool   hot  = rng.next() < 0.40;
        double temp = hot ? rng.range(8000, 18000) : rng.range(3000, 6500);
        vec3   col  = saturate(starTint(temp), hot ? 2.1f : 1.7f);
        out.push_back({ pos, col,
                        hot ? drawLum(rng, 0.20, 1.3) : drawLum(rng, 0.10, 0.8), starSeed });
    }
}

static void genLenticular(Rng& rng, std::vector<GalaxyStar>& out, uint64_t seed,
                          int starCount, double R){
    // Large bulge + smooth thin disk, NO spiral arms (a quiescent lens, S0).
    const double thickness = R * 0.006;   // very thin, crisp edge-on band
    for(int i = 0; i < starCount; i++){
        uint64_t starSeed = hashSeed(seed, (uint64_t)i + 1);
        if(rng.next() < 0.36){
            // Prominent oblate bulge, warm/amber old population.
            double r = std::pow(rng.next(), 2.0) * R * 0.28;
            double u = rng.range(-1, 1), th = rng.range(0, TAU);
            double s = std::sqrt(std::max(0.0, 1 - u * u));
            dvec3  d{ s * std::cos(th), u * 0.55, s * std::sin(th) };
            vec3   col = saturate(starTint(rng.range(2800, 5200)), 1.8f);
            out.push_back({ d * r, col, drawLum(rng, 0.09, 0.7), starSeed });
        } else {
            // Featureless disk: random azimuth (no arm winding), cool population.
            double t = std::pow(rng.next(), 1.5);
            double r = t * R;
            double angle = rng.range(0, TAU);
            double scatter = R * 0.006 * (0.4 + t);
            double x = r * std::cos(angle) + rng.gaussian() * scatter;
            double z = r * std::sin(angle) + rng.gaussian() * scatter;
            double y = rng.gaussian() * thickness * (1.0 - 0.5 * t);
            double temp = rng.range(3000, 6200);
            vec3   col  = saturate(starTint(temp), 1.7f);
            out.push_back({ dvec3{x, y, z}, col, drawLum(rng, 0.10, 0.8), starSeed });
        }
    }
}

void Galaxy::generate(uint64_t seed, GalaxyType type, const quat& orientation,
                      int starCount, double radiusMeters){
    radius_      = radiusMeters;
    type_        = type;
    orientation_ = orientation;
    seed_        = seed;
    stars_.clear();
    stars_.reserve(starCount);

    Rng rng(seed ? seed : 1);
    switch(type){
        case GalaxyType::BarredSpiral: genBarredSpiral(rng, stars_, seed, starCount, radiusMeters); break;
        case GalaxyType::Elliptical:   genElliptical  (rng, stars_, seed, starCount, radiusMeters); break;
        case GalaxyType::Irregular:    genIrregular   (rng, stars_, seed, starCount, radiusMeters); break;
        case GalaxyType::Lenticular:   genLenticular  (rng, stars_, seed, starCount, radiusMeters); break;
        case GalaxyType::Spiral:
        default:                       genSpiral      (rng, stars_, seed, starCount, radiusMeters); break;
    }

    // Bake the galaxy's orientation into the star positions (still centered-local,
    // so magnitudes stay galactic and the shader f32 cast keeps its precision).
    for(auto& s : stars_) s.pos = orientation.rotate(s.pos);

    // Build the spatial index and reorder the catalogue to its leaf order, so
    // queries, the starfield vertex buffer and the active-star index all share
    // one consistent numbering (must run after the field is fully populated).
    std::vector<dvec3> positions;
    positions.reserve(stars_.size());
    for(const auto& s : stars_) positions.push_back(s.pos);
    accel_.build(positions);

    const std::vector<int>& perm = accel_.permutation();
    std::vector<GalaxyStar> reordered;
    reordered.reserve(stars_.size());
    for(int idx : perm) reordered.push_back(stars_[idx]);
    stars_.swap(reordered);
}

} // namespace se
