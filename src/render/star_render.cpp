#include "render/star_render.h"
#include "gfx/glsl_common.h"
#include "universe/astro.h"
#include <cmath>
#include <algorithm>

namespace se {

// --- Emissive star sphere (visible when you're close) -----------------------
static const char* kSphereVS = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"(
layout(location=0) in vec3 a_pos;        // unit sphere
uniform mat4  u_viewProj;
uniform vec3  u_relPos;
uniform float u_radius;
uniform float u_logDepthFC;
out vec3 v_normal;
out vec3 v_camRel;
void main(){
    vec3 camRel = u_relPos + a_pos * u_radius;
    vec4 clip = u_viewProj * vec4(camRel, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    v_normal = a_pos;
    v_camRel = camRel;
}
)";

static const char* kSphereFS = SE_GLSL_VERSION R"(
in vec3 v_normal;
in vec3 v_camRel;
uniform vec3 u_color;
uniform float u_alpha;
out vec4 frag;
void main(){
    float vd = clamp(dot(normalize(v_normal), normalize(-v_camRel)), 0.0, 1.0);
    float limb = mix(0.7, 1.05, pow(vd, 0.5));
    frag = vec4(u_color * limb, u_alpha);
}
)";

// --- Glow: a single point sprite, byte-for-byte the starfield's look ---------
static const char* kGlowVS = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"(
uniform mat4  u_viewProj;
uniform vec3  u_relPos;
uniform float u_logDepthFC;
uniform vec3  u_color;
uniform float u_lum;
out vec3 v_color;
out float v_flare;
void main(){
    vec4 clip = u_viewProj * vec4(u_relPos, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    float dist = max(length(u_relPos), 1.0);
    // Mirrors the starfield point law (size, beacon, flare) so the active sun and
    // its background-star twin match at the ~1.4 ly hand-off. The distance fade is
    // omitted (it is ==1 at <120 ly anyway), and the daylight u_brightness fade is
    // likewise not applied: the sun must always stay visible.
    float sizeDist   = u_lum * (3.0e17 / dist);
    float sizeBeacon = u_lum * u_lum * (3.9e10 / sqrt(dist));
    float size = max(sizeDist, sizeBeacon);
    gl_PointSize = clamp(size, 1.7, 30.0);
    v_color = u_color * (0.45 + 0.7 * u_lum);
    v_flare = clamp(max(smoothstep(0.32, 0.62, u_lum), smoothstep(5.0, 14.0, size)), 0.0, 1.0);
}
)";

static const char* kGlowFS = SE_GLSL_VERSION R"(
in vec3 v_color;
in float v_flare;
out vec4 frag;
void main(){
    vec2 d = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(d, d);
    if(r2 > 1.0) discard;
    float core = exp(-r2 * 7.0);
    float halo = exp(-r2 * 2.0) * 0.35;
    // Four-point screen-aligned diffraction spikes (identical to the starfield).
    float ax = abs(d.x), ay = abs(d.y);
    float spikeH = exp(-ay*ay * 90.0) * (1.0 - ax*0.7);
    float spikeV = exp(-ax*ax * 90.0) * (1.0 - ay*0.7);
    float a = core + halo + (spikeH + spikeV) * v_flare * 1.3;
    frag = vec4(v_color * a, clamp(a, 0.0, 1.0));
}
)";

// --- Sun lens flare: a SCREEN-SPACE pass (drawn over everything) giving a
// brilliant core with fine anamorphic rays plus chromatically-split "ghosts"
// arranged along the optical axis (sun -> screen centre), like a real camera
// lens flare. The CPU projects the sun to a screen UV and feeds it in; the
// effect is scaled by the sun's apparent brightness (fades out as you leave the
// system, handing off to the point glow) and by how occluded the sun is.
static const char* kFlareVS = SE_GLSL_VERSION R"(
layout(location=0) in vec2 a_corner;   // [-1,1] fullscreen quad
uniform float u_depth;                  // sun's NDC depth -> the scene occludes the flare
out vec2 v_uv;
void main(){
    gl_Position = vec4(a_corner, u_depth, 1.0);
    v_uv = a_corner * 0.5 + 0.5;        // [0,1] screen UV
}
)";

static const char* kFlareFS = SE_GLSL_VERSION R"(
in vec2 v_uv;
uniform vec2  u_sunUV;       // sun position in screen UV [0,1]
uniform float u_aspect;      // width / height
uniform vec3  u_color;       // star tint
uniform float u_intensity;   // strength (apparent brightness * visibility)
uniform float u_scale;       // >1 shrinks the core/rays when the sun is far
out vec4 frag;

float hashf(float n){ return fract(sin(n) * 43758.5453); }
float noise1(float x){ float i = floor(x), f = fract(x); f = f*f*(3.0-2.0*f);
    return mix(hashf(i), hashf(i+1.0), f); }

vec3 lensflare(vec2 uv, vec2 pos){
    vec2  main = uv - pos;
    vec2  uvd  = uv * length(uv);                 // barrel distortion for ghost placement
    float ang  = atan(main.y, main.x);
    float d0   = length(main) * u_scale;          // u_scale>1 -> tighter core/rays (far sun)
    float dist = pow(d0, 0.1);

    // bright core + fine, organic anamorphic rays. Tighter falloff + smaller reach
    // keep the central white blob COMPACT (not screen-filling when you look
    // straight at a near sun) and reduce overlap/merging with the galaxy band.
    float f0 = 1.0 / (d0 * 18.0 + 1.0);
    f0 = f0 + f0 * (sin(noise1(sin(ang*2.0 + pos.x)*4.0 - cos(ang*3.0 + pos.y)) * 16.0) * 0.1
                    + dist * 0.1 + 0.55);
    f0 *= 1.0 - smoothstep(0.05, 1.0, d0);

    // chromatically-split ghosts along the optical axis (R/G/B at slight offsets)
    float f2  = max(1.0/(1.0 + 32.0*pow(length(uvd + 0.80*pos), 2.0)), 0.0) * 0.25;
    float f22 = max(1.0/(1.0 + 32.0*pow(length(uvd + 0.85*pos), 2.0)), 0.0) * 0.23;
    float f23 = max(1.0/(1.0 + 32.0*pow(length(uvd + 0.90*pos), 2.0)), 0.0) * 0.21;

    vec2 uvx = mix(uv, uvd, -0.5);
    float f4  = max(0.01 - pow(length(uvx + 0.40*pos), 2.4), 0.0) * 6.0;
    float f42 = max(0.01 - pow(length(uvx + 0.45*pos), 2.4), 0.0) * 5.5;
    float f43 = max(0.01 - pow(length(uvx + 0.50*pos), 2.4), 0.0) * 5.0;

    uvx = mix(uv, uvd, -0.4);
    float f5  = max(0.01 - pow(length(uvx + 0.20*pos), 5.5), 0.0) * 2.0;
    float f52 = max(0.01 - pow(length(uvx + 0.40*pos), 5.5), 0.0) * 2.0;
    float f53 = max(0.01 - pow(length(uvx + 0.60*pos), 5.5), 0.0) * 2.0;

    uvx = mix(uv, uvd, -0.5);
    float f6  = max(0.01 - pow(length(uvx - 0.300*pos), 1.6), 0.0) * 6.0;
    float f62 = max(0.01 - pow(length(uvx - 0.325*pos), 1.6), 0.0) * 3.0;
    float f63 = max(0.01 - pow(length(uvx - 0.350*pos), 1.6), 0.0) * 5.0;

    vec3 c = vec3(0.0);
    c.r += f2 + f4 + f5 + f6;
    c.g += f22 + f42 + f52 + f62;
    c.b += f23 + f43 + f53 + f63;
    c  = c * 1.3 - vec3(length(uvd) * 0.05);
    c += vec3(f0);
    return max(c, vec3(0.0));
}

void main(){
    vec2 uv  = v_uv   - 0.5;  uv.x  *= u_aspect;   // aspect-corrected, centred
    vec2 pos = u_sunUV - 0.5; pos.x *= u_aspect;
    vec3 col = lensflare(uv, pos);
    col *= vec3(1.25, 1.12, 1.0);                  // warm overall cast
    col *= mix(vec3(1.0), u_color, 0.35);          // a touch of the star's own tint
    col *= u_intensity;
    frag = vec4(max(col, vec3(0.0)), 1.0);         // additive (GL_ONE, GL_ONE)
}
)";

bool StarRenderer::init(){
    if(!sphereProg_.build(kSphereVS, kSphereFS)) return false;
    if(!glowProg_.build(kGlowVS, kGlowFS)) return false;
    if(!glareProg_.build(kFlareVS, kFlareFS)) return false;
    sphere_ = makeUVSphere(32, 48);
    glGenVertexArrays(1, &pointVao_);   // empty VAO; the point pos comes from a uniform

    const float quad[] = { -1,-1, 1,-1, 1,1, -1,-1, 1,1, -1,1 };
    glGenVertexArrays(1, &glareVao_);
    glBindVertexArray(glareVao_);
    glGenBuffers(1, &glareVbo_);
    glBindBuffer(GL_ARRAY_BUFFER, glareVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2*sizeof(float), (void*)0);
    glBindVertexArray(0);
    return true;
}

void StarRenderer::render(const RenderContext& ctx, const vec3& relPos, double radius, const vec3& color, float lum){
    // Emissive sphere — fade it in only once the disc is large enough to resolve
    // (you've flown close). Far away the lens flare represents the sun, and the
    // tiny coloured disc must NOT poke through the flare.
    float  dist = lengthf(relPos);
    double tanH = std::tan(ctx.fovY * 0.5);
    double apparentPx = (dist > 1.0f && tanH > 0.0)
                      ? (radius / (double)dist) / tanH * (ctx.screenH * 0.5) : 1.0e9;
    float  sphereAlpha = (float)clampd((apparentPx - 30.0) / (120.0 - 30.0), 0.0, 1.0);
    // Glow point FIRST (identical to a starfield star at this distance /
    // luminosity), so the fading-in disc below alpha-blends OVER it — a smooth
    // crossfade. Drawing the glow after the disc instead would z-kill it against
    // the disc's depth (the point sits at the star centre, behind the near
    // surface) and the sun would visibly dim during the disc's fade-in.
    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    glowProg_.use();
    glowProg_.set("u_viewProj", ctx.viewProj);
    glowProg_.set("u_relPos", relPos);
    glowProg_.set("u_logDepthFC", ctx.logDepthFC);
    glowProg_.set("u_color", color);
    glowProg_.set("u_lum", lum);
    glBindVertexArray(pointVao_);
    glDrawArrays(GL_POINTS, 0, 1);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    // Disc second, ALWAYS writing depth (even while translucent): depth-tested
    // passes drawn later (orbit lines, belt points) rely on the sun stamping
    // depth so segments behind it stay hidden.
    if(sphereAlpha > 0.01f){
        glDisable(GL_CULL_FACE);
        bool blend = sphereAlpha < 0.999f;
        if(blend){ glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
        sphereProg_.use();
        sphereProg_.set("u_viewProj", ctx.viewProj);
        sphereProg_.set("u_relPos", relPos);
        sphereProg_.set("u_radius", (float)radius);
        sphereProg_.set("u_logDepthFC", ctx.logDepthFC);
        sphereProg_.set("u_color", color);
        sphereProg_.set("u_alpha", sphereAlpha);
        sphere_.draw();
        if(blend) glDisable(GL_BLEND);
    }
}

void StarRenderer::renderFlare(const RenderContext& ctx, const vec3& relPos, double radius,
                               const vec3& color, float lum, float visibility){
    // Screen-space lens flare (core + chromatic ghosts), drawn OVER the scene.
    // Strength tracks the sun's apparent brightness (fades out as you leave the
    // system, handing off to the point glow) and the sun's visibility (dims as a
    // planet transits in front of it).
    float dist = lengthf(relPos);
    if(dist > 1.0f && visibility > 0.002f){
        // Project the sun centre to screen UV (column-major mat: m[col*4+row]).
        const float* m = ctx.viewProj.m;
        float cw = m[3]*relPos.x + m[7]*relPos.y + m[11]*relPos.z + m[15];
        if(cw > 1e-6f){
            float cx = m[0]*relPos.x + m[4]*relPos.y + m[8]*relPos.z + m[12];
            float cy = m[1]*relPos.x + m[5]*relPos.y + m[9]*relPos.z + m[13];
            float sunU = (cx/cw)*0.5f + 0.5f;
            float sunV = (cy/cw)*0.5f + 0.5f;

            // Apparent brightness ~1/dist: full among the planets, small & dim from
            // the outer system, gone by ~0.5 ly (the point glow then takes over for
            // the interstellar hand-off).
            double ap  = clampd((0.4 + 0.6*(double)lum) * 12.0*AU / (double)dist, 0.0, 1.0);
            double cut = clampd((0.5*LY - (double)dist) / (0.4*LY), 0.0, 1.0);
            double str = ap * (cut*cut*(3.0 - 2.0*cut));

            if(str > 0.003){
                float aspect  = (float)ctx.screenW / (float)std::max(1, ctx.screenH);
                float scale   = (float)(1.0 + 0.9*(1.0 - ap));   // gently shrink the flare when far
                // Sun's NDC depth (same log-depth formula as the scene) so a nearer
                // planet OCCLUDES the flare instead of it bleeding through the limb.
                // Taken at the NEAR limb (centre depth minus radius): at the star
                // centre's depth the star's own opaque disc — whose surface is
                // nearer — would z-kill the flare core the moment the disc
                // finishes fading in.
                double wNear = std::max(1e-6, (double)cw - radius * 1.05);
                float sunNDCz = (float)(std::log2(1.0 + wNear) * ctx.logDepthFC - 1.0);
                sunNDCz = clampf(sunNDCz, -0.999f, 0.999f);

                glEnable(GL_DEPTH_TEST);                 // tested (occluded by nearer geometry)...
                glDepthMask(GL_FALSE);                   // ...but does not write depth
                glEnable(GL_BLEND);
                glBlendEquation(GL_MAX);                 // MAX, not ADD: the flare takes the brighter of
                glBlendFunc(GL_ONE, GL_ONE);             // itself vs the background, so it doesn't sum with
                glareProg_.use();                        // (over-brighten) the galaxy band where they overlap.
                glUniform2f(glareProg_.loc("u_sunUV"), sunU, sunV);
                glareProg_.set("u_aspect", aspect);
                glareProg_.set("u_color", color);
                glareProg_.set("u_intensity", (float)str * visibility);
                glareProg_.set("u_scale", scale);
                glareProg_.set("u_depth", sunNDCz);
                glBindVertexArray(glareVao_);
                glDrawArrays(GL_TRIANGLES, 0, 6);
                glBindVertexArray(0);
                glDepthMask(GL_TRUE);
                glBlendEquation(GL_FUNC_ADD);            // restore additive for the rest of the pipeline
                glDisable(GL_BLEND);
            }
        }
    }
}

void StarRenderer::destroy(){
    sphereProg_.destroy();
    glowProg_.destroy();
    glareProg_.destroy();
    sphere_.destroy();
    if(pointVao_)  glDeleteVertexArrays(1, &pointVao_);
    if(glareVbo_)  glDeleteBuffers(1, &glareVbo_);
    if(glareVao_)  glDeleteVertexArrays(1, &glareVao_);
    pointVao_ = glareVao_ = glareVbo_ = 0;
}

} // namespace se
