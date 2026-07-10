#include "render/galaxy_sprite_render.h"
#include "gfx/glsl_common.h"
#include "procedural/rng.h"
#include "universe/galaxy.h"
#include <vector>
#include <cmath>
#include <algorithm>

namespace se {

// One camera-facing quad per distant galaxy. The fragment shader recovers the
// galaxy's disk-plane coordinates (by inverting the screen-projected disk basis)
// and draws the morphology procedurally — so a distant spiral reads as a tiny
// inclined spiral, an elliptical as a smooth spheroid, etc. The active galaxy is
// hidden (u_skipGalaxy) so its resolved field takes over seamlessly.
static const char* kVS = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"(
layout(location=0) in vec2 a_corner;     // [-1,1] quad corner
layout(location=1) in vec4 a_centerR;    // centre.xyz (universe frame), radius
layout(location=2) in vec4 a_axisU;      // world disk basis u (.xyz), galaxyIndex (.w)
layout(location=3) in vec4 a_axisV;      // world disk basis v (.xyz), type (.w)
layout(location=4) in vec4 a_tint;       // tint.rgb (pre-scaled), fbm seed (.w)
uniform mat4  u_view;
uniform mat4  u_proj;
uniform vec3  u_camWorld;
uniform float u_logDepthFC;
uniform float u_minNDC;                   // beacon: minimum on-screen half-size
uniform float u_farStart, u_farEnd;       // distance fade band (m): shrinks inside a galaxy
uniform int   u_skipGalaxy;
out vec2  v_uv;
out vec3  v_color;
out float v_seed;
out float v_type;
out vec2  v_e1;                           // projected disk basis (screen xy)
out vec2  v_e2;
out float v_dim;                          // distance brightness dim
out float v_detail;                       // 0 = smooth blob (small on screen), 1 = full arms
void main(){
    if(int(a_axisU.w + 0.5) == u_skipGalaxy){
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        v_uv=vec2(0); v_color=vec3(0); v_seed=0.0; v_type=0.0; v_e1=vec2(0); v_e2=vec2(0); v_dim=0.0; v_detail=0.0;
        return;
    }
    vec3 rel = a_centerR.xyz - u_camWorld;
    vec3 cv  = (u_view * vec4(rel, 1.0)).xyz;
    float distZ = max(-cv.z, 1.0);        // forward distance: for screen-size math
    float distR = max(length(cv), 1.0);   // radial distance: for the far fade
    float fa    = max(u_proj[0][0], 1e-6);
    // Brightness model: nearby galaxies are bright (size-based gradient), with a
    // floor so any galaxy WITHIN the visible range stays clearly readable (not a
    // faint speck). A separate far cutoff then fades out only the REALLY distant
    // galaxies, so the deep background declutters and gains depth — the floor
    // deliberately does not keep those alive. distZ is metres of forward distance
    // (~9.46e21 m per Mly): floor holds out to ~150 Mly, gone by ~260 Mly.
    float trueNDC = a_centerR.w * fa / distZ;
    float vis     = max(0.30, smoothstep(0.0008, 0.015, trueNDC));
    // Far cutoff fades out the really distant galaxies. The band is passed in so it
    // can be pulled MUCH closer while inside a galaxy/system (declutters the sky and
    // lets the host galaxy dominate), and opened back up in intergalactic space.
    // Keyed on RADIAL distance: forward distance would vary with view direction,
    // making galaxies brighten toward the screen edges and pulse as the camera turns
    // (it must also match the CPU cull, which is radial).
    float farCut  = 1.0 - smoothstep(u_farStart, u_farEnd, distR);
    v_dim = vis * farCut;
    // Beacon size floor: the galaxies that ARE still visible never collapse below
    // a couple of pixels (avoids sub-pixel flicker), but it no longer forces the
    // faint far ones to stay bright.
    float eR = max(a_centerR.w, u_minNDC * distZ / fa);
    // Detail fade keyed on on-screen size so small galaxies read as smooth blobs
    // and the spiral arms don't alias.
    float ndcSize = eR * fa / distZ;
    v_detail = smoothstep(0.015, 0.06, ndcSize);
    v_e1 = (u_view * vec4(a_axisU.xyz, 0.0)).xy;   // unit world axes -> screen
    v_e2 = (u_view * vec4(a_axisV.xyz, 0.0)).xy;
    vec3 pv   = cv + vec3(a_corner * eR, 0.0);
    vec4 clip = u_proj * vec4(pv, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    v_uv = a_corner; v_color = a_tint.rgb; v_seed = a_tint.w; v_type = a_axisV.w;
}
)";

static const char* kFS = SE_GLSL_VERSION R"(
in vec2  v_uv;
in vec3  v_color;
in float v_seed;
in float v_type;
in vec2  v_e1;
in vec2  v_e2;
in float v_dim;
in float v_detail;
uniform float u_brightness;
out vec4 frag;

float h2(vec2 p){ return fract(sin(dot(p, vec2(127.1,311.7))) * 43758.5453); }
float vn2(vec2 x){ vec2 i=floor(x), f=fract(x); f=f*f*(3.0-2.0*f);
    return mix(mix(h2(i),h2(i+vec2(1,0)),f.x), mix(h2(i+vec2(0,1)),h2(i+vec2(1,1)),f.x), f.y); }
float fbm2(vec2 p){ float s=0.0,a=0.5,n=0.0; for(int i=0;i<4;i++){ s+=a*vn2(p); n+=a; p=p*2.0+vec2(7.3,1.7); a*=0.5; } return n>0.0?s/n:0.0; }

void main(){
    // Invert the projected disk basis to get disk-plane coords (a,b) from uv.
    // Edge-on disks drive det->0; clamping keeps the inverse finite and lets the
    // disk naturally collapse to a thin line.
    float det = v_e1.x*v_e2.y - v_e2.x*v_e1.y;
    det = (det >= 0.0 ? 1.0 : -1.0) * max(abs(det), 0.05);
    float inv = 1.0 / det;
    float a = inv * ( v_e2.y*v_uv.x - v_e2.x*v_uv.y);
    float b = inv * (-v_e1.y*v_uv.x + v_e1.x*v_uv.y);
    float r = sqrt(a*a + b*b);
    if(r > 1.0) discard;
    float ang = atan(b, a);
    int   type = int(v_type + 0.5);

    // Tiny/far galaxies fade their high-frequency detail to a smooth blob to stop
    // the arms/clumps aliasing into sparkle (keyed on on-screen size).
    float detail = v_detail;
    float core   = exp(-r*r*14.0);                       // central bulge
    vec3  warm   = vec3(1.0, 0.86, 0.62);
    float bright; vec3 col;

    if(type == 2){                                       // elliptical: smooth spheroid
        bright = exp(-r*2.6) + core*0.6;
        col = v_color;
    } else if(type == 3){                                // irregular: noisy clumps
        float n = fbm2(vec2(a,b)*3.2 + v_seed*0.7);
        float lumpy = (1.0 - smoothstep(0.0,1.0,r)) * (0.25 + 1.1*n);
        float smoothd = (1.0 - smoothstep(0.0,1.0,r)) * 0.7;
        bright = mix(smoothd, lumpy, detail) + core*0.4;
        col = v_color;
    } else if(type == 4){                                // lenticular: bulge + smooth disk
        bright = core*1.0 + exp(-r*2.8)*0.6;
        col = v_color;
    } else {                                             // spiral / barred: arms
        float armN  = (type==1) ? 2.0 : 4.0;
        float wind  = (type==1) ? 2.2 : 5.2;
        float phase = ang*armN - wind*log(r + 0.06);
        float arm   = pow(0.5 + 0.5*cos(phase), 4.0);
        float diskF = (1.0 - smoothstep(0.0,1.0,r)) * smoothstep(0.03,0.18,r);
        float armB  = mix(diskF*0.5, arm*diskF*0.95, detail);   // smooth far, arms near
        bright = core*1.2 + armB;
        if(type == 1){                                   // barred: bar across the centre
            float bar = exp(-abs(b)*7.0) * (1.0 - smoothstep(0.0,0.55,abs(a))) * (1.0 - smoothstep(0.0,0.6,r)) * 0.7;
            bright += bar;
        }
        col = mix(v_color, warm, core/(core + armB + 1e-3));
    }

    float dens = bright * u_brightness * v_dim;
    if(dens < 0.004) discard;
    frag = vec4(col * clamp(dens, 0.0, 2.0), clamp(dens, 0.0, 1.0));
}
)";

static vec3 typeTint(GalaxyType t){
    switch(t){
        case GalaxyType::Spiral:       return vec3{0.66f, 0.78f, 1.00f};
        case GalaxyType::BarredSpiral: return vec3{0.96f, 0.86f, 0.70f};
        case GalaxyType::Elliptical:   return vec3{1.00f, 0.80f, 0.55f};
        case GalaxyType::Irregular:    return vec3{0.70f, 0.84f, 1.00f};
        case GalaxyType::Lenticular:   return vec3{1.00f, 0.90f, 0.74f};
        default:                       return vec3{0.9f, 0.9f, 0.9f};
    }
}

// Galaxy field is culled to this radius around the camera each frame (a bit past
// the shader's far fade so edge galaxies still fade in rather than pop).
static const double kCullDist = 3.6e24;   // ~380 Mly
static const double kCullPad  = 1.5e22;   // ~1.6 Mly: covers a sprite's footprint

bool GalaxySpriteRenderer::init(const std::vector<GalaxyInfo>& galaxies){
    if(!prog_.build(kVS, kFS)) return false;

    // Master instance data, one quad per galaxy, in the octree leaf order the
    // catalogue is already sorted into (so visible ranges are contiguous here).
    all_.clear();
    all_.reserve(galaxies.size() * 16);
    for(size_t i = 0; i < galaxies.size(); i++){
        const GalaxyInfo& g = galaxies[i];
        Rng rng(hashSeed(g.seed, 0x5917u));
        dvec3 e1 = g.orientation.rotate(dvec3{1,0,0});   // disk-plane basis (world)
        dvec3 e2 = g.orientation.rotate(dvec3{0,0,1});
        vec3  tint = typeTint(g.type) * (float)rng.range(1.0, 1.4);
        float seed = (float)rng.range(0.0, 1000.0);
        double R = g.radius * 1.15;                       // slight glow margin past the stars
        all_.push_back((float)g.center.x); all_.push_back((float)g.center.y); all_.push_back((float)g.center.z);
        all_.push_back((float)R);
        all_.push_back((float)e1.x); all_.push_back((float)e1.y); all_.push_back((float)e1.z); all_.push_back((float)i);
        all_.push_back((float)e2.x); all_.push_back((float)e2.y); all_.push_back((float)e2.z); all_.push_back((float)(int)g.type);
        all_.push_back(tint.x); all_.push_back(tint.y); all_.push_back(tint.z); all_.push_back(seed);
    }

    // Streaming VBO sized for the most we'd ever submit in one frame. Visible
    // counts stay in the thousands even with millions in the catalogue.
    capacity_ = (int)std::min<size_t>(galaxies.size(), 400000);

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
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)capacity_ * 16 * sizeof(float)),
                 nullptr, GL_STREAM_DRAW);
    const GLsizei stride = 16*sizeof(float);
    for(int loc = 1; loc <= 4; loc++){
        glEnableVertexAttribArray(loc);
        glVertexAttribPointer(loc, 4, GL_FLOAT, GL_FALSE, stride, (void*)(size_t)((loc-1)*4*sizeof(float)));
        glVertexAttribDivisor(loc, 1);
    }

    glBindVertexArray(0);
    return true;
}

void GalaxySpriteRenderer::render(const RenderContext& ctx, const dvec3& camWorld,
                                  int skipGalaxy, float brightness, const StarOctree& accel,
                                  double fieldReach){
    if(all_.empty() || brightness <= 0.004) return;

    // The visible range opens smoothly with fieldReach (0 = deep inside a galaxy,
    // decluttered; 1 = intergalactic, full depth). Because the caller drives reach
    // to 1 well before the galaxy ever deactivates, the range already matches the
    // intergalactic side at the handoff — so the field fades in/out instead of
    // popping. Inside (reach=0): fade ~48->95 Mly. Outside (reach=1): ~200->340 Mly.
    double reach = clampd(fieldReach, 0.0, 1.0);
    const double farStart = lerpd(0.45e24, 1.9e24, reach);
    const double farEnd   = lerpd(0.90e24, 3.2e24, reach);
    const double cullDist = lerpd(1.05e24, kCullDist, reach);

    // Cull the field to the near/on-screen branches, then compact those galaxies
    // into the streaming buffer (contiguous ranges -> fast bulk copies).
    Frustum frustum = Frustum::fromViewProj(ctx.viewProj.m);
    accel.collectVisibleRanges(frustum, camWorld, visFirst_, visCount_, cullDist, kCullPad);
    upload_.clear();
    const int maxFloats = capacity_ * 16;
    for(size_t r = 0; r < visFirst_.size(); r++){
        int begin = visFirst_[r] * 16;
        int end   = begin + visCount_[r] * 16;
        if((int)upload_.size() + (end - begin) > maxFloats){
            end = begin + (maxFloats - (int)upload_.size());      // clamp to capacity
            if(end <= begin) break;
        }
        upload_.insert(upload_.end(), all_.begin() + begin, all_.begin() + end);
        if((int)upload_.size() >= maxFloats) break;
    }
    int instances = (int)(upload_.size() / 16);
    if(instances == 0) return;

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);        // additive starlight
    glDepthMask(GL_FALSE);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vboInst_);
    // Orphan the previous frame's storage first: the GPU may still be reading it,
    // and overwriting in place would stall the CPU on that draw. With a fresh
    // allocation the driver recycles buffers without a sync point.
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)capacity_ * 16 * sizeof(float)),
                 nullptr, GL_STREAM_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(upload_.size()*sizeof(float)), upload_.data());

    prog_.use();
    prog_.set("u_view", ctx.view);
    prog_.set("u_proj", ctx.proj);
    prog_.set("u_logDepthFC", ctx.logDepthFC);
    prog_.set("u_brightness", brightness);
    prog_.set("u_skipGalaxy", skipGalaxy);
    prog_.set("u_farStart", (float)farStart);
    prog_.set("u_farEnd",   (float)farEnd);
    prog_.set("u_minNDC", 0.004f);      // size floor only for galaxies still bright enough to see
    glUniform3f(prog_.loc("u_camWorld"), (float)camWorld.x, (float)camWorld.y, (float)camWorld.z);

    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, instances);
    glBindVertexArray(0);

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void GalaxySpriteRenderer::destroy(){
    prog_.destroy();
    if(vboQuad_) glDeleteBuffers(1, &vboQuad_);
    if(vboInst_) glDeleteBuffers(1, &vboInst_);
    if(vao_)     glDeleteVertexArrays(1, &vao_);
    vao_ = vboQuad_ = vboInst_ = 0;
    capacity_ = 0;
    all_.clear();
}

} // namespace se
