#include "universe/star_octree.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace se {

// Squared distance from a point to an axis-aligned box (0 if inside).
static inline double distSqToAABB(const dvec3& p, const dvec3& bmin, const dvec3& bmax){
    double dx = p.x < bmin.x ? bmin.x - p.x : (p.x > bmax.x ? p.x - bmax.x : 0.0);
    double dy = p.y < bmin.y ? bmin.y - p.y : (p.y > bmax.y ? p.y - bmax.y : 0.0);
    double dz = p.z < bmin.z ? bmin.z - p.z : (p.z > bmax.z ? p.z - bmax.z : 0.0);
    return dx*dx + dy*dy + dz*dz;
}

// Squared distance from a point to the FARTHEST corner of an axis-aligned box.
static inline double maxDistSqToAABB(const dvec3& p, const dvec3& bmin, const dvec3& bmax){
    double dx = std::max(std::abs(p.x - bmin.x), std::abs(p.x - bmax.x));
    double dy = std::max(std::abs(p.y - bmin.y), std::abs(p.y - bmax.y));
    double dz = std::max(std::abs(p.z - bmin.z), std::abs(p.z - bmax.z));
    return dx*dx + dy*dy + dz*dz;
}

// Octant index 0..7 of p relative to a split centre (bit0=x, bit1=y, bit2=z).
static inline int octantOf(const dvec3& p, const dvec3& c){
    return (p.x >= c.x ? 1 : 0) | (p.y >= c.y ? 2 : 0) | (p.z >= c.z ? 4 : 0);
}

// ----------------------------------------------------------------- Frustum ---
Frustum Frustum::fromViewProj(const float m[16]){
    // Column-major: element (col,row) is m[col*4 + row]; matrix row r is the
    // 4-vector (m[r], m[4+r], m[8+r], m[12+r]).
    double row[4][4];
    for(int r = 0; r < 4; r++)
        for(int col = 0; col < 4; col++)
            row[r][col] = (double)m[col*4 + r];

    auto setPlane = [](double dst[4], const double a[4], const double b[4], int sign){
        for(int i = 0; i < 4; i++) dst[i] = a[i] + sign * b[i];
        double n = std::sqrt(dst[0]*dst[0] + dst[1]*dst[1] + dst[2]*dst[2]);
        if(n > 0.0){ double inv = 1.0 / n; for(int i = 0; i < 4; i++) dst[i] *= inv; }
    };

    Frustum f;
    setPlane(f.planes[0], row[3], row[0], +1);   // left   = w + x
    setPlane(f.planes[1], row[3], row[0], -1);   // right  = w - x
    setPlane(f.planes[2], row[3], row[1], +1);   // bottom = w + y
    setPlane(f.planes[3], row[3], row[1], -1);   // top    = w - y
    setPlane(f.planes[4], row[3], row[2], +1);   // near   = w + z
    setPlane(f.planes[5], row[3], row[2], -1);   // far    = w - z
    return f;
}

Frustum::Class Frustum::classifyAABB(const dvec3& bmin, const dvec3& bmax) const {
    bool intersecting = false;
    for(int i = 0; i < 6; i++){
        const double a = planes[i][0], b = planes[i][1], c = planes[i][2], d = planes[i][3];
        // Positive vertex: corner farthest along the inward normal.
        double px = a >= 0 ? bmax.x : bmin.x;
        double py = b >= 0 ? bmax.y : bmin.y;
        double pz = c >= 0 ? bmax.z : bmin.z;
        if(a*px + b*py + c*pz + d < 0.0) return OUTSIDE;   // wholly behind a plane
        // Negative vertex: if it is also inside every plane the box is fully in.
        double nx = a >= 0 ? bmin.x : bmax.x;
        double ny = b >= 0 ? bmin.y : bmax.y;
        double nz = c >= 0 ? bmin.z : bmax.z;
        if(a*nx + b*ny + c*nz + d < 0.0) intersecting = true;
    }
    return intersecting ? INTERSECT : INSIDE;
}

// --------------------------------------------------------------- build -------
void StarOctree::build(const std::vector<dvec3>& positions, int leafCapacity, int maxDepth){
    leafCapacity_ = std::max(1, leafCapacity);
    maxDepth_     = std::max(0, maxDepth);
    nodes_.clear();
    points_ = positions;                 // reordered in place below
    const int n = (int)points_.size();
    perm_.resize(n);
    std::iota(perm_.begin(), perm_.end(), 0);
    if(n == 0) return;

    scratchPts_.resize(n);
    scratchIdx_.resize(n);

    // Root geometric box = tight AABB of all points.
    dvec3 bmin = points_[0], bmax = points_[0];
    for(int i = 1; i < n; i++){
        const dvec3& p = points_[i];
        bmin.x = std::min(bmin.x, p.x); bmin.y = std::min(bmin.y, p.y); bmin.z = std::min(bmin.z, p.z);
        bmax.x = std::max(bmax.x, p.x); bmax.y = std::max(bmax.y, p.y); bmax.z = std::max(bmax.z, p.z);
    }
    nodes_.reserve((size_t)n / 4 + 16);
    buildNode(bmin, bmax, 0, n, 0);

    scratchPts_.clear(); scratchPts_.shrink_to_fit();
    scratchIdx_.clear(); scratchIdx_.shrink_to_fit();
}

int StarOctree::buildNode(const dvec3& boxMin, const dvec3& boxMax, int lo, int hi, int depth){
    const int idx   = (int)nodes_.size();
    const int count = hi - lo;
    nodes_.emplace_back();

    // Tight content AABB over this range (unchanged by the partition below, which
    // only permutes within [lo,hi)).
    dvec3 tmin = points_[lo], tmax = points_[lo];
    for(int i = lo + 1; i < hi; i++){
        const dvec3& p = points_[i];
        tmin.x = std::min(tmin.x, p.x); tmin.y = std::min(tmin.y, p.y); tmin.z = std::min(tmin.z, p.z);
        tmax.x = std::max(tmax.x, p.x); tmax.y = std::max(tmax.y, p.y); tmax.z = std::max(tmax.z, p.z);
    }
    nodes_[idx].bmin  = tmin;
    nodes_[idx].bmax  = tmax;
    nodes_[idx].first = lo;
    nodes_[idx].count = count;

    const bool degenerate = boxMax.x <= boxMin.x && boxMax.y <= boxMin.y && boxMax.z <= boxMin.z;
    if(count <= leafCapacity_ || depth >= maxDepth_ || degenerate){
        nodes_[idx].leaf = true;
        return idx;
    }

    // Counting sort the range into eight octants of the geometric box centre.
    const dvec3 c{(boxMin.x + boxMax.x) * 0.5, (boxMin.y + boxMax.y) * 0.5, (boxMin.z + boxMax.z) * 0.5};
    int bucket[8] = {0,0,0,0,0,0,0,0};
    for(int i = lo; i < hi; i++) bucket[octantOf(points_[i], c)]++;

    // No-progress guard: if every point landed in one octant (coincident or very
    // tightly clustered stars — common in a dense core), splitting cannot
    // separate them. Stop here instead of chaining single-child nodes down to
    // maxDepth, which would bloat the tree and slow every query through it.
    for(int o = 0; o < 8; o++){
        if(bucket[o] == count){ nodes_[idx].leaf = true; return idx; }
    }

    int start[8], cursor[8], running = lo;
    for(int o = 0; o < 8; o++){ start[o] = running; cursor[o] = running; running += bucket[o]; }
    for(int i = lo; i < hi; i++){
        int o = octantOf(points_[i], c);
        int d = cursor[o]++;
        scratchPts_[d] = points_[i];
        scratchIdx_[d] = perm_[i];
    }
    for(int i = lo; i < hi; i++){ points_[i] = scratchPts_[i]; perm_[i] = scratchIdx_[i]; }

    // Recurse into non-empty octants; each owns the contiguous sub-range
    // [start[o], start[o]+bucket[o]).
    int children[8];
    for(int o = 0; o < 8; o++){
        if(bucket[o] == 0){ children[o] = -1; continue; }
        dvec3 cmin = boxMin, cmax = boxMax;
        if(o & 1) cmin.x = c.x; else cmax.x = c.x;
        if(o & 2) cmin.y = c.y; else cmax.y = c.y;
        if(o & 4) cmin.z = c.z; else cmax.z = c.z;
        children[o] = buildNode(cmin, cmax, start[o], start[o] + bucket[o], depth + 1);
    }
    for(int o = 0; o < 8; o++) nodes_[idx].child[o] = children[o];   // re-fetch: nodes_ may have moved
    nodes_[idx].leaf = false;
    return idx;
}

// -------------------------------------------------------------- nearest ------
int StarOctree::nearest(const dvec3& p) const {
    if(nodes_.empty()) return -1;
    double bestD2 = 1e300;
    int best = -1;
    nearestRec(0, p, bestD2, best);
    return best;
}

void StarOctree::nearestRec(int nodeIdx, const dvec3& p, double& bestD2, int& best) const {
    const Node& nd = nodes_[nodeIdx];
    if(nd.count == 0) return;
    if(distSqToAABB(p, nd.bmin, nd.bmax) >= bestD2) return;   // whole node too far

    if(nd.leaf){
        const int end = nd.first + nd.count;
        for(int i = nd.first; i < end; i++){
            double d2 = lengthSq(points_[i] - p);
            if(d2 < bestD2){ bestD2 = d2; best = i; }
        }
        return;
    }

    // Visit children nearest-box-first so the running best prunes the rest hard.
    // Insertion sort: at most 8 children, and it sidesteps std::sort's small-array
    // threshold (a spurious -Warray-bounds on a fixed 8-element buffer).
    struct CD { double d2; int idx; };
    CD order[8]; int m = 0;
    for(int o = 0; o < 8; o++){
        int ci = nd.child[o];
        if(ci < 0) continue;
        const Node& cn = nodes_[ci];
        CD e{ distSqToAABB(p, cn.bmin, cn.bmax), ci };
        int j = m++;
        while(j > 0 && order[j-1].d2 > e.d2){ order[j] = order[j-1]; j--; }
        order[j] = e;
    }
    for(int k = 0; k < m; k++){
        if(order[k].d2 >= bestD2) break;   // sorted: nothing closer remains
        nearestRec(order[k].idx, p, bestD2, best);
    }
}

int StarOctree::nearestBruteforce(const dvec3& p) const {
    int best = -1; double bestD2 = 1e300;
    for(int i = 0; i < (int)points_.size(); i++){
        double d2 = lengthSq(points_[i] - p);
        if(d2 < bestD2){ bestD2 = d2; best = i; }
    }
    return best;
}

// --------------------------------------------------------------- radius ------
void StarOctree::queryRadius(const dvec3& p, double radius, std::vector<int>& out) const {
    if(nodes_.empty() || radius < 0.0) return;
    radiusRec(0, p, radius * radius, out);
}

void StarOctree::radiusRec(int nodeIdx, const dvec3& p, double r2, std::vector<int>& out) const {
    const Node& nd = nodes_[nodeIdx];
    if(nd.count == 0) return;
    if(distSqToAABB(p, nd.bmin, nd.bmax) > r2) return;
    if(nd.leaf){
        const int end = nd.first + nd.count;
        for(int i = nd.first; i < end; i++)
            if(lengthSq(points_[i] - p) <= r2) out.push_back(i);
        return;
    }
    for(int o = 0; o < 8; o++)
        if(nd.child[o] >= 0) radiusRec(nd.child[o], p, r2, out);
}

// ------------------------------------------------------- frustum culling -----
void StarOctree::collectVisibleRanges(const Frustum& frustum, const dvec3& camWorld,
                                      std::vector<int>& outFirst, std::vector<int>& outCount,
                                      double maxDist, double pad) const {
    outFirst.clear();
    outCount.clear();
    if(nodes_.empty()) return;
    double maxDist2 = (maxDist >= 1.0e154) ? 1.0e308 : maxDist * maxDist;   // avoid overflow
    visibleRec(0, frustum, camWorld, outFirst, outCount, maxDist2, pad);
}

void StarOctree::visibleRec(int nodeIdx, const Frustum& f, const dvec3& camWorld,
                            std::vector<int>& outFirst, std::vector<int>& outCount,
                            double maxDist2, double pad) const {
    const Node& nd = nodes_[nodeIdx];
    if(nd.count == 0) return;

    // Distance cull: drop a whole branch whose nearest point is beyond maxDist.
    if(distSqToAABB(camWorld, nd.bmin, nd.bmax) > maxDist2) return;

    // Node box in the frustum's (camera-relative) space, padded so an object
    // whose on-screen footprint exceeds its centre is not clipped at the edge.
    dvec3 ext = nd.bmax - nd.bmin;
    dvec3 p{ ext.x * 0.01 + pad, ext.y * 0.01 + pad, ext.z * 0.01 + pad };
    dvec3 relMin = nd.bmin - camWorld - p, relMax = nd.bmax - camWorld + p;

    Frustum::Class cls = f.classifyAABB(relMin, relMax);
    if(cls == Frustum::OUTSIDE) return;

    // Whole-range emit only when the node is fully inside the frustum AND fully
    // within maxDist — otherwise recurse so children still get distance-culled
    // (a node can be laterally inside the deep frustum yet straddle maxDist). A
    // leaf always emits whole (can't subdivide; at most a few extra at the edge).
    bool fullyNear = maxDistSqToAABB(camWorld, nd.bmin, nd.bmax) <= maxDist2;
    if((cls == Frustum::INSIDE && fullyNear) || nd.leaf){
        if(!outFirst.empty() && outFirst.back() + outCount.back() == nd.first){
            outCount.back() += nd.count;
        } else {
            outFirst.push_back(nd.first);
            outCount.push_back(nd.count);
        }
        return;
    }
    for(int o = 0; o < 8; o++)
        if(nd.child[o] >= 0) visibleRec(nd.child[o], f, camWorld, outFirst, outCount, maxDist2, pad);
}

} // namespace se
