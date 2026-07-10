#include "render/gasdive_render.h"

namespace se {

// Full-screen triangle; v_uv spans roughly [-1,1] across the screen.
static const char* kVS = R"(#version 330 core
layout(location=0) in vec2 a_pos;
out vec2 v_uv;
void main(){ v_uv = a_pos; gl_Position = vec4(a_pos, 0.0, 1.0); }
)";

// The descent veil. A WORLD-ANCHORED volumetric cloud field is sampled along
// each pixel's view ray (reconstructed from the camera basis), so the medium
// rotates as you look around and streams upward as you sink — you are falling
// THROUGH it, not staring at a flat texture. Clouds are puffy and sun-lit in the
// cloud decks, dissolving into dark haze in the clear deep, with thermal glow
// welling up from the hot interior below and storm-lightning that lights the
// cloud structure it shines through.
static const char* kFS = R"(#version 330 core
in vec2 v_uv;
uniform vec3  u_fogColor;
uniform vec3  u_glowColor;
uniform vec3  u_camRight, u_camUp, u_camFwd, u_downDir, u_windDir, u_camPos;
uniform float u_glow;
uniform float u_opacity;
uniform float u_lightning;
uniform float u_cloudiness;
uniform float u_windSpeed;
uniform float u_windPhase;   // integral of windSpeed dt (m) — see render()
uniform float u_precip;
uniform float u_diamond;
uniform float u_time;
uniform float u_tanHalf;
uniform float u_aspect;
out vec4 frag;

// Small float hash for time-keyed randomness (lightning slots; small inputs only).
float h13(vec3 p){ p = fract(p*0.1031); p += dot(p, p.yzx + 33.33); return fract((p.x+p.y)*p.z); }

// Robust INTEGER-lattice value noise. The float hash above loses spatial coherence
// past ~1e4, but the clouds/particles are sampled at PLANET-FIXED coordinates
// (camera position relative to the planet centre, ~1e7 m). This integer hash stays
// coherent to ~1e9, so the field is anchored in the world — it parallaxes correctly
// as you fly instead of being a view-locked skybox.
float ih(ivec3 p){
    uint x = uint(p.x)*1597334673u ^ uint(p.y)*3812015801u ^ uint(p.z)*2798796415u;
    x = (x ^ (x >> 15u)) * 2246822519u;
    x = (x ^ (x >> 13u)) * 3266489917u;
    x ^= x >> 16u;
    return float(x) * (1.0/4294967295.0);
}
float dn(vec3 P){
    vec3 i = floor(P), f = fract(P); f = f*f*(3.0-2.0*f);
    ivec3 b = ivec3(i);
    float c000=ih(b),              c100=ih(b+ivec3(1,0,0));
    float c010=ih(b+ivec3(0,1,0)), c110=ih(b+ivec3(1,1,0));
    float c001=ih(b+ivec3(0,0,1)), c101=ih(b+ivec3(1,0,1));
    float c011=ih(b+ivec3(0,1,1)), c111=ih(b+ivec3(1,1,1));
    return mix(mix(mix(c000,c100,f.x), mix(c010,c110,f.x), f.y),
               mix(mix(c001,c101,f.x), mix(c011,c111,f.x), f.y), f.z);
}
float dfbm(vec3 p, int oct){
    float s=0.0, a=0.5, nrm=0.0;
    for(int i=0;i<oct;i++){ s += a*dn(p); nrm += a; p *= 2.0; a *= 0.5; }
    return nrm > 0.0 ? s/nrm : 0.0;   // ~[0,1]
}

const float CLOUD_SCALE = 700.0;   // metres per cloud-noise unit

// Wind-blown precipitation, sampled in the SAME planet-fixed frame so it parallaxes
// with everything else. Each mote is a real streak in a motion-aligned cell grid
// (long along the fall/blow direction, thin across) scrolling at the true wind
// speed, so it reads as fast, solid objects — not slow blurry blobs. Deep down
// (diamond>0) the motes turn into bright, twinkling diamond rain.
float precip(vec3 ray, vec3 moveDir, float t, float diamond){
    vec3 ref = abs(moveDir.y) < 0.9 ? vec3(0,1,0) : vec3(1,0,0);
    vec3 t1 = normalize(cross(moveDir, ref));
    vec3 t2 = cross(moveDir, t1);
    float acc = 0.0;
    for(int k=0;k<3;k++){
        float D    = 18.0 + float(k)*65.0;            // metres: 18,83,148 m shells
        float LONG = 22.0 + float(k)*14.0;            // streak length grows with distance
        float THIN = 6.0;                              // streak width (m)
        vec3  W  = u_camPos + ray*D;                   // world point (rel. to centre)
        float sM = dot(W, moveDir) - u_windPhase;      // along motion, scrolled at wind speed
        vec3  cp = vec3(sM/LONG, dot(W,t1)/THIN, dot(W,t2)/THIN);
        ivec3 cell = ivec3(floor(cp));
        float rnd = ih(cell + ivec3(13*k, 5*k, 7*k));
        if(rnd > 0.72){
            vec3 g = fract(cp) - 0.5;
            float streak = exp(-11.0*(g.y*g.y + g.z*g.z)) * (1.0 - smoothstep(0.04, 0.5, abs(g.x)));
            float tw = mix(0.95, 0.2 + 0.8*max(0.0, sin(t*30.0 + rnd*64.0)), diamond);
            acc += streak * tw;
        }
    }
    return min(acc, 2.2);
}

void main(){
    // Per-pixel world-space view ray (responds to look + roll).
    vec3 ray = normalize(u_camFwd
                       + u_camRight*(v_uv.x*u_aspect*u_tanHalf)
                       + u_camUp   *(v_uv.y*u_tanHalf));
    vec3 up = -u_downDir;

    // CLOUDS on two shells at finite distance, sampled in the planet-fixed frame:
    // different rays hit different world points (clouds fill the view), and moving
    // the camera shifts every sample — TRUE parallax on all axes, plus the field
    // drifts with the zonal wind at its real speed.
    // Drift by the INTEGRAL of wind speed (u_windPhase), not t*windSpeed: the
    // speed varies with depth, and multiplying a large t by a changing speed
    // teleports the whole cloud field hundreds of metres between frames.
    vec3 wind = u_windDir * (u_windPhase / CLOUD_SCALE);
    vec3 org  = u_camPos / CLOUD_SCALE + wind;
    float c1 = dfbm(org + ray*(2600.0/CLOUD_SCALE), 5);
    float c2 = dfbm(org*1.7 + ray*(7000.0/CLOUD_SCALE) + 31.0, 4);
    float field = c1*0.65 + c2*0.35;

    // Billowing in the cloud decks; smooth haze in the clear deep.
    float puffy = smoothstep(0.42, 0.86, field);
    float dens  = mix(field*field, puffy, u_cloudiness);

    // Cloud self-shadow: lit where it is less dense toward the sunlit top.
    float above = dfbm(org + ray*(2600.0/CLOUD_SCALE) + up*0.6, 4);
    float lit   = clamp(0.45 + (field - above)*1.7, 0.0, 1.0);
    vec3  cloudCol = u_fogColor * (0.22 + 1.05*lit);

    // Faint intrinsic visibility so structure shows in the dark deep.
    vec3 ambient = vec3(0.016, 0.015, 0.018) * (0.4 + dens);

    // Thermal incandescence welling up from BELOW (toward gravity).
    float downFace = max(dot(ray, u_downDir), 0.0);
    vec3  thermal = u_glowColor * u_glow * (0.25 + 0.95*downFace);

    vec3 col = ambient + mix(u_fogColor*0.18, cloudCol, dens) + thermal;

    float flashA = 0.0;
    if(u_lightning > 0.001){
        // (A) SHEET lightning — the storm's pulse: frequent broad flashes from a
        //     world direction that light whole cloud masses from within/behind. The
        //     bolt itself is hidden in the clouds, so you see only the glow. This is
        //     the bulk of the lightning and the most realistic part.
        for(int i=0;i<2;i++){
            float fs = floor(u_time*3.0 + float(i)*0.37);
            if(h13(vec3(fs, 7.0+float(i), 3.0)) > 0.62){
                float fl   = fract(u_time*3.0 + float(i)*0.37);
                float fstr = exp(-fl*8.0);
                vec3  fdir = normalize(vec3(h13(vec3(fs,1.0,2.0))*2.0-1.0,
                                           (h13(vec3(fs,3.0,4.0))*2.0-1.0)*0.6,
                                            h13(vec3(fs,5.0,6.0))*2.0-1.0));
                float reach = pow(max(dot(ray,fdir),0.0), 2.5);   // localised glow region
                float sheet = fstr * reach * u_lightning;
                col += vec3(0.80,0.86,1.0) * sheet * (0.35 + dens*2.4);   // clouds light up
                flashA = max(flashA, sheet*0.7);
            }
        }
        // (B) Visible ARC — rarer, SMALL and DISTANT: a thin jagged fork confined to
        //     a narrow angular cap, dimmed by any cloud in front so it reads as deep
        //     inside the storm rather than a neon worm across your face.
        float bs = floor(u_time*1.5);
        if(h13(vec3(bs,19.0,7.0)) > 0.72){
            float bl   = fract(u_time*1.5);
            float bstr = exp(-bl*8.0) * (0.6 + 0.4*sin(u_time*130.0));
            vec3  bd   = normalize(vec3(h13(vec3(bs,1.1,2.2))*2.0-1.0,
                                       (h13(vec3(bs,3.3,4.4))*2.0-1.0)*0.7,
                                        h13(vec3(bs,5.5,6.6))*2.0-1.0));
            float c = dot(ray, bd);
            if(c > 0.93 && bstr > 0.02){                 // ~21 deg cap -> small/distant
                vec3 ax = normalize(cross(bd, up) + vec3(1e-3,0.0,0.0));
                vec3 ay = cross(bd, ax);
                vec2 q  = vec2(dot(ray,ax), dot(ray,ay)) / c;
                float yy = q.y;
                float path = (dfbm(vec3(yy*9.0 + bs*4.0, bs, 0.0),3)-0.5)*0.12
                           + sin(yy*26.0 + bs)*0.010;
                float core = exp(-abs(q.x - path)*180.0);                       // thin
                float br   = exp(-abs(q.x - path - 0.035 - 0.06*sin(yy*40.0))*230.0)*0.5
                           * smoothstep(0.0, 0.10, yy);                         // one fork
                float arc  = (core + br) * (1.0 - smoothstep(0.16, 0.26, abs(yy))) * bstr;
                arc *= (1.0 - 0.7*dens);                  // occluded by clouds in front
                col += vec3(0.85,0.90,1.05) * arc * 2.2;
                col += vec3(0.80,0.86,1.0) * bstr * pow(max(c,0.0),12.0) * (0.3+dens)*0.7; // halo
                flashA = max(flashA, arc*0.85);
            }
        }
    }

    // Wind-blown precipitation / diamond rain — bright, fast streaks racing past.
    if(u_precip > 0.001){
        vec3 moveDir = normalize(u_windDir + u_downDir*0.55);   // blows sideways + falls
        float pr = precip(ray, moveDir, u_time, u_diamond);
        vec3  pcol = mix(vec3(0.80,0.84,0.92), vec3(0.95,1.0,1.18), u_diamond);
        col += pcol * pr * u_precip * (1.0 + 1.4*u_diamond);
    }

    // Vignette: the walls close in.
    float vig = 1.0 - smoothstep(0.2, 1.75, length(v_uv));
    col *= mix(0.5, 1.0, vig);

    float a = clamp(max(u_opacity, u_glow*0.5 + flashA*0.9), 0.0, 1.0);
    frag = vec4(col, a);
}
)";

bool GasDiveRenderer::init(){
    if(!prog_.build(kVS, kFS)) return false;
    const float tri[] = { -1.0f,-1.0f,  3.0f,-1.0f,  -1.0f,3.0f };
    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(tri), tri, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2*sizeof(float), (void*)0);
    glBindVertexArray(0);
    return true;
}

void GasDiveRenderer::render(const RenderContext& ctx, const GasDiveParams& p){
    if(p.opacity <= 0.001f && p.glow <= 0.001f) return;
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    prog_.use();
    prog_.set("u_fogColor",  p.fogColor);
    prog_.set("u_glowColor", p.glowColor);
    prog_.set("u_camRight",  p.camRight);
    prog_.set("u_camUp",     p.camUp);
    prog_.set("u_camFwd",    p.camFwd);
    prog_.set("u_downDir",   p.downDir);
    prog_.set("u_windDir",   p.windDir);
    prog_.set("u_camPos",    p.camPos);
    prog_.set("u_glow",      p.glow);
    prog_.set("u_opacity",   p.opacity);
    prog_.set("u_lightning", p.lightning);
    prog_.set("u_cloudiness",p.cloudiness);
    prog_.set("u_windSpeed", p.windSpeed);
    prog_.set("u_precip",    p.precip);
    prog_.set("u_diamond",   p.diamond);
    prog_.set("u_time",      ctx.time);
    // Integrate the wind drift so a depth-varying wind speed advances the
    // phase smoothly (ctx.time wraps every 10000 s; treat a backward step as
    // a fresh start rather than a huge negative dt).
    if(lastTime_ < 0.0f || ctx.time < lastTime_) lastTime_ = ctx.time;
    windPhase_ += (ctx.time - lastTime_) * p.windSpeed;
    lastTime_ = ctx.time;
    prog_.set("u_windPhase", windPhase_);
    prog_.set("u_tanHalf",   p.tanHalf);
    prog_.set("u_aspect",    p.aspect);
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

void GasDiveRenderer::destroy(){
    prog_.destroy();
    if(vbo_) glDeleteBuffers(1, &vbo_);
    if(vao_) glDeleteVertexArrays(1, &vao_);
    vao_ = vbo_ = 0;
}

} // namespace se
