#pragma once
// ---------------------------------------------------------------------------
// Hierarchical reference frames — the foundation of seamless scale.
//
// THE PROBLEM: the universe spans ~27 orders of magnitude (1 m planet detail
// to ~1e26 m cosmic structure). Float32 (GPU) has ~7 digits; float64 (CPU) has
// ~16. A single linear coordinate cannot hold meter precision next to a planet
// that is light-years from the origin: subtracting two huge near-equal doubles
// (camera vs. nearby surface point) loses all the low bits (catastrophic
// cancellation).
//
// THE FIX: store every body's position RELATIVE TO ITS PARENT. A moon's offset
// from its planet is small; the planet's from its star is ~1e11 m; the star's
// from the galaxy is ~1e19 m — but each individual number is small enough that
// f64 holds it precisely. To get one body's position relative to another we
// walk to their Lowest Common Ancestor and difference there, so the only
// large-magnitude subtraction is between genuinely distant frames — exactly
// where sub-meter precision does not matter. Precision is automatically high
// wherever the camera actually is.
// ---------------------------------------------------------------------------
#include "core/math.h"
#include <vector>
#include <string>
#include <memory>

namespace se {

struct Node {
    std::string name;
    Node*  parent = nullptr;
    std::vector<Node*> children;
    dvec3  localPos;       // position relative to parent's origin (meters)
    int    depth = 0;      // root has depth 0

    // Full position accumulated to the root frame. May be astronomically large
    // and lossy at the low bits — use ONLY for coarse placement, never for
    // camera-relative rendering (use SceneGraph::relativePosition instead).
    dvec3 worldFromRoot() const;
};

class SceneGraph {
public:
    SceneGraph();
    Node* root() const { return root_; }

    // Create a node parented under `parent` (nullptr -> under root), positioned
    // at `localPos` relative to that parent. The graph owns the node.
    Node* createNode(const char* name, Node* parent, const dvec3& localPos);

    // Destroy a node and its whole subtree (detaches from parent, frees nodes).
    // The root cannot be destroyed. Ensure nothing (e.g. the camera ref) still
    // points into the subtree before calling.
    void destroyNode(Node* n);

    // Position of `to` relative to `from`'s origin, i.e. (to - from), computed
    // via the lowest common ancestor so magnitudes stay bounded and precise.
    static dvec3 relativePosition(const Node* from, const Node* to);

private:
    static const Node* lca(const Node* a, const Node* b);

    std::vector<std::unique_ptr<Node>> nodes_;
    Node* root_ = nullptr;
};

} // namespace se
