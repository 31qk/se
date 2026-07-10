#pragma once
// Chunked-LOD procedural planet. Each of the 6 cube faces is a quadtree; chunks
// subdivide by camera distance so surface detail keeps resolving as you descend.
// All chunks share ONE grid mesh (with skirts to hide LOD cracks) and are placed
// by per-chunk uniforms. An additive atmosphere shell is drawn on top.
#include "gfx/gl.h"
#include "gfx/mesh.h"
#include "gfx/render_context.h"
#include "universe/system.h"       // Body
#include "universe/star_octree.h"  // Frustum
#include "core/math.h"
#include <unordered_map>

namespace se {

class PlanetRenderer {
public:
    bool init();
    // relPos: planet center relative to camera (m, f64 for precise LOD/placement).
    // orientation: planet orientation (axial tilt + spin).
    void render(const RenderContext& ctx, const Body& body, const dvec3& relPos, const quat& orientation);
    void destroy();

private:
    void emitChunk(const Body& body, const dvec3& camLocal, int face,
                   double u0, double v0, double size, int depth);
    void emitOceanChunk(const Body& body, const dvec3& camLocal, double seaRadius,
                        int face, double u0, double v0, double size, int depth);

    Program surfaceProg_;
    Program atmoProg_;
    Program cloudProg_;                  // cloud shell
    Program oceanProg_;                  // sea-level water / lava shell
    Program markerProg_;                 // distant-planet dot
    GLuint  markerVao_ = 0, markerVbo_ = 0;
    // Shared chunk grid (a_uv in [0,1] + skirt flag) and an atmosphere sphere.
    GLuint  gridVao_ = 0, gridVbo_ = 0, gridIbo_ = 0;
    int     gridIndexCount_ = 0;
    Mesh    atmoSphere_;

    int     gridN_    = 16;
    int     maxDepth_ = 12;
    int     chunkBudget_ = 0;   // per-frame guard against runaway subdivision

    // Frustum for chunk culling, expressed in the planet-fixed frame (the
    // frame chunk geometry is generated in); rebuilt per body per frame.
    Frustum chunkFrus_;

    // Ocean dryness memo. The terrain height field is a pure function of the
    // body seed and chunk coordinates, so the min/max terrain radius sampled
    // per ocean chunk is cached across frames instead of re-running the full
    // CPU terrain fBm stack (5 samples x ~2000 leaf chunks) every frame.
    struct ChunkMinMax { float minR, maxR; };
    std::unordered_map<uint64_t, ChunkMinMax> oceanMemo_;
};

} // namespace se
