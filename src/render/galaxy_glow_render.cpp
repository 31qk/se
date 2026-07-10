#include "render/galaxy_glow_render.h"
#include "gfx/glsl_common.h"
#include "universe/astro.h"
#include "procedural/rng.h"
#include <vector>
#include <cmath>

namespace se {

static vec3 lerp01(vec3 a, vec3 b, float t){
    return vec3{ a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t, a.z + (b.z-a.z)*t };
}

// Instanced camera-facing quad. Three per-instance vec4s carry everything so a
// single draw renders the whole galaxy body:
//   a_centerR  = centre.xyz (galaxy frame), radius
//   a_colSeed  = colour.rgb (premultiplied by intensity), fbm seed
//   a_params   = (gaussian sharpness, fbm-structure amount, dust-lane amount, -)
static const char* kVS = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"(
layout(location=0) in vec2 a_corner;     // [-1,1]
layout(location=1) in vec4 a_centerR;
layout(location=2) in vec4 a_colSeed;
layout(location=3) in vec4 a_params;
uniform mat4  u_view;
uniform mat4  u_proj;
uniform vec3  u_camWorld;
uniform float u_logDepthFC;
out vec2  v_uv;
out vec3  v_color;
out float v_seed;
out vec3  v_params;
void main(){
    vec3 rel  = a_centerR.xyz - u_camWorld;
    vec3 cv   = (u_view * vec4(rel, 1.0)).xyz;
    vec3 pv   = cv + vec3(a_corner * a_centerR.w, 0.0);
    // Same through-fade as the nebulae: when the camera enters a glow blob, pin
    // the billboard plane in front of the camera and fade it out as the centre
    // passes behind, instead of letting the whole blob clip away in one frame.
    float R = max(a_centerR.w, 1.0);
    float through = clamp((cv.z + R) / (2.0 * R), 0.0, 1.0);
    if(through >= 1.0){
        // Fully passed: invisible, and the pinned plane would rasterize a
        // full-screen quad per blob behind the camera. Collapse it instead.
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        v_uv = vec2(0.0); v_color = vec3(0.0); v_seed = 0.0;
        v_params = vec3(1.0, 0.0, 0.0);
        return;
    }
    pv.z = min(pv.z, -0.02 * R);
    vec4 clip = u_proj * vec4(pv, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    v_uv     = a_corner;
    v_color  = a_colSeed.rgb * (1.0 - through);
    v_seed   = a_colSeed.w;
    v_params = a_params.xyz;
}
)";

static const char* kFS = SE_GLSL_VERSION R"(
in vec2  v_uv;
in vec3  v_color;
in float v_seed;
in vec3  v_params;     // (sharpness, fbm amount, dust amount)
uniform float u_brightness;
out vec4 frag;

float h2(vec2 p){ return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vn2(vec2 x){
    vec2 i = floor(x), f = fract(x); f = f*f*(3.0-2.0*f);
    return mix(mix(h2(i),           h2(i+vec2(1,0)), f.x),
               mix(h2(i+vec2(0,1)), h2(i+vec2(1,1)), f.x), f.y);
}
float fbm2(vec2 p){
    float s=0.0, a=0.5, n=0.0;
    for(int i=0;i<4;i++){ s += a*vn2(p); n += a; p = p*2.0 + vec2(7.3, 1.7); a *= 0.5; }
    return n > 0.0 ? s/n : 0.0;
}
void main(){
    float r2 = dot(v_uv, v_uv);
    if(r2 > 1.0) discard;
    float k       = v_params.x;
    float fbmAmt  = v_params.y;
    float dustAmt = v_params.z;

    float g = exp(-r2 * k);                       // smooth radial glow
    vec2  q = v_uv * 2.0 + vec2(v_seed * 0.13, v_seed * 0.07);
    float n     = fbm2(q * 1.6);
    float wisp  = mix(1.0, 0.30 + 1.35 * n, fbmAmt);   // billowy structure
    float lane  = fbm2(q * 0.85 + vec2(5.3, 1.9));
    float dust  = mix(1.0, smoothstep(0.30, 0.62, lane), dustAmt);  // dark lanes

    float dens = g * wisp * dust * u_brightness;
    if(dens < 0.003) discard;
    frag = vec4(v_color * dens, dens);
}
)";

bool GalaxyGlowRenderer::init(const Galaxy& galaxy){
    if(!prog_.build(kVS, kFS)) return false;

    const double R     = galaxy.radius();
    const quat   orient = galaxy.orientation();
    Rng rng(hashSeed(galaxy.seed(), 0x6107u));
    std::vector<float> inst;   // 12 floats per sprite

    // Centres are generated in the galaxy's centered-local frame and rotated by
    // the galaxy's orientation so the diffuse body matches the resolved stars.
    auto push = [&](dvec3 c, double radius, vec3 col, float intensity,
                    float k, float fbm, float dust){
        dvec3 oc = orient.rotate(c);
        float seed = (float)rng.range(0.0, 1000.0);
        inst.push_back((float)oc.x); inst.push_back((float)oc.y); inst.push_back((float)oc.z);
        inst.push_back((float)radius);
        inst.push_back(col.x * intensity); inst.push_back(col.y * intensity); inst.push_back(col.z * intensity);
        inst.push_back(seed);
        inst.push_back(k); inst.push_back(fbm); inst.push_back(dust); inst.push_back(0.0f);
    };

    const vec3 gold  = vec3{1.00f, 0.80f, 0.48f};   // warm bulge core
    const vec3 warm  = vec3{1.00f, 0.90f, 0.74f};   // inner disk
    const vec3 blue  = vec3{0.52f, 0.68f, 1.00f};   // young outer arms
    const vec3 amber = vec3{1.00f, 0.68f, 0.40f};   // old bar / elliptical

    // Flattened oblate bulge lens, shared by the disky morphologies.
    auto bulgeLens = [&](int n, double extent, vec3 c0, vec3 c1, double squash){
        for(int i = 0; i < n; i++){
            double t = std::pow(rng.next(), 1.7);
            double r = t * R * extent;
            double u = rng.range(-1, 1), th = rng.range(0, TAU);
            double s = std::sqrt(std::max(0.0, 1 - u*u));
            dvec3 c{ s*std::cos(th)*r, u*r*squash, s*std::sin(th)*r };
            double rad = R * rng.range(0.020, 0.060);
            push(c, rad, lerp01(c0, c1, (float)t), (float)rng.range(0.055,0.115)*(float)(1.0-0.45*t), 2.8f, 0.35f, 0.0f);
        }
    };
    auto haloRing = [&](int n, double lo, double hi, vec3 col, double squash){
        for(int i = 0; i < n; i++){
            double rad = R * rng.range(lo, hi);
            dvec3 off{ rng.gaussian()*R*0.02, rng.gaussian()*R*0.008*squash, rng.gaussian()*R*0.02 };
            push(off, rad, col, (float)rng.range(0.016, 0.030), 2.0f, 0.25f, 0.0f);
        }
    };
    // Wound arm haze (spiral & barred). innerR/base let barred arms start at the
    // bar ends; armN is the arm count.
    auto armHaze = [&](int n, int armN, double winding, double spread, double innerR,
                       vec3 cInner, vec3 cOuter, float fbm, float dust){
        for(int i = 0; i < n; i++){
            double t     = std::pow(rng.next(), 1.4);
            double r     = innerR + t * (R - innerR);
            int    arm   = rng.rangeI(0, armN - 1);
            double base  = arm * (TAU / armN);
            double angle = base + t * winding + rng.gaussian() * spread;
            double scat  = R * 0.012 * (0.4 + t);
            double x = r * std::cos(angle) + rng.gaussian() * scat;
            double z = r * std::sin(angle) + rng.gaussian() * scat;
            double y = rng.gaussian() * R * 0.008;
            push(dvec3{x, y, z}, R * rng.range(0.016, 0.052),
                 lerp01(cInner, cOuter, (float)std::min(1.0, t*1.3)), (float)rng.range(0.022, 0.052), 2.4f, fbm, dust);
        }
    };

    switch(galaxy.type()){
        case GalaxyType::BarredSpiral: {
            haloRing(6, 0.20, 0.36, gold, 1.0);
            bulgeLens(140, 0.12, gold, warm, 0.5);
            // Bar: a line of warm blobs along local x, tapering toward the tips.
            for(int i = 0; i < 60; i++){
                double along = rng.range(-1, 1);
                double taper = 1.0 - 0.45*std::fabs(along);
                dvec3 c{ along*R*0.34, rng.gaussian()*R*0.03*taper, rng.gaussian()*R*0.05*taper };
                push(c, R*rng.range(0.04,0.09), lerp01(amber, warm, (float)rng.next()),
                     (float)rng.range(0.05,0.10), 2.3f, 0.4f, 0.1f);
            }
            armHaze(1500, 2, 3.4, 0.32, R*0.34, warm, blue, 0.8f, 0.45f);
        } break;

        case GalaxyType::Elliptical: {
            haloRing(10, 0.30, 0.60, amber, 0.7);
            // Triaxial spheroid of smooth amber glow, no arms.
            for(int i = 0; i < 300; i++){
                double t = std::pow(rng.next(), 2.0);
                double r = t * R * 0.55;
                double u = rng.range(-1, 1), th = rng.range(0, TAU);
                double s = std::sqrt(std::max(0.0, 1 - u*u));
                dvec3 c{ s*std::cos(th)*r, u*r*0.62, s*std::sin(th)*r*0.82 };
                push(c, R*rng.range(0.03,0.10), lerp01(gold, amber, (float)t),
                     (float)rng.range(0.04,0.10)*(float)(1.0-0.4*t), 2.4f, 0.20f, 0.0f);
            }
        } break;

        case GalaxyType::Irregular: {
            // Scattered, asymmetric clumps of mixed colour, no organised body.
            const int nClump = rng.rangeI(26, 50);
            std::vector<dvec3> clump;
            for(int c = 0; c < nClump; c++){
                double r = std::pow(rng.next(), 1.2) * R * 0.72;
                double u = rng.range(-1, 1), th = rng.range(0, TAU);
                double s = std::sqrt(std::max(0.0, 1 - u*u));
                clump.push_back(dvec3{ s*std::cos(th)*r, u*r*0.45, s*std::sin(th)*r });
            }
            for(int i = 0; i < 1200; i++){
                const dvec3& cc = clump[rng.rangeI(0, nClump-1)];
                dvec3 c = cc + dvec3{ rng.gaussian()*R*0.07, rng.gaussian()*R*0.05, rng.gaussian()*R*0.07 };
                bool blueKnot = rng.next() < 0.45;
                push(c, R*rng.range(0.02,0.07), blueKnot ? blue : warm,
                     (float)rng.range(0.02,0.06), 2.6f, 0.85f, 0.3f);
            }
        } break;

        case GalaxyType::Lenticular: {
            haloRing(8, 0.22, 0.42, warm, 0.8);
            bulgeLens(220, 0.28, gold, warm, 0.55);
            // Smooth thin disk haze, no arms (random azimuth).
            for(int i = 0; i < 1100; i++){
                double t = std::pow(rng.next(), 1.5);
                double r = t * R;
                double angle = rng.range(0, TAU);
                double x = r*std::cos(angle) + rng.gaussian()*R*0.006*(0.4+t);
                double z = r*std::sin(angle) + rng.gaussian()*R*0.006*(0.4+t);
                double y = rng.gaussian() * R * 0.005;
                push(dvec3{x,y,z}, R*rng.range(0.016,0.05), warm, (float)rng.range(0.018,0.04), 2.0f, 0.1f, 0.2f);
            }
        } break;

        case GalaxyType::Spiral:
        default: {
            haloRing(7, 0.20, 0.38, gold, 1.0);
            bulgeLens(240, 0.16, gold, warm, 0.40);
            armHaze(2200, 4, 5.2, 0.20, 0.0, warm, blue, 0.90f, 0.55f);
        } break;
    }

    count_ = (int)(inst.size() / 12);

    const float quad[] = { -1,-1,  1,-1,  1,1,  -1,-1,  1,1,  -1,1 };

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);

    glGenBuffers(1, &vboQuad_);
    glBindBuffer(GL_ARRAY_BUFFER, vboQuad_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2*sizeof(float), (void*)0);

    glGenBuffers(1, &vboInst_);
    glBindBuffer(GL_ARRAY_BUFFER, vboInst_);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(inst.size()*sizeof(float)), inst.data(), GL_STATIC_DRAW);
    const GLsizei stride = 12*sizeof(float);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, (void*)0);
    glVertexAttribDivisor(1, 1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, (void*)(4*sizeof(float)));
    glVertexAttribDivisor(2, 1);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, (void*)(8*sizeof(float)));
    glVertexAttribDivisor(3, 1);

    glBindVertexArray(0);
    return true;
}

void GalaxyGlowRenderer::render(const RenderContext& ctx, const dvec3& camWorld, float brightness){
    if(count_ == 0 || brightness <= 0.004) return;

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);        // additive starlight
    glDepthMask(GL_FALSE);

    prog_.use();
    prog_.set("u_view", ctx.view);
    prog_.set("u_proj", ctx.proj);
    prog_.set("u_logDepthFC", ctx.logDepthFC);
    prog_.set("u_brightness", brightness);
    glUniform3f(prog_.loc("u_camWorld"), (float)camWorld.x, (float)camWorld.y, (float)camWorld.z);

    glBindVertexArray(vao_);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, count_);
    glBindVertexArray(0);

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void GalaxyGlowRenderer::destroy(){
    prog_.destroy();
    if(vboQuad_) glDeleteBuffers(1, &vboQuad_);
    if(vboInst_) glDeleteBuffers(1, &vboInst_);
    if(vao_)     glDeleteVertexArrays(1, &vao_);
    vao_ = vboQuad_ = vboInst_ = 0;
    count_ = 0;
}

} // namespace se
