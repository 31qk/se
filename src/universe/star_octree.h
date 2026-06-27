#pragma once
// ---------------------------------------------------------------------------
// Spatial acceleration over the star catalogue.
//
// The catalogue is a static point cloud (generated once, never mutated), so a
// pointerless octree built once is the natural index: it turns the O(N)
// nearest-star scan that ran every frame into an O(log N) descent, and lets the
// renderer frustum-cull whole branches instead of submitting the whole field.
//
// Density varies enormously across a galaxy — a dense central bulge, sparse
// outer disk, empty intergalactic gaps — so a *uniform* grid would be either
// mostly empty cells or hopelessly overfull ones. An adaptive octree subdivides
// only where stars actually are, so it scales to far larger catalogues.
//
// Layout & ordering. build() reorders the points into depth-first leaf order so
// that **every node owns a contiguous index range** [first, first+count) that
// covers all of its descendants' points. That single invariant is what makes
// two things cheap at once:
//   * frustum culling emits a handful of contiguous draw ranges (one per
//     visible branch) for glMultiDrawArrays, with no per-frame upload;
//   * nearest/radius queries iterate leaf points that are contiguous in memory.
// The caller applies permutation() to its parallel arrays so catalogue index i
// matches octree index i; thereafter every query returns a catalogue index
// directly.
//
// All query math is f64: star coordinates reach ~1e21 m, where f32 has ~1e14 m
// (~0.01 ly) of slop — fine for drawing, not for an exact nearest neighbour.
// ---------------------------------------------------------------------------
#include "core/math.h"
#include <vector>
#include <cstdint>

namespace se {

// View frustum as six inward-facing planes (a*x+b*y+c*z+d >= 0 inside), in the
// space the source matrix maps from. The starfield draws at camera-relative
// coordinates (a_pos - camWorld), so a frustum built from the view-projection
// matrix lives in *camera-relative* space — test camera-relative AABBs against it.
struct Frustum {
    double planes[6][4] = {};   // {a,b,c,d}, normal (a,b,c) normalized, pointing inward

    enum Class { OUTSIDE, INTERSECT, INSIDE };

    // Gribb-Hartmann extraction from a column-major (OpenGL) view-projection
    // matrix. Accepts f32 (the engine's native matrix type) and promotes to f64.
    static Frustum fromViewProj(const float m[16]);

    // Classify an axis-aligned box [bmin,bmax] (same space as the planes).
    Class classifyAABB(const dvec3& bmin, const dvec3& bmax) const;
};

class StarOctree {
public:
    // Build over `positions`. Reorders points internally into leaf order and
    // exposes permutation() so the caller can match its catalogue. Cheap enough
    // to call once at galaxy generation (a few million ops for 200k stars).
    void build(const std::vector<dvec3>& positions, int leafCapacity = 16, int maxDepth = 24);

    // Exact nearest star to p; returns its octree/catalogue index, or -1 if empty.
    int nearest(const dvec3& p) const;

    // Append the indices of every star within `radius` of p to `out`.
    void queryRadius(const dvec3& p, double radius, std::vector<int>& out) const;

    // Frustum cull: fill parallel (first,count) arrays of contiguous, coalesced
    // index ranges whose AABBs touch the frustum, in ascending order — ready for
    // a leaf-ordered vertex/instance buffer. Both vectors are cleared first.
    // `camWorld` shifts node boxes into the frustum's (camera-relative) space.
    // `maxDist` additionally drops whole branches farther than that from the
    // camera (a cheap distance cull, so a huge catalogue only submits what's
    // actually near and on screen). `pad` enlarges node boxes to avoid clipping
    // objects whose on-screen footprint exceeds their centre point.
    void collectVisibleRanges(const Frustum& frustum, const dvec3& camWorld,
                              std::vector<int>& outFirst, std::vector<int>& outCount,
                              double maxDist = 1.0e308, double pad = 1.0e12) const;

    // Reference scan (same index space as nearest()) — used by tests and as a
    // trivially-correct fallback.
    int nearestBruteforce(const dvec3& p) const;

    const std::vector<dvec3>& points() const { return points_; }      // leaf order
    const std::vector<int>&   permutation() const { return perm_; }   // leaf pos -> original index
    int  size()      const { return (int)points_.size(); }
    int  nodeCount() const { return (int)nodes_.size(); }
    bool empty()     const { return points_.empty(); }

private:
    struct Node {
        dvec3 bmin, bmax;     // tight AABB of the points in this node's range
        int   first = 0;      // start of this node's contiguous point range
        int   count = 0;      // number of points in the range (all descendants)
        int   child[8];       // child node indices, -1 where empty
        bool  leaf = true;
        Node(){ for(int i=0;i<8;i++) child[i] = -1; }
    };

    int  buildNode(const dvec3& boxMin, const dvec3& boxMax, int lo, int hi, int depth);
    void nearestRec(int nodeIdx, const dvec3& p, double& bestD2, int& best) const;
    void radiusRec(int nodeIdx, const dvec3& p, double r2, std::vector<int>& out) const;
    void visibleRec(int nodeIdx, const Frustum& f, const dvec3& camWorld,
                    std::vector<int>& outFirst, std::vector<int>& outCount,
                    double maxDist2, double pad) const;

    std::vector<Node>  nodes_;
    std::vector<dvec3> points_;   // reordered into leaf order
    std::vector<int>   perm_;     // perm_[k] = original index of points_[k]
    int leafCapacity_ = 16;
    int maxDepth_     = 24;

    // Build scratch (reused across nodes; freed after build()).
    std::vector<dvec3> scratchPts_;
    std::vector<int>   scratchIdx_;
};

} // namespace se
