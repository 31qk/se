#pragma once
// Free-flight f64 camera. Position is stored relative to a reference Node (the
// nearest body), so working coordinates stay tiny and precise wherever you are.
// As you fly, the engine "rebases" the reference to the nearest body, the same
// way SpaceEngine keeps a floating origin.
#include "core/math.h"
#include "core/input.h"
#include "scene/scenegraph.h"

namespace se {

struct Camera {
    Node*  ref = nullptr;            // reference frame (nearest body / root)
    dvec3  posRelRef{0,0,0};         // position relative to ref origin (meters)
    quat   orientation{0,0,0,1};     // world orientation
    double fovY = 55.0 * DEG2RAD;

    // Flight tuning
    double speed       = 1.0e7;      // current throttle (m/s), adjusted by wheel
    double mouseSens   = 0.0022;     // radians per pixel
    bool   rollMode    = false;

    // Basis vectors in world space.
    dvec3 forward() const { return orientation.rotate(dvec3{0,0,-1}); }
    dvec3 right()   const { return orientation.rotate(dvec3{1,0,0}); }
    dvec3 up()      const { return orientation.rotate(dvec3{0,1,0}); }

    // Rotation-only view matrix (translation handled per-object, camera-relative).
    mat4 view() const { return mat4_viewFromQuat(orientation); }

    // Position of `body` relative to the camera (meters, f64 — small & precise
    // when the body is near). Cast to vec3 before sending to the GPU.
    dvec3 relativeTo(const Node* body) const {
        return SceneGraph::relativePosition(ref, body) - posRelRef;
    }

    // Move the reference frame to `newRef` while keeping the same world position
    // (recomputes posRelRef). Call when the nearest body changes.
    void rebaseTo(Node* newRef);

    // Advance one frame. `nearestSurfaceDist` (meters to the closest surface, or
    // a large number if none) auto-scales fly speed so controls feel right at
    // every scale. `dt` in seconds.
    void update(const InputState& in, double dt, double nearestSurfaceDist);
};

} // namespace se
