#pragma once
// Frame orchestration. The Renderer owns the sub-renderers and draws the
// universe in scale order (far background -> orbits -> bodies -> overlay) using
// a single shared convention: positions are camera-relative (meters, f32) and
// depth is logarithmic.
#include "core/math.h"
#include "gfx/camera.h"
#include "gfx/render_context.h"
#include "universe/universe.h"
#include "universe/system.h"
#include "render/starfield.h"
#include "render/galaxy_glow_render.h"
#include "render/galaxy_sprite_render.h"
#include "render/nebula_render.h"
#include "render/star_render.h"
#include "render/planet_render.h"
#include "render/ring_render.h"
#include "render/asteroid_render.h"
#include "render/orbit_render.h"
#include "render/gasdive_render.h"
#include "render/reticle.h"

namespace se {

class Renderer {
public:
    bool init();
    // Build the distant-galaxy sprite field (once) and the initially-active
    // galaxy's resolved background (starfield + glow + nebula).
    bool initBackground(const Universe& universe){
        bool ok = galaxySprites_.init(universe.galaxies());
        if(universe.activeGalaxyIndex() >= 0){
            const Galaxy& g = universe.galaxy();
            ok = ok && starfield_.init(g) && glow_.init(g) && nebula_.init(g);
            lastActiveGalaxy_ = universe.activeGalaxyIndex();
        }
        return ok;
    }
    void destroy();
    void resize(int w, int h){ w_ = w; h_ = h; }

    // Draws one frame of the universe from the camera's point of view. Pulls the
    // active galaxy / system / star indices from the universe; rebuilds the
    // resolved-galaxy background when the active galaxy changes.
    void render(const Camera& cam, const Universe& universe, bool showOrbits,
                double simTime, double animTime);

private:
    void syncActiveGalaxy(const Universe& universe);   // rebuild on galaxy change

    GalaxyGlowRenderer   glow_;
    StarfieldRenderer    starfield_;
    GalaxySpriteRenderer galaxySprites_;
    NebulaRenderer       nebula_;
    StarRenderer         star_;
    PlanetRenderer       planet_;
    RingRenderer         ring_;
    AsteroidBeltRenderer asteroid_;
    OrbitRenderer        orbit_;
    GasDiveRenderer      gasDive_;
    Reticle              reticle_;
    int w_ = 1280, h_ = 720;
    int lastActiveGalaxy_ = -2;   // -2 = nothing built yet; resync on first frame

    // Per-frame far-to-near body ordering (kept as a member to reuse capacity).
    struct BodyDraw { const Body* body; dvec3 relCam; };
    std::vector<BodyDraw> drawOrder_;
};

} // namespace se
