#pragma once
// Planetary rings: a flat, banded annulus drawn in a gas giant's equatorial
// plane. The geometry is a shared unit annulus (cos, sin, radial-t); the shader
// scales it between the body's inner/outer ring radii, applies procedural
// radial banding (ringlets + Cassini-like gaps), two-sided sun lighting, the
// planet's shadow cast across the rings, and a translucent backlit glow.
#include "gfx/gl.h"
#include "gfx/render_context.h"
#include "universe/system.h"   // Body
#include "core/math.h"

namespace se {

class RingRenderer {
public:
    bool init();
    // relPos: body centre relative to camera (m). tiltOrientation: the body's
    // equatorial-plane orientation (axial tilt only — rings are radially
    // symmetric so the diurnal spin is irrelevant).
    void render(const RenderContext& ctx, const Body& body,
                const dvec3& relPos, const quat& tiltOrientation);
    void destroy();

private:
    Program prog_;
    GLuint  vao_ = 0, vbo_ = 0, ibo_ = 0;
    int     indexCount_ = 0;
};

} // namespace se
