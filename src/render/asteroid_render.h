#pragma once
// Asteroid belts: each active system's belts are rendered as a dense field of
// small lit points orbiting the star in the ecliptic (XZ) plane. Point
// positions are baked once (in the star frame) into a static VBO when the
// active system changes; each frame the whole belt is rigidly drifted by a
// wrapped angle so it slowly turns without per-point CPU work or precision loss.
#include "gfx/gl.h"
#include "gfx/render_context.h"
#include "universe/system.h"
#include "core/math.h"
#include <vector>

namespace se {

class AsteroidBeltRenderer {
public:
    bool init();
    // Rebuilds the point cloud when `activeStar` changes. starRelCam is the
    // star centre relative to the camera; simTime drives the rigid drift;
    // brightness applies the daylight star-fade.
    void render(const RenderContext& ctx, System* system, int activeStar,
                const vec3& starRelCam, double simTime,
                const vec3& sunColor, float brightness);
    // Drop the cached point cloud. Must be called when the active GALAXY
    // changes: the cache is keyed by star index, and the same index in a
    // different galaxy is a different star (with different belts).
    void invalidate(){ builtStar_ = -2; ranges_.clear(); }
    void destroy();

private:
    void build(System* system, int activeStar);

    Program prog_;
    GLuint  vao_ = 0, vbo_ = 0;
    int     builtStar_ = -2;          // -2 = nothing built yet
    struct Range { int offset, count; double meanMotion; };
    std::vector<Range> ranges_;
};

} // namespace se
