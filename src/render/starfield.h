#pragma once
// Renders the galaxy's background stars as additive points. Star positions are
// static f32 in the galaxy frame, uploaded once to a GL_STATIC_DRAW VBO. Each
// frame the vertex shader subtracts the camera position (u_camWorld) to get the
// camera-relative position, so the background stays stable with no CPU re-upload.
#include "gfx/gl.h"
#include "gfx/render_context.h"
#include "universe/galaxy.h"
#include <vector>

namespace se {

class StarfieldRenderer {
public:
    bool init(const Galaxy& galaxy);
    // camWorld in galaxy frame; skipIndex is the active star to hide (-1 = none);
    // brightness scales star intensity (used to fade them out in a daylit sky).
    void render(const RenderContext& ctx, const dvec3& camWorld, int skipIndex, float brightness);
    void destroy();

private:
    Program prog_;
    GLuint  vao_ = 0, vboPos_ = 0, vboAttr_ = 0;
    int     count_ = 0;
    const Galaxy* galaxy_ = nullptr;
    // Reused per frame: contiguous vertex ranges of the frustum-visible octree
    // branches, fed to glMultiDrawArrays (no per-frame upload).
    std::vector<int> visFirst_, visCount_;
};

} // namespace se
