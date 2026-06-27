#pragma once
// Procedural galaxy: a point cloud of stars used for the resolved (near) galaxy.
// Stars are generated in the galaxy's own CENTERED-LOCAL frame (origin at the
// galaxy centre) with the galaxy's orientation baked in, so positions stay at
// galactic magnitude (~5e20 m) and the camera-relative f32 cast in the shaders
// keeps its precision no matter where the galaxy sits in the universe. The
// universe applies the galaxy's centre offset in f64 (see Universe).
#include "core/math.h"
#include "universe/star_octree.h"
#include <vector>
#include <cstdint>

namespace se {

// The five supported morphologies. The seed-driven distribution, colour
// population, diffuse glow and distant sprite all branch on this.
enum class GalaxyType : uint32_t {
    Spiral = 0,
    BarredSpiral,
    Elliptical,
    Irregular,
    Lenticular,
    Count
};

const char* galaxyTypeName(GalaxyType t);
GalaxyType  galaxyTypeFromSeed(uint64_t seed);          // deterministic type pick

struct GalaxyStar {
    dvec3    pos;        // meters, centered-local frame (orientation baked in)
    vec3     color;      // linear RGB tint
    float    luminosity; // relative brightness (drives point size/intensity)
    uint64_t seed;       // deterministic seed for this star's planetary system
};

class Galaxy {
public:
    // Generate `starCount` stars of the given morphology, oriented by
    // `orientation`, in the centered-local frame; then build the spatial index.
    void generate(uint64_t seed, GalaxyType type, const quat& orientation,
                  int starCount, double radiusMeters);

    const std::vector<GalaxyStar>& stars() const { return stars_; }
    double     radius()      const { return radius_; }
    GalaxyType type()        const { return type_; }
    quat       orientation() const { return orientation_; }
    uint64_t   seed()        const { return seed_; }

    // Spatial index over the catalogue (centered-local frame). See StarOctree.
    const StarOctree& accel() const { return accel_; }

private:
    std::vector<GalaxyStar> stars_;
    StarOctree accel_;
    double     radius_ = 0.0;
    GalaxyType type_   = GalaxyType::Spiral;
    quat       orientation_{0,0,0,1};
    uint64_t   seed_   = 0;
};

} // namespace se
