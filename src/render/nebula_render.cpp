#include "render/nebula_render.h"
#include "gfx/glsl_common.h"
#include "universe/astro.h"
#include "procedural/rng.h"
#include <vector>
#include <cmath>

namespace se {

// Instanced camera-facing quad. Per-instance: (centre.xyz, radius) and
// (colour.rgb premultiplied by intensity, seed). The quad is expanded in view
// space so it always faces the camera and scales correctly with distance.
static const char* kVS = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"(
layout(location=0) in vec2 a_corner;     // [-1,1] quad corner
layout(location=1) in vec4 a_centerR;    // centre.xyz (galaxy frame), radius
layout(location=2) in vec4 a_colorSeed;  // colour.rgb (scaled), seed
uniform mat4  u_view;
uniform mat4  u_proj;
uniform vec3  u_camWorld;                 // camera in galaxy frame
uniform float u_logDepthFC;
out vec2 v_uv;
out vec3 v_color;
out float v_seed;
void main(){
    vec3 rel  = a_centerR.xyz - u_camWorld;
    vec3 cv   = (u_view * vec4(rel, 1.0)).xyz;          // centre in view space
    vec3 pv   = cv + vec3(a_corner * a_centerR.w, 0.0); // billboard in view space
    // Flying through a cloud: once the centre passes behind the camera the whole
    // billboard would clip away in one frame. Pin the plane just in front of the
    // camera (it then fills the view like the fog it represents) and fade it out
    // as the camera passes through, so entry/exit is smooth instead of a pop.
    float R = max(a_centerR.w, 1.0);
    float through = clamp((cv.z + R) / (2.0 * R), 0.0, 1.0);
    if(through >= 1.0){
        // Fully passed: invisible, and the pinned plane would rasterize a
        // full-screen quad per blob behind the camera. Collapse it instead.
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        v_uv = vec2(0.0); v_color = vec3(0.0); v_seed = 0.0;
        return;
    }   // 0 in front .. 1 fully behind
    pv.z = min(pv.z, -0.02 * R);
    vec4 clip = u_proj * vec4(pv, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    v_uv    = a_corner;
    v_color = a_colorSeed.rgb * (1.0 - through);
    v_seed  = a_colorSeed.w;
}
)";

static const char* kFS = SE_GLSL_VERSION R"(
in vec2 v_uv;
in vec3 v_color;
in float v_seed;
uniform float u_brightness;
out vec4 frag;

float h2(vec2 p){ return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vn2(vec2 x){
    vec2 i = floor(x), f = fract(x); f = f*f*(3.0-2.0*f);
    return mix(mix(h2(i),            h2(i+vec2(1,0)), f.x),
               mix(h2(i+vec2(0,1)),  h2(i+vec2(1,1)), f.x), f.y);
}
float fbm2(vec2 p){
    float s=0.0, a=0.5, n=0.0;
    for(int i=0;i<4;i++){ s += a*vn2(p); n += a; p = p*2.0 + vec2(7.3, 1.7); a *= 0.5; }
    return n > 0.0 ? s/n : 0.0;
}
void main(){
    float r = length(v_uv);
    if(r > 1.0) discard;
    float fall = 1.0 - smoothstep(0.0, 1.0, r);
    fall *= fall;                                   // soft, concentrated core
    vec2  q = v_uv * 2.3 + vec2(v_seed * 0.137, v_seed * 0.071);
    float n     = fbm2(q * 1.5);
    float wisps = fbm2(q * 3.7 + n * 1.5);
    float dens  = fall * (0.35 + 0.90 * n) * (0.5 + 0.7 * wisps);
    dens *= u_brightness;
    if(dens < 0.004) discard;
    frag = vec4(v_color * dens, dens);
}
)";

bool NebulaRenderer::init(const Galaxy& galaxy){
    if(!prog_.build(kVS, kFS)) return false;

    const double R      = galaxy.radius();
    const quat   orient = galaxy.orientation();
    Rng rng(hashSeed(galaxy.seed(), 0x4EB0u));

    std::vector<float> inst;   // 8 floats per nebula

    // Centres are local-frame and rotated by the galaxy orientation to match the
    // resolved stars / glow. Colours: H-alpha red/magenta, reflection blue,
    // OIII teal, dust.
    auto pushNeb = [&](dvec3 c, double radius){
        dvec3 oc = orient.rotate(c);
        vec3 col; double pk = rng.next();
        if(pk < 0.40)      col = vec3{(float)rng.range(0.70,1.00), (float)rng.range(0.10,0.30), (float)rng.range(0.22,0.46)};
        else if(pk < 0.70) col = vec3{(float)rng.range(0.15,0.35), (float)rng.range(0.30,0.55), (float)rng.range(0.72,1.00)};
        else if(pk < 0.90) col = vec3{(float)rng.range(0.10,0.30), (float)rng.range(0.60,0.90), (float)rng.range(0.50,0.82)};
        else               col = vec3{(float)rng.range(0.55,0.80), (float)rng.range(0.35,0.55), (float)rng.range(0.30,0.50)};
        float intensity = (float)rng.range(0.05, 0.16);
        float seed      = (float)rng.range(0.0, 1000.0);
        inst.push_back((float)oc.x); inst.push_back((float)oc.y); inst.push_back((float)oc.z);
        inst.push_back((float)radius);
        inst.push_back(col.x * intensity); inst.push_back(col.y * intensity); inst.push_back(col.z * intensity);
        inst.push_back(seed);
    };
    auto armNebulae = [&](int n, int armN, double winding, double spread){
        for(int i = 0; i < n; i++){
            double t     = std::pow(rng.next(), 1.4);
            double r     = t * R;
            int    arm   = rng.rangeI(0, armN - 1);
            double base  = arm * (TAU / armN);
            double angle = base + t * winding + rng.gaussian() * spread;
            double scat  = R * 0.020 * (0.4 + t);
            double x = r * std::cos(angle) + rng.gaussian() * scat;
            double z = r * std::sin(angle) + rng.gaussian() * scat;
            double y = rng.gaussian() * R * 0.012;
            pushNeb(dvec3{x, y, z}, LY * rng.range(15.0, 260.0));
        }
    };

    switch(galaxy.type()){
        case GalaxyType::Spiral:       armNebulae(900, 4, 5.2, 0.36); break;
        case GalaxyType::BarredSpiral: armNebulae(700, 2, 3.4, 0.40); break;
        case GalaxyType::Lenticular:   armNebulae(80,  4, 0.0, 6.28); break;  // sparse, scattered
        case GalaxyType::Irregular: {
            // Gas-rich knots scattered through the lumpy halo.
            const int nClump = rng.rangeI(26, 50);
            std::vector<dvec3> clump;
            for(int c = 0; c < nClump; c++){
                double r = std::pow(rng.next(), 1.2) * R * 0.72;
                double u = rng.range(-1, 1), th = rng.range(0, TAU);
                double s = std::sqrt(std::max(0.0, 1 - u*u));
                clump.push_back(dvec3{ s*std::cos(th)*r, u*r*0.45, s*std::sin(th)*r });
            }
            for(int i = 0; i < 700; i++){
                const dvec3& cc = clump[rng.rangeI(0, nClump-1)];
                dvec3 c = cc + dvec3{ rng.gaussian()*R*0.06, rng.gaussian()*R*0.05, rng.gaussian()*R*0.06 };
                pushNeb(c, LY * rng.range(20.0, 300.0));
            }
        } break;
        case GalaxyType::Elliptical:
        default: break;   // ellipticals are gas-poor: no nebulae
    }

    count_ = (int)(inst.size() / 8);   // may be 0 (ellipticals): render() then no-ops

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
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 8*sizeof(float), (void*)0);
    glVertexAttribDivisor(1, 1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 8*sizeof(float), (void*)(4*sizeof(float)));
    glVertexAttribDivisor(2, 1);

    glBindVertexArray(0);
    return true;
}

void NebulaRenderer::render(const RenderContext& ctx, const dvec3& camWorld, float brightness){
    if(count_ == 0 || brightness <= 0.004) return;

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);        // additive accumulation of cloud light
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

void NebulaRenderer::destroy(){
    prog_.destroy();
    if(vboQuad_) glDeleteBuffers(1, &vboQuad_);
    if(vboInst_) glDeleteBuffers(1, &vboInst_);
    if(vao_)     glDeleteVertexArrays(1, &vao_);
    vao_ = vboQuad_ = vboInst_ = 0;
    count_ = 0;
}

} // namespace se
