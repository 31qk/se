#pragma once
// Diffuse galactic light: the smooth, unresolved-starlight glow that gives the
// galaxy a luminous body instead of a bare point cloud. A warm spheroidal bulge
// at the centre plus a faint blue-white haze wound along the spiral arms, drawn
// as large additive soft-Gaussian billboards behind the resolved starfield.
// Positions are static in the galaxy frame (camera-relative per frame, like the
// starfield). Built once from the galaxy at init.
#include "gfx/gl.h"
#include "gfx/render_context.h"
#include "universe/galaxy.h"

namespace se {

class GalaxyGlowRenderer {
public:
    bool init(const Galaxy& galaxy);
    // camWorld: camera in the galaxy frame. brightness: daylight star-fade.
    void render(const RenderContext& ctx, const dvec3& camWorld, float brightness);
    void destroy();

private:
    Program prog_;
    GLuint  vao_ = 0, vboQuad_ = 0, vboInst_ = 0;
    int     count_ = 0;
};

} // namespace se
