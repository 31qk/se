#pragma once
// Procedural planetary system: a star with planets (and optional moons), each
// wired into the scene graph so the floating-origin renderer can place them
// with full precision. update(t) advances every body along its Kepler orbit.
#include "core/math.h"
#include "scene/scenegraph.h"
#include "universe/orbit.h"
#include <vector>
#include <memory>
#include <string>
#include <cstdint>

namespace se {

struct Body {
    enum class Type { Star, Planet, Moon };
    enum class Surface { GasGiant, Ocean, Desert, Ice, Rock, Lava };

    std::string name;
    Type   type   = Type::Planet;
    Body*  parent = nullptr;
    Node*  node   = nullptr;       // scene-graph node (position lives here)

    double radius = 0.0;           // m
    double mass   = 0.0;           // kg
    double muParent = 0.0;         // G * parent->mass (for orbit evaluation)

    Orbit  orbit;                  // around parent (ignored for the root star)
    double rotationPeriod = 0.0;   // s
    double axialTilt      = 0.0;   // rad
    double spin           = 0.0;   // current rotation angle (rad), set by update()
    uint64_t seed = 0;             // drives surface/cloud generation

    // Appearance
    vec3   color{1,1,1};           // base albedo / star tint / marker colour
    double temperatureK = 0.0;     // stars only
    bool   isGasGiant = false;
    bool   hasAtmosphere = false;
    vec3   atmosphereColor{0.4f,0.6f,1.0f};
    double atmosphereHeight = 0.0; // m above surface
    double cloudTopTempK = 0.0;    // gas giants: 1-bar temperature (drives the dive
                                   // physics in gasgiant.*); 0 for everything else
    double seaLevel = 0.0;         // terrain relief amplitude (m); peak-to-datum scale

    // Terrain shaping (drives the procedural height field; mirrored on the CPU in
    // surfaceRadius() for collision). All dimensionless multipliers in [0,1+].
    float  terrMountain = 0.8f;    // ridged mountain-range amplitude
    float  terrCanyon   = 0.4f;    // depth of carved ravines / canyons
    float  terrWarp     = 0.30f;   // domain-warp strength (meandering features)
    float  terrTerrace  = 0.0f;    // mesa/cliff terracing (0 = smooth, 1 = stepped)

    // Surface palette (drives the planet shader). Heights are in the shader's
    // [-1,1] space: water below waterLevel, snow above snowLevel.
    Surface surface = Surface::Rock;
    vec3   colLow {0.5f,0.5f,0.5f};   // lowland
    vec3   colHigh{0.4f,0.4f,0.4f};   // highland / rock
    vec3   colPeak{0.95f,0.96f,0.98f};// snow / peak
    vec3   colWater{0.05f,0.20f,0.40f};
    float  waterLevel    = -2.0f;     // -2 => no water
    float  snowLevel     =  2.0f;     //  2 => no snow
    float  waterEmissive =  0.0f;     //  1 => lava glow

    // Cloud layer (rendered as a thin shell above the surface).
    bool   hasClouds      = false;
    vec3   cloudColor{1.0f,1.0f,1.0f};
    float  cloudCoverage  = 0.55f;    // higher => fewer clouds
    double cloudHeight    = 0.0;      // m above surface

    // Ring system (gas giants only): a flat, banded annulus lying in the body's
    // equatorial plane (axial tilt). Radii are measured from the body centre.
    bool   hasRings   = false;
    double ringInner  = 0.0;          // m from centre (inner edge)
    double ringOuter  = 0.0;          // m from centre (outer edge)
    vec3   ringColor{0.78f,0.74f,0.66f};
    float  ringOpacity = 0.6f;        // peak alpha of the densest ringlets
    uint64_t ringSeed  = 0;           // drives band structure
};

// A belt of countless small rocky bodies orbiting the star in the system's
// ecliptic (XZ) plane. The parameters live here; the GPU point cloud is built
// lazily by the renderer when the active system changes.
struct AsteroidBelt {
    double inner = 0.0;        // inner radius from the star (m)
    double outer = 0.0;        // outer radius from the star (m)
    double thickness = 0.0;    // vertical spread, ~1 sigma (m)
    int    count = 0;          // number of asteroids
    vec3   color{0.55f,0.50f,0.44f};
    double meanMotion = 0.0;   // rad/s at mid-radius (rigid drift rate)
    uint64_t seed = 0;
};

class System {
public:
    // Build a star + planets (+ moons) under `systemNode`. Deterministic in seed.
    void generate(uint64_t seed, SceneGraph& graph, Node* systemNode);

    // Advance all orbits to absolute simulation time t (seconds).
    void update(double t);

    Body* star() const { return star_; }
    const std::vector<std::unique_ptr<Body>>& bodies() const { return bodies_; }
    const std::vector<AsteroidBelt>& belts() const { return belts_; }

private:
    std::vector<std::unique_ptr<Body>> bodies_;
    std::vector<AsteroidBelt> belts_;
    Body* star_ = nullptr;
};

// Body orientation (axial tilt * spin) — shared by the renderer and collision.
quat bodyOrientation(const Body& b);

// Collision radius along a planet-fixed unit direction: the body radius plus the
// terrain displacement at that point (matches the GPU terrain noise). Gas giants
// and the star return their plain radius.
double surfaceRadius(const Body& b, const dvec3& dirUnitLocal);

} // namespace se
