#pragma once
// Renders the whole galaxy field as procedurally-drawn billboards — the distant
// level-of-detail. With millions of galaxies, drawing them all every frame is
// hopeless, so each frame the galaxy-centre octree frustum- and distance-culls
// the field down to the few thousand near/on-screen ones, which are streamed to
// the GPU and drawn in a single instanced call. The active (resolved) galaxy is
// hidden via a skip index so the two representations hand off seamlessly.
//
// Sprite centres are in the UNIVERSE frame (galaxy centre + oriented disk basis);
// the camera offset is subtracted in the shader. Galaxies are millions of light-
// years away and span thousands, so the f32 cast of the camera-relative offset
// is far below a pixel.
#include "gfx/gl.h"
#include "gfx/render_context.h"
#include "universe/universe.h"     // GalaxyInfo, StarOctree
#include <vector>

namespace se {

class GalaxySpriteRenderer {
public:
    bool init(const std::vector<GalaxyInfo>& galaxies);
    // camWorld in the universe frame; skipGalaxy is the active galaxy to hide
    // (-1 = none); brightness scales intensity; accel is the galaxy-centre octree
    // (its leaf order matches the instance buffer order). fieldReach in [0,1]
    // smoothly opens the visible range: 0 deep inside a galaxy (decluttered),
    // 1 in intergalactic space (full depth) — blended by the caller so the
    // galaxy enter/leave handoff never pops.
    void render(const RenderContext& ctx, const dvec3& camWorld, int skipGalaxy,
                float brightness, const StarOctree& accel, double fieldReach);
    void destroy();

private:
    Program prog_;
    GLuint  vao_ = 0, vboQuad_ = 0, vboInst_ = 0;
    int     capacity_ = 0;            // max instances the streaming VBO holds
    std::vector<float> all_;          // 16 floats per galaxy, octree leaf order
    std::vector<float> upload_;       // per-frame compacted visible instances
    std::vector<int>   visFirst_, visCount_;
};

} // namespace se
