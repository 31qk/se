#include "universe/universe.h"
#include "procedural/rng.h"
#include <cmath>

namespace se {

// Uniform random point inside a ball of the given radius (volume-uniform).
static dvec3 randInBall(Rng& rng, double rad){
    double u = rng.range(-1, 1), th = rng.range(0, TAU);
    double s = std::sqrt(std::max(0.0, 1 - u*u));
    double r = std::cbrt(rng.next()) * rad;          // cbrt -> uniform in volume
    return dvec3{ s*std::cos(th), u, s*std::sin(th) } * r;
}

// Random orientation quaternion (uniform-ish axis, full angle).
static quat randOrientation(Rng& rng){
    dvec3 axis{ rng.range(-1,1), rng.range(-1,1), rng.range(-1,1) };
    if(length(axis) < 1e-9) axis = dvec3{0,1,0};
    return quat::fromAxisAngle(normalize(axis), rng.range(0, TAU));
}

// Per-morphology star count for the resolved catalogue. Only the active galaxy
// is ever generated, so a larger count just costs more on-approach (and more
// memory) for that one galaxy. Types not listed use the caller's default.
static int starsForType(GalaxyType t, int dflt){
    switch(t){
        case GalaxyType::Spiral:       return 200000;
        case GalaxyType::BarredSpiral: return 300000;
        case GalaxyType::Elliptical:   return 750000;
        default:                       return dflt;   // irregular, lenticular
    }
}

void Universe::init(uint64_t seed, int galaxyCount, double universeRadius,
                    int starsPerGalaxy, double galaxyRadius){
    galaxies_.clear();
    galaxies_.reserve(std::max(1, galaxyCount));

    // Home galaxy: a spiral at the origin, unrotated, so the camera begins
    // inside it. It uses the base `seed` and a fixed 200k star count; the start
    // star and its planetary system are fully determined by this catalogue
    // (the larger starsPerGalaxy only applies to the other galaxies).
    const int kHomeStars = 200000;
    galaxies_.push_back(GalaxyInfo{ dvec3{0,0,0}, quat{0,0,0,1},
                                    GalaxyType::Spiral, galaxyRadius,
                                    seed, kHomeStars });

    // The rest cluster into a cosmic-web-ish field: a handful of cluster centres
    // with galaxies gaussian-scattered around them, plus a sprinkling of field
    // galaxies spread through the whole volume.
    Rng rng(hashSeed(seed, 0x6C05u));
    const int nClusters = std::max(1, galaxyCount / 30);
    std::vector<dvec3> clusters;
    clusters.reserve(nClusters);
    for(int c = 0; c < nClusters; c++) clusters.push_back(randInBall(rng, universeRadius));
    const double clusterScale = universeRadius * 0.05;

    for(int i = 1; i < galaxyCount; i++){
        dvec3 center;
        if(rng.next() < 0.25){
            center = randInBall(rng, universeRadius);                 // field galaxy
        } else {
            const dvec3& cc = clusters[rng.rangeI(0, nClusters - 1)]; // cluster member
            center = cc + dvec3{ rng.gaussian()*clusterScale,
                                 rng.gaussian()*clusterScale,
                                 rng.gaussian()*clusterScale };
        }
        uint64_t   gseed = hashSeed(seed, (uint64_t)i + 2);
        GalaxyType type  = galaxyTypeFromSeed(gseed);
        double     rad   = galaxyRadius * rng.range(0.45, 1.7);
        galaxies_.push_back(GalaxyInfo{ center, randOrientation(rng), type, rad,
                                        gseed, starsForType(type, starsPerGalaxy) });
    }

    // Build the galaxy-centre octree and reorder the field into its leaf order,
    // so nearest-galaxy queries are O(log N) and the sprite field can frustum-
    // and distance-cull contiguous index ranges — the key to scaling to millions.
    std::vector<dvec3> centers;
    centers.reserve(galaxies_.size());
    for(const auto& g : galaxies_) centers.push_back(g.center);
    galaxyAccel_.build(centers);
    const std::vector<int>& perm = galaxyAccel_.permutation();
    std::vector<GalaxyInfo> reordered;
    reordered.reserve(galaxies_.size());
    for(int idx : perm) reordered.push_back(galaxies_[idx]);
    galaxies_.swap(reordered);

    // Start inside the home galaxy (the spiral at the origin — found by position,
    // since the reorder above moved it off index 0).
    int home = nearestGalaxy(dvec3{0,0,0});
    if(home >= 0) activateGalaxy(home);
}

int Universe::nearestGalaxy(const dvec3& p) const {
    // O(log N) octree descent (index space matches galaxies_, which was reordered
    // to the octree's leaf order in init()).
    return galaxyAccel_.nearest(p);
}

int Universe::nearestStar(const dvec3& pUniverse) const {
    if(activeGalaxy_ < 0) return -1;
    // Query in the active galaxy's centered-local frame.
    return galaxy_.accel().nearest(pUniverse - galaxies_[activeGalaxy_].center);
}

void Universe::activateGalaxy(int index){
    const GalaxyInfo& g = galaxies_[index];
    galaxy_.generate(g.seed, g.type, g.orientation, g.starCount, g.radius);
    activeGalaxy_ = index;
    // Anchor frame at the galaxy centre. Everything inside the galaxy (the
    // camera between systems, active-system nodes) hangs off this node, so
    // their offsets stay galaxy-scale. Without it, a camera in a galaxy ~1e24 m
    // from the origin holds a root-relative position whose f64 resolution is
    // ~1e8 m — movement below ~100x lightspeed would not change the position
    // at all and flight would freeze.
    galaxyNode_ = graph_.createNode("Galaxy", graph_.root(), g.center);
}

void Universe::deactivateGalaxy(Camera& cam){
    if(active_) deactivate(cam);     // tear the active system down first (rebases cam)
    cam.rebaseTo(graph_.root());     // leave the galaxy frame before it is freed
    if(galaxyNode_) graph_.destroyNode(galaxyNode_);
    galaxyNode_   = nullptr;
    activeGalaxy_ = -1;
    galaxy_ = Galaxy{};              // free the ~200k-star catalogue
}

void Universe::activate(int index){
    const GalaxyStar& s = galaxy_.stars()[index];
    // Child of the galaxy anchor: the star offset is galaxy-local (<= ~1e21 m),
    // so the system's placement keeps full precision anywhere in the universe.
    activeNode_  = graph_.createNode("System", galaxyNode_, s.pos);
    active_      = std::make_unique<System>();
    active_->generate(s.seed, graph_, activeNode_);
    // The system's star IS this catalog star: adopt its colour so the emissive
    // sphere, the glow, and the background starfield point all match exactly.
    if(active_->star()) active_->star()->color = s.color;
    activeIndex_ = index;
}

void Universe::deactivate(Camera& cam){
    // Camera may be parented inside the system; move it out (preserving world
    // position) before the subtree is freed. The galaxy anchor keeps the
    // camera's coordinates galaxy-scale rather than universe-scale.
    cam.rebaseTo(galaxyNode_ ? galaxyNode_ : graph_.root());
    active_.reset();
    if(activeNode_) graph_.destroyNode(activeNode_);
    activeNode_  = nullptr;
    activeIndex_ = -1;
}

void Universe::update(Camera& cam, double t){
    dvec3 camWorld = SceneGraph::relativePosition(graph_.root(), cam.ref) + cam.posRelRef;

    // --- Level 1: galaxy ----------------------------------------------------
    if(activeGalaxy_ >= 0){
        double leave = galaxies_[activeGalaxy_].radius * galaxyDeactivateMul_;
        if(length(galaxies_[activeGalaxy_].center - camWorld) > leave)
            deactivateGalaxy(cam);
    }
    if(activeGalaxy_ < 0){
        int g = nearestGalaxy(camWorld);
        if(g >= 0 && length(galaxies_[g].center - camWorld) < galaxies_[g].radius * galaxyActivateMul_)
            activateGalaxy(g);
    }

    // --- Level 2: star system (within the active galaxy) --------------------
    if(activeIndex_ >= 0){
        if(length(starPos(activeIndex_) - camWorld) > deactivateR_)
            deactivate(cam);
    }
    if(activeGalaxy_ >= 0 && activeIndex_ < 0){
        int n = nearestStar(camWorld);
        if(n >= 0 && length(starPos(n) - camWorld) < activateR_)
            activate(n);
    }

    // Inside a galaxy but outside any system, anchor the camera to the galaxy
    // frame so its coordinates stay galaxy-scale (see activateGalaxy). Inside a
    // system, main.cpp rebases to the nearest body instead.
    if(activeGalaxy_ >= 0 && activeIndex_ < 0 && galaxyNode_)
        cam.rebaseTo(galaxyNode_);

    if(active_) active_->update(t);
}

} // namespace se
