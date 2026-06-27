#include "scene/scenegraph.h"
#include <algorithm>

namespace se {

dvec3 Node::worldFromRoot() const {
    dvec3 p = localPos;
    const Node* n = parent;
    while(n){ p += n->localPos; n = n->parent; }
    return p;
}

SceneGraph::SceneGraph(){
    nodes_.push_back(std::make_unique<Node>());
    root_ = nodes_.back().get();
    root_->name = "root";
    root_->depth = 0;
}

Node* SceneGraph::createNode(const char* name, Node* parent, const dvec3& localPos){
    if(!parent) parent = root_;
    nodes_.push_back(std::make_unique<Node>());
    Node* n = nodes_.back().get();
    n->name     = name ? name : "";
    n->parent   = parent;
    n->localPos = localPos;
    n->depth    = parent->depth + 1;
    parent->children.push_back(n);
    return n;
}

void SceneGraph::destroyNode(Node* n){
    if(!n || n == root_) return;
    // Recurse into a copy of the child list (destroyNode mutates children).
    std::vector<Node*> kids = n->children;
    for(Node* c : kids) destroyNode(c);
    // Detach from parent.
    if(n->parent){
        auto& sib = n->parent->children;
        sib.erase(std::remove(sib.begin(), sib.end(), n), sib.end());
    }
    // Free the owning unique_ptr (deletes the Node).
    nodes_.erase(std::remove_if(nodes_.begin(), nodes_.end(),
        [&](const std::unique_ptr<Node>& up){ return up.get() == n; }), nodes_.end());
}

const Node* SceneGraph::lca(const Node* a, const Node* b){
    if(!a || !b) return nullptr;
    // Lift the deeper node until both are at equal depth.
    while(a->depth > b->depth) a = a->parent;
    while(b->depth > a->depth) b = b->parent;
    // Climb together until they meet.
    while(a != b){ a = a->parent; b = b->parent; }
    return a;
}

dvec3 SceneGraph::relativePosition(const Node* from, const Node* to){
    if(from == to) return dvec3{0,0,0};
    const Node* anc = lca(from, to);

    // Offset of `to` relative to the common ancestor (small per-level sums).
    dvec3 toRel{0,0,0};
    for(const Node* n = to; n != anc; n = n->parent) toRel += n->localPos;

    // Offset of `from` relative to the common ancestor.
    dvec3 fromRel{0,0,0};
    for(const Node* n = from; n != anc; n = n->parent) fromRel += n->localPos;

    // (to - anc) - (from - anc) == to - from. The huge anc->root part is never
    // formed, so precision is preserved near the camera.
    return toRel - fromRel;
}

} // namespace se
