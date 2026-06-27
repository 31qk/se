#pragma once
// Draws a faint orbit ellipse around a parent focus, built from a unit circle
// transformed by the orbit's perifocal basis in the vertex shader.
#include "gfx/gl.h"
#include "gfx/mesh.h"
#include "gfx/render_context.h"
#include "universe/orbit.h"

namespace se {

class OrbitRenderer {
public:
    bool init();
    // focusRel: parent (focus) position relative to camera (m).
    void render(const RenderContext& ctx, const Orbit& orbit, const vec3& focusRel, const vec3& color);
    void destroy();

private:
    Program prog_;
    Mesh    circle_;
};

} // namespace se
