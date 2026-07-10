#include "render/ring_render.h"
#include "gfx/glsl_common.h"
#include <string>
#include <vector>
#include <cmath>

namespace se {

// Annulus in the XZ plane: a_ring = (cos, sin, t) with t the radial parameter
// in [0,1]. Tessellated finely (angular x radial) so the vertex-stage log depth
// interpolates smoothly across these large, flat triangles.
static const std::string kVS =
    std::string(SE_GLSL_VERSION) + SE_GLSL_LOGDEPTH + R"(
layout(location=0) in vec3 a_ring;       // (cos, sin, t)
uniform mat4  u_viewProj;
uniform mat4  u_rot;                      // ring-plane orientation (axial tilt)
uniform vec3  u_relPos;                   // body centre relative to camera
uniform float u_inner;
uniform float u_outer;
uniform float u_logDepthFC;
out float v_t;
out vec3  v_camRel;
out vec3  v_planeN;
void main(){
    float radius = mix(u_inner, u_outer, a_ring.z);
    vec3 local   = vec3(a_ring.x * radius, 0.0, a_ring.y * radius);
    vec3 worldRel = mat3(u_rot) * local + u_relPos;
    vec4 clip = u_viewProj * vec4(worldRel, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    v_t      = a_ring.z;
    v_camRel = worldRel;
    v_planeN = normalize(mat3(u_rot) * vec3(0.0, 1.0, 0.0));
}
)";

static const char* kFS = SE_GLSL_VERSION R"(
in float v_t;
in vec3  v_camRel;
in vec3  v_planeN;
uniform vec3  u_relPos;        // body centre relative to camera
uniform float u_planetRadius;
uniform vec3  u_ringColor;
uniform float u_opacity;
uniform vec3  u_sunRel;        // sun relative to camera
uniform vec3  u_sunColor;
uniform float u_seed;
uniform float u_alphaCut;      // discard below this density (high in the depth-only pass)
out vec4 frag;

float h1(float n){ return fract(sin(n) * 43758.5453); }
float vn1(float x){ float i = floor(x), f = fract(x); f = f*f*(3.0-2.0*f);
    return mix(h1(i), h1(i+1.0), f); }
float fbm1(float x){ float s=0.0, a=0.5, n=0.0;
    for(int i=0;i<5;i++){ s += a*vn1(x); n += a; x *= 2.0; a *= 0.5; }
    return n > 0.0 ? s/n : 0.0; }

void main(){
    float t = v_t;
    // Soft fade at the inner and outer edges.
    float edge = smoothstep(0.0, 0.04, t) * (1.0 - smoothstep(0.92, 1.0, t));
    // Fine ringlets + broader density structure.
    float fine = 0.5 + 0.5 * sin((t + 0.13) * 230.0 + u_seed * 6.2831);
    fine = mix(0.55, 1.0, fine);
    float med  = fbm1(t * 22.0 + u_seed * 10.0);
    float dens = edge * mix(0.35, 1.0, med) * fine;
    // Two darker divisions (Cassini-like gaps). Square the argument directly:
    // pow() with a negative base (inner half of the ring) is undefined in GLSL.
    float g1 = (t - 0.46) / 0.015; dens *= 1.0 - 0.90 * exp(-g1*g1);
    float g2 = (t - 0.70) / 0.020; dens *= 1.0 - 0.80 * exp(-g2*g2);
    float alpha = clamp(dens, 0.0, 1.0) * u_opacity;
    if(alpha < u_alphaCut) discard;

    // Two-sided diffuse lighting (the ring is paper-thin; lit from either face).
    vec3  N = normalize(v_planeN);
    vec3  L = normalize(u_sunRel - v_camRel);
    float ndl = abs(dot(N, L));
    float lit = 0.15 + 1.10 * ndl;

    // Planet shadow: is the body between this ring point and the sun?
    float shadow = 1.0;
    vec3  oc = v_camRel - u_relPos;          // ring point relative to body centre
    float b  = dot(oc, L);
    float c  = dot(oc, oc) - u_planetRadius * u_planetRadius;
    float disc = b*b - c;
    if(disc > 0.0){
        float tin = -b - sqrt(disc);          // near intersection toward the sun
        if(tin > 0.0) shadow = 0.18;
    }
    lit *= shadow;

    // Subtle forward-scatter when looking toward the sun through the rings
    // (gated by the planet shadow). The strong "scatter" look comes from the
    // dense bands OCCLUDING the sun's flare (depth pass) so its light streams
    // through the gaps — not from making the whole ring brighter.
    vec3  V    = normalize(-v_camRel);
    float back = pow(max(0.0, dot(-L, V)), 4.0) * shadow;
    vec3 col = u_ringColor * u_sunColor * (lit + back * 0.7);
    frag = vec4(col, alpha);
}
)";

static void buildAnnulus(int S, int Rn, GLuint& vao, GLuint& vbo, GLuint& ibo, int& count){
    std::vector<float>    v;
    std::vector<unsigned> idx;
    for(int r = 0; r <= Rn; r++){
        float t = (float)r / Rn;
        for(int s = 0; s <= S; s++){
            double ang = TAU * (double)s / S;
            v.push_back((float)std::cos(ang));
            v.push_back((float)std::sin(ang));
            v.push_back(t);
        }
    }
    int stride = S + 1;
    for(int r = 0; r < Rn; r++){
        for(int s = 0; s < S; s++){
            unsigned a = (unsigned)(r*stride + s), b = a + 1;
            unsigned c = a + stride,                d = c + 1;
            idx.insert(idx.end(), { a, c, b,  b, c, d });
        }
    }
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(v.size()*sizeof(float)), v.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size()*sizeof(unsigned)), idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3*sizeof(float), (void*)0);
    glBindVertexArray(0);
    count = (int)idx.size();
}

bool RingRenderer::init(){
    if(!prog_.build(kVS.c_str(), kFS)) return false;
    buildAnnulus(256, 14, vao_, vbo_, ibo_, indexCount_);
    return true;
}

void RingRenderer::render(const RenderContext& ctx, const Body& body,
                          const dvec3& relPos, const quat& tiltOrientation){
    if(!body.hasRings || body.ringOuter <= body.ringInner) return;
    mat4 rot = mat4_fromQuat(tiltOrientation);
    vec3 relPosF = vec3(relPos);
    float seed = (float)((body.ringSeed & 0xFFFFu) * 0.0001);

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);                 // double-sided
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    prog_.use();
    prog_.set("u_viewProj", ctx.viewProj);
    prog_.set("u_rot", rot);
    prog_.set("u_relPos", relPosF);
    prog_.set("u_inner", (float)body.ringInner);
    prog_.set("u_outer", (float)body.ringOuter);
    prog_.set("u_logDepthFC", ctx.logDepthFC);
    prog_.set("u_planetRadius", (float)body.radius);
    prog_.set("u_ringColor", body.ringColor);
    prog_.set("u_opacity", body.ringOpacity);
    prog_.set("u_sunRel", ctx.sunRelCam);
    prog_.set("u_sunColor", ctx.sunColor);
    prog_.set("u_seed", seed);

    glBindVertexArray(vao_);

    // 1) Colour pass: translucent, no depth write (so the rings don't self-occlude
    //    or fight the alpha blend), drawing everything down to a wisp.
    prog_.set("u_alphaCut", 0.01f);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);

    // 2) Depth-only pass: stamp the depth of the DENSE ring bands (no colour, no
    //    blend) so the sun's lens flare (drawn later, at the star's depth, which is
    //    behind the rings) is occluded by the bands and streams through the gaps —
    //    the backlit "scatter through the rings" look.
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    prog_.set("u_alphaCut", 0.35f);          // only the dense bands occlude the flare
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    glBindVertexArray(0);
    glDisable(GL_BLEND);
}

void RingRenderer::destroy(){
    prog_.destroy();
    if(ibo_) glDeleteBuffers(1, &ibo_);
    if(vbo_) glDeleteBuffers(1, &vbo_);
    if(vao_) glDeleteVertexArrays(1, &vao_);
    vao_ = vbo_ = ibo_ = 0;
}

} // namespace se
