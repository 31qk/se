#pragma once
// Per-frame constants shared by every sub-renderer. Kept in its own header so
// render modules can depend on it without a cycle through renderer.h.
#include "core/math.h"

namespace se {

struct RenderContext {
    mat4  view;              // rotation-only view
    mat4  proj;              // perspective
    mat4  viewProj;          // proj * view
    float logDepthFC = 1.0f; // 2 / log2(farPlane + 1)
    float farPlane   = 1.0e26f;  // spans the observable-universe galaxy field
    int   screenW = 1280, screenH = 720;
    float fovY = 1.0f;
    float time = 0.0f;       // wall-clock seconds (drives ocean wave animation)

    vec3  sunRelCam{0,0,0};   // dominant star relative to camera (for lighting)
    vec3  sunColor{1,1,1};
};

} // namespace se
