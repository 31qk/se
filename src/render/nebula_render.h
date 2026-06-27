#pragma once
// Interstellar nebulae: faint, colored glowing gas clouds spread along the
// galaxy's spiral arms so the disc has visible nebulosity. Each nebula is one
// camera-facing additive quad whose fragment shader carves soft, fbm-textured
// wisps; hundreds of overlapping quads read as billowing clouds. Positions are
// static in the galaxy frame (like the starfield), camera-relative per frame.
#include "gfx/gl.h"
#include "gfx/render_context.h"
#include "universe/galaxy.h"

namespace se {

class NebulaRenderer {
public:
    bool init(const Galaxy& galaxy);
    // camWorld: camera position in the galaxy frame. brightness: global fade
    // (shared with the starfield's daylight washout).
    void render(const RenderContext& ctx, const dvec3& camWorld, float brightness);
    void destroy();

private:
    Program prog_;
    GLuint  vao_ = 0, vboQuad_ = 0, vboInst_ = 0;
    int     count_ = 0;
};

} // namespace se
