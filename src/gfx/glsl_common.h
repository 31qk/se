#pragma once
// ---------------------------------------------------------------------------
// Shared GLSL snippets, exposed as C string literals so shaders can compose
// them via literal concatenation:
//
//     const char* vs = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"( ... )";
//
// THE TWO ENGINE-WIDE RENDERING CONVENTIONS every shader must follow:
//
// 1. Camera-relative positions. Vertex positions handed to the GPU are already
//    expressed RELATIVE TO THE CAMERA (in meters, cast to float on the CPU via
//    the scene graph). The view matrix is rotation-only (no translation). So a
//    vertex is transformed as:
//        vec3 camRel = a_relPos + rotate(localModel);   // all camera-relative
//        gl_Position = u_proj * u_view * vec4(camRel, 1.0);
//
// 2. Logarithmic depth. A normal depth buffer cannot span planet-surface to
//    interstellar distances. After computing gl_Position, call:
//        se_applyLogDepth(gl_Position, u_logDepthFC);
//    where the CPU sets u_logDepthFC = 2.0 / log2(farPlane + 1.0).
//    (Vertex-stage log depth; adequate for the small/curved geometry here.)
// ---------------------------------------------------------------------------

#define SE_GLSL_VERSION "#version 330 core\n"

#define SE_GLSL_LOGDEPTH \
"// Logarithmic depth, applied to clip-space position (vertex stage).\n" \
"void se_applyLogDepth(inout vec4 clip, float FC){\n" \
"    clip.z = (log2(max(1e-6, 1.0 + clip.w)) * FC - 1.0) * clip.w;\n" \
"}\n"
