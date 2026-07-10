#pragma once
// The Universe ties a field of galaxies to the live, resolved galaxy and its
// star systems. Two levels of generate-on-approach keep memory bounded:
//
//   * Galaxy level — thousands of galaxies exist as lightweight descriptors
//     (centre, type, orientation, seed) scattered across observable-universe
//     scale and drawn as cheap billboards. Only the galaxy the camera is in/near
//     holds a full ~200k-star catalogue, generated on approach and torn down on
//     departure (with hysteresis).
//   * System level — within the active galaxy, the nearest star's planetary
//     system is generated on approach exactly as before.
//
// The active galaxy's catalogue lives in its own CENTERED-LOCAL frame (origin at
// the galaxy centre) so star magnitudes stay galactic and the camera-relative
// f32 cast in the shaders keeps full precision no matter where the galaxy sits.
// The centre offset is applied in f64 here, never on the GPU.
#include "universe/galaxy.h"
#include "universe/system.h"
#include "scene/scenegraph.h"
#include "gfx/camera.h"
#include <memory>
#include <vector>

namespace se {

// Lightweight, always-resident descriptor for one galaxy.
struct GalaxyInfo {
    dvec3      center;            // universe frame, f64
    quat       orientation;      // baked into the catalogue / sprites
    GalaxyType type   = GalaxyType::Spiral;
    double     radius = 5.0e20;
    uint64_t   seed   = 0;
    int        starCount = 0;
};

class Universe {
public:
    // Build a field of `galaxyCount` galaxies (the first is the home spiral at
    // the origin) spread through a ball of `universeRadius`, then activate the
    // home galaxy so the camera starts inside it.
    void init(uint64_t seed, int galaxyCount, double universeRadius,
              int starsPerGalaxy, double galaxyRadius);

    // Manage galaxy + system activation around the camera, then advance the
    // active system's orbits to simulation time t. May rebase the camera.
    void update(Camera& cam, double t);

    // ---- galaxy field --------------------------------------------------------
    const std::vector<GalaxyInfo>& galaxies() const { return galaxies_; }
    const StarOctree& galaxyAccel() const { return galaxyAccel_; }   // over galaxy centres
    int   activeGalaxyIndex()  const { return activeGalaxy_; }
    dvec3 activeGalaxyCenter() const {
        return activeGalaxy_ >= 0 ? galaxies_[activeGalaxy_].center : dvec3{0,0,0};
    }
    int   nearestGalaxy(const dvec3& pUniverse) const;   // catalog index, -1 if empty

    // ---- active galaxy + systems --------------------------------------------
    const Galaxy&     galaxy() const { return galaxy_; }   // valid iff a galaxy is active
    SceneGraph&       graph()        { return graph_; }
    const SceneGraph& graph() const  { return graph_; }
    System*           activeSystem() const { return active_.get(); }
    int               activeStarIndex() const { return activeIndex_; }

    // nearestStar / starPos work in the UNIVERSE frame. nearestStar returns an
    // index into the active galaxy's catalogue (-1 if no galaxy is active).
    int   nearestStar(const dvec3& pUniverse) const;
    dvec3 starPos(int index) const {
        return activeGalaxyCenter() + galaxy_.stars()[index].pos;
    }

private:
    void activateGalaxy(int index);
    void deactivateGalaxy(Camera& cam);
    void activate(int index);          // system
    void deactivate(Camera& cam);      // system

    std::vector<GalaxyInfo> galaxies_;
    StarOctree galaxyAccel_;            // spatial index over galaxy centres
    Galaxy     galaxy_;                 // the active galaxy's full catalogue
    int        activeGalaxy_ = -1;

    SceneGraph graph_;
    std::unique_ptr<System> active_;
    Node*  galaxyNode_  = nullptr;   // anchor frame at the active galaxy's centre
    Node*  activeNode_  = nullptr;   // active system's node (child of galaxyNode_)
    int    activeIndex_ = -1;

    // System enter/leave (within the active galaxy), near-symmetric.
    double activateR_   = 1.4 * 9.4607304725808e15;  // ~1.4 ly
    double deactivateR_ = 1.6 * 9.4607304725808e15;  // ~1.6 ly

    // Galaxy enter/leave as multiples of each galaxy's own radius. Pushed well
    // out so the resolved catalogue only hands off to the distant billboard when
    // the galaxy is small on screen (~10 deg at the leave radius), not while it
    // still fills the view; the wide hysteresis gap also avoids rebuild thrash.
    double galaxyActivateMul_   = 18.0;
    double galaxyDeactivateMul_ = 28.0;
};

} // namespace se
