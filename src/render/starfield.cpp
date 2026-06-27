#include "render/starfield.h"
#include "gfx/glsl_common.h"
#include <vector>

namespace se {

// Positions are STATIC in the galaxy frame (f32). The camera offset is a uniform
// subtracted in the shader; the resulting global f32 error (~0.001 ly) is
// imperceptible for distant background stars, and lets us draw hundreds of
// thousands of stars with no per-frame upload.
static const char* kVS = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"(
layout(location=0) in vec3 a_pos;        // galaxy-frame position (meters)
layout(location=1) in vec4 a_colorLum;   // rgb + luminosity
uniform mat4  u_viewProj;
uniform float u_logDepthFC;
uniform float u_pointScale;
uniform int   u_skipIndex;               // active star to hide (-1 = none)
uniform float u_brightness;              // global star intensity (day fade)
uniform vec3  u_camWorld;                // camera position in galaxy frame
out vec3 v_color;
out float v_flare;
void main(){
    if(gl_VertexID == u_skipIndex || u_brightness <= 0.004){
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        gl_PointSize = 0.0;
        v_flare = 0.0;
        return;
    }
    vec3 relPos = a_pos - u_camWorld;
    vec4 clip = u_viewProj * vec4(relPos, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    float dist = max(length(relPos), 1.0);
    const float LY = 9.46e15;
    float lum = a_colorLum.w;
    // Size: apparent (~1/dist), but luminous stars also keep a slowly-fading
    // "beacon" size (~1/sqrt dist) so the bright ones stay big enough to read —
    // and to flare — as navigation markers well past 100 ly.
    float sizeDist   = lum * u_pointScale * (3.0e17 / dist);
    float sizeBeacon = lum * lum * (3.9e10 / sqrt(dist));
    float size = max(sizeDist, sizeBeacon);
    gl_PointSize = clamp(size, 1.7, 30.0);
    // Brightness holds steady out to ~120 ly so the local field is a clear set of
    // navigable points, then fades GENTLY into a smooth haze for the deep band /
    // core (stars no longer collapse to nothing a few ly out).
    float fade = clamp(1.0 - (dist - 120.0*LY) / (1800.0*LY), 0.22, 1.0);
    v_color = a_colorLum.rgb * (0.45 + 0.7 * lum) * u_brightness * fade;
    // Flare on stars that are prominent on screen — intrinsically bright OR close
    // (large). This is why the active sun always flares.
    v_flare = clamp(max(smoothstep(0.32, 0.62, lum), smoothstep(5.0, 14.0, size)), 0.0, 1.0);
}
)";

static const char* kFS = SE_GLSL_VERSION R"(
in vec3 v_color;
in float v_flare;                          // 0 = plain dot (far), 1 = full flare (near/bright)
out vec4 frag;
void main(){
    vec2 d = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(d, d);
    if(r2 > 1.0) discard;
    float core = exp(-r2 * 7.0);           // tight bright core
    float halo = exp(-r2 * 2.0) * 0.35;    // soft surrounding light
    // Four-point screen-aligned diffraction spikes on prominent stars: fatter,
    // longer and stronger so they're clearly visible.
    float ax = abs(d.x), ay = abs(d.y);
    float spikeH = exp(-ay*ay * 90.0) * (1.0 - ax*0.7);   // horizontal streak
    float spikeV = exp(-ax*ax * 90.0) * (1.0 - ay*0.7);   // vertical streak
    float a = core + halo + (spikeH + spikeV) * v_flare * 1.3;
    frag = vec4(v_color * a, clamp(a, 0.0, 1.0));
}
)";

bool StarfieldRenderer::init(const Galaxy& galaxy){
    galaxy_ = &galaxy;
    count_  = (int)galaxy.stars().size();
    if(!prog_.build(kVS, kFS)) return false;

    std::vector<float> pos((size_t)count_ * 3);
    std::vector<float> attr((size_t)count_ * 4);
    for(int i = 0; i < count_; i++){
        const GalaxyStar& s = galaxy.stars()[i];
        pos[i*3+0] = (float)s.pos.x; pos[i*3+1] = (float)s.pos.y; pos[i*3+2] = (float)s.pos.z;
        attr[i*4+0] = s.color.x; attr[i*4+1] = s.color.y;
        attr[i*4+2] = s.color.z; attr[i*4+3] = s.luminosity;
    }

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &vboPos_);
    glBindBuffer(GL_ARRAY_BUFFER, vboPos_);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(pos.size()*sizeof(float)), pos.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3*sizeof(float), (void*)0);
    glGenBuffers(1, &vboAttr_);
    glBindBuffer(GL_ARRAY_BUFFER, vboAttr_);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(attr.size()*sizeof(float)), attr.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 4*sizeof(float), (void*)0);
    glBindVertexArray(0);
    return true;
}

void StarfieldRenderer::render(const RenderContext& ctx, const dvec3& camWorld, int skipIndex, float brightness){
    if(count_ == 0) return;

    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);   // additive glow
    glDepthMask(GL_FALSE);

    prog_.use();
    prog_.set("u_viewProj", ctx.viewProj);
    prog_.set("u_logDepthFC", ctx.logDepthFC);
    prog_.set("u_pointScale", 1.0f);
    prog_.set("u_skipIndex", skipIndex);
    prog_.set("u_brightness", brightness);
    glUniform3f(prog_.loc("u_camWorld"), (float)camWorld.x, (float)camWorld.y, (float)camWorld.z);

    glBindVertexArray(vao_);
    // Frustum-cull whole octree branches: catalogue order is the octree's leaf
    // order, so each visible branch is one contiguous vertex range. Off-screen
    // stars (e.g. the half of the field behind the camera) never reach the
    // vertex shader, so cost tracks what's on screen rather than the catalogue
    // size — the key to scaling past today's field.
    const StarOctree& accel = galaxy_->accel();
    Frustum frustum = Frustum::fromViewProj(ctx.viewProj.m);
    accel.collectVisibleRanges(frustum, camWorld, visFirst_, visCount_);
    if(!visFirst_.empty())
        glMultiDrawArrays(GL_POINTS, visFirst_.data(), visCount_.data(), (GLsizei)visFirst_.size());
    glBindVertexArray(0);

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void StarfieldRenderer::destroy(){
    prog_.destroy();
    if(vboPos_)  glDeleteBuffers(1, &vboPos_);
    if(vboAttr_) glDeleteBuffers(1, &vboAttr_);
    if(vao_)     glDeleteVertexArrays(1, &vao_);
    vao_ = vboPos_ = vboAttr_ = 0;
    count_ = 0;
}

} // namespace se
