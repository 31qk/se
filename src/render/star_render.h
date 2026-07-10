#pragma once
// Renders a star: an emissive sphere (visible up close) plus a glow drawn as a
// SINGLE POINT SPRITE using the exact same shader/size-law/colour as the
// background starfield. That makes the active star and its background-star form
// pixel-identical, so activating/deactivating a system causes no visible pop.
#include "gfx/gl.h"
#include "gfx/mesh.h"
#include "gfx/render_context.h"

namespace se {

class StarRenderer {
public:
    bool init();
    // Emissive disc + point glow (depth-correct; call inside the body loop).
    // relPos: star centre relative to camera (m). lum = catalog luminosity (so
    // the glow matches the starfield).
    void render(const RenderContext& ctx, const vec3& relPos, double radius, const vec3& color, float lum);

    // Screen-space lens flare (core + chromatic ghosts), drawn OVER the scene —
    // call after all bodies. visibility: 0..1 fraction of the star not occluded
    // by other bodies, so the flare dims as a planet transits in front of it.
    // radius: the star's radius (m) — the flare depth-tests at the NEAR limb so
    // the star's own opaque disc can never z-kill its flare.
    void renderFlare(const RenderContext& ctx, const vec3& relPos, double radius,
                     const vec3& color, float lum, float visibility);
    void destroy();

private:
    Program sphereProg_;
    Program glowProg_;       // single-point glow, identical to the starfield
    Program glareProg_;      // big bloom + diffraction flare when you're in-system
    Mesh    sphere_;
    GLuint  pointVao_ = 0;   // empty VAO for the 1-vertex point draw
    GLuint  glareVao_ = 0, glareVbo_ = 0;   // camera-facing quad for the glare
};

} // namespace se
