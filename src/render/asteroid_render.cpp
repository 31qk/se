#include "render/asteroid_render.h"
#include "gfx/glsl_common.h"
#include "procedural/rng.h"
#include <cmath>

namespace se {

// One interleaved vertex per asteroid: pos(3, star-frame meters) + colour(3) +
// base size(1). The vec4 attribute reads (r,g,b,size) straight from offset 3.
static const char* kVS = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"(
layout(location=0) in vec3 a_pos;        // star-frame meters
layout(location=1) in vec4 a_colSize;    // rgb + base point size
uniform mat4  u_viewProj;
uniform float u_logDepthFC;
uniform vec3  u_starRel;                  // star centre relative to camera
uniform float u_spin;                     // rigid belt rotation (rad)
uniform float u_pointScale;
uniform vec3  u_sunColor;
uniform float u_brightness;
out vec3 v_color;
out float v_dim;
void main(){
    float cs = cos(u_spin), sn = sin(u_spin);
    vec3 p = vec3(a_pos.x*cs - a_pos.z*sn, a_pos.y, a_pos.x*sn + a_pos.z*cs);
    vec3 relPos = u_starRel + p;
    vec4 clip = u_viewProj * vec4(relPos, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    float dist = max(length(relPos), 1.0);
    gl_PointSize = clamp(a_colSize.w * u_pointScale * (5.0e10 / dist), 1.0, 5.0);
    // Dim rocky albedo, lightly tinted by the star colour.
    v_color = a_colSize.rgb * (0.45 + 0.55 * u_sunColor);
    v_dim   = u_brightness;
}
)";

static const char* kFS = SE_GLSL_VERSION R"(
in vec3 v_color;
in float v_dim;
out vec4 frag;
void main(){
    vec2 d = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(d, d);
    if(r2 > 1.0) discard;
    // The daylight fade must dim ALPHA, not colour: this pass alpha-blends, so
    // a dimmed colour with full alpha composites rocks as BLACK dots across a
    // bright daytime sky instead of fading them out.
    float a = (1.0 - smoothstep(0.1, 1.0, r2)) * v_dim;
    frag = vec4(v_color, a);
}
)";

bool AsteroidBeltRenderer::init(){
    return prog_.build(kVS, kFS);
}

void AsteroidBeltRenderer::build(System* system, int activeStar){
    builtStar_ = activeStar;
    ranges_.clear();

    std::vector<float> data;   // 7 floats per asteroid: x,y,z, r,g,b, size
    if(system){
        for(const AsteroidBelt& belt : system->belts()){
            if(belt.count <= 0 || belt.outer <= belt.inner) continue;
            int off = (int)(data.size() / 7);
            Rng r(belt.seed ? belt.seed : 1);
            for(int i = 0; i < belt.count; i++){
                double rr  = belt.inner + (belt.outer - belt.inner) * r.next();
                rr        *= 1.0 + r.gaussian() * 0.01;          // mild radial fuzz
                double ang = r.range(0.0, TAU);
                double y   = r.gaussian() * belt.thickness;
                double x   = rr * std::cos(ang);
                double z   = rr * std::sin(ang);
                float  sz  = (float)r.range(0.7, 2.4);
                float  bri = (float)r.range(0.60, 1.25);          // per-rock shade
                data.push_back((float)x); data.push_back((float)y); data.push_back((float)z);
                data.push_back(clampf(belt.color.x * bri, 0.f, 1.f));
                data.push_back(clampf(belt.color.y * bri, 0.f, 1.f));
                data.push_back(clampf(belt.color.z * bri, 0.f, 1.f));
                data.push_back(sz);
            }
            ranges_.push_back({ off, belt.count, belt.meanMotion });
        }
    }

    if(data.empty()){ ranges_.clear(); return; }

    if(!vao_) glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    if(!vbo_) glGenBuffers(1, &vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(data.size()*sizeof(float)), data.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7*sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 7*sizeof(float), (void*)(3*sizeof(float)));
    glBindVertexArray(0);
}

void AsteroidBeltRenderer::render(const RenderContext& ctx, System* system, int activeStar,
                                  const vec3& starRelCam, double simTime,
                                  const vec3& sunColor, float brightness){
    if(activeStar != builtStar_) build(system, activeStar);
    if(ranges_.empty() || brightness <= 0.004) return;

    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    prog_.use();
    prog_.set("u_viewProj", ctx.viewProj);
    prog_.set("u_logDepthFC", ctx.logDepthFC);
    prog_.set("u_starRel", starRelCam);
    prog_.set("u_pointScale", 1.0f);
    prog_.set("u_sunColor", sunColor);
    prog_.set("u_brightness", brightness);

    glBindVertexArray(vao_);
    for(const Range& rg : ranges_){
        float spin = (float)std::fmod(rg.meanMotion * simTime, TAU);
        prog_.set("u_spin", spin);
        glDrawArrays(GL_POINTS, rg.offset, rg.count);
    }
    glBindVertexArray(0);

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void AsteroidBeltRenderer::destroy(){
    prog_.destroy();
    if(vbo_) glDeleteBuffers(1, &vbo_);
    if(vao_) glDeleteVertexArrays(1, &vao_);
    vao_ = vbo_ = 0;
    builtStar_ = -2;
    ranges_.clear();
}

} // namespace se
