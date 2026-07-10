#include "render/planet_render.h"
#include "gfx/glsl_common.h"
#include "procedural/rng.h"   // hashSeed, for the ocean chunk memo key
#include <vector>
#include <cmath>
#include <algorithm>

namespace se {

// Cube faces: origin normal + two in-plane edge axes (matches gfx/mesh.cpp).
struct FaceBasis { vec3 n, ax, ay; };
static const FaceBasis FACES[6] = {
    {{ 0, 0, 1}, { 1, 0, 0}, { 0, 1, 0}}, // +Z
    {{ 0, 0,-1}, {-1, 0, 0}, { 0, 1, 0}}, // -Z
    {{ 1, 0, 0}, { 0, 0,-1}, { 0, 1, 0}}, // +X
    {{-1, 0, 0}, { 0, 0, 1}, { 0, 1, 0}}, // -X
    {{ 0, 1, 0}, { 1, 0, 0}, { 0, 0,-1}}, // +Y
    {{ 0,-1, 0}, { 1, 0, 0}, { 0, 0, 1}}, // -Y
};

// Cube->sphere mapping (same as makeCubeSphere), in f64 for LOD math.
static dvec3 spherify(const dvec3& p){
    double x2=p.x*p.x, y2=p.y*p.y, z2=p.z*p.z;
    return normalize(dvec3{
        p.x*std::sqrt(1 - y2*0.5 - z2*0.5 + y2*z2/3.0),
        p.y*std::sqrt(1 - z2*0.5 - x2*0.5 + z2*x2/3.0),
        p.z*std::sqrt(1 - x2*0.5 - y2*0.5 + x2*y2/3.0)});
}

// Shared value-noise/fBm; the spherify here MUST match the f64 version above.
static const char* kNoise = R"(
float h31(vec3 p){ p = fract(p*0.3183099 + 0.1); p *= 17.0;
    return fract(p.x*p.y*p.z*(p.x+p.y+p.z)); }
float vnoise(vec3 x){
    vec3 i = floor(x), f = fract(x); f = f*f*(3.0-2.0*f);
    return mix(mix(mix(h31(i+vec3(0,0,0)), h31(i+vec3(1,0,0)), f.x),
                   mix(h31(i+vec3(0,1,0)), h31(i+vec3(1,1,0)), f.x), f.y),
               mix(mix(h31(i+vec3(0,0,1)), h31(i+vec3(1,0,1)), f.x),
                   mix(h31(i+vec3(0,1,1)), h31(i+vec3(1,1,1)), f.x), f.y), f.z);
}
float fbm(vec3 p, int oct){
    float s=0.0, a=0.5, nrm=0.0;
    for(int i=0;i<oct;i++){ s += a*vnoise(p); nrm += a; p *= 2.0; a *= 0.5; }
    return nrm > 0.0 ? s/nrm : 0.0;
}
// Ridged multifractal in [0,1]: folded noise with sharpened crests, the basis
// for sharp mountain ranges and the steep walls of carved canyons.
float ridged(vec3 p, int oct){
    float s=0.0, a=0.5, f=1.0, nrm=0.0;
    for(int i=0;i<oct;i++){
        float n = vnoise(p*f);
        n = 1.0 - abs(2.0*n - 1.0);   // fold into a ridge
        n = n*n;                       // sharpen the crest
        s += a*n; nrm += a; f *= 2.0; a *= 0.5;
    }
    return nrm > 0.0 ? s/nrm : 0.0;
}
// Master elevation in ~[-1,1.2]. Warped low-frequency continents set land vs
// basin; ridged mountains pile onto the high land; the sharpest ridge crests
// carve narrow canyons; optional terracing cuts mesas/cliffs. This is MIRRORED
// on the CPU in system.cpp (surfaceRadius) so collision matches the surface.
float terrain(vec3 p, vec3 sd, float warp, float mtn, float can, float ter){
    vec3 q = p*1.6 + sd;
    vec3 w = vec3(fbm(q, 2), fbm(q + 5.2, 2), fbm(q + 9.7, 2)) - 0.5;
    vec3 pw = p + w * warp;                                  // domain warp

    float cont = fbm(pw*1.3 + sd, 8) * 2.0 - 1.0;            // continents [-1,1]
    float land = smoothstep(-0.30, 0.30, cont);              // 0 basin .. 1 upland

    // Sharp mountain ranges RISING above the high land. Squaring the ridged
    // field pulls the crests to points and flattens the valleys -> real peaks,
    // not gentle swells. mtn (per-world) scales how tall the ranges get.
    float ridge = ridged(pw*2.8 + sd*1.7, 7);
    float mountains = ridge * ridge * land * mtn;
    float canyon    = smoothstep(0.82, 1.0, ridged(pw*5.3 + sd*2.3, 6)) * land * can;

    float h = cont*0.55 + mountains - canyon*0.8;

    float t  = h*7.0;                                        // terrace / mesa cliffs
    float ti = floor(t);
    float stepped = (ti + smoothstep(0.55, 0.85, t - ti)) / 7.0;
    h = mix(h, stepped, ter);

    return clamp(h, -1.0, 1.6);
}
vec3 spherifyG(vec3 p){
    vec3 p2 = p*p;
    return normalize(vec3(
        p.x*sqrt(1.0 - p2.y*0.5 - p2.z*0.5 + p2.y*p2.z/3.0),
        p.y*sqrt(1.0 - p2.z*0.5 - p2.x*0.5 + p2.z*p2.x/3.0),
        p.z*sqrt(1.0 - p2.x*0.5 - p2.y*0.5 + p2.x*p2.y/3.0)));
}
)";

// Robust integer-lattice value noise for CLOSE-UP DETAIL (normals + albedo).
// The cheap h31 hash above loses spatial coherence once coordinates grow large
// (it multiplies big floats), so it cannot texture a planet-sized sphere. This
// hash mixes 32-bit integers exactly, staying coherent for lattice coordinates
// up to ~1e9 — enough to sample fine detail directly in planet-fixed metres
// (so the texture is stable and never swims as the camera moves). Visual only;
// NOT part of the collision height field, so it needs no CPU mirror.
static const char* kDetailNoise = R"(
float ihash(ivec3 p){
    uint x = uint(p.x)*1597334673u ^ uint(p.y)*3812015801u ^ uint(p.z)*2798796415u;
    x = (x ^ (x >> 15u)) * 2246822519u;
    x = (x ^ (x >> 13u)) * 3266489917u;
    x ^= x >> 16u;
    return float(x) * (1.0/4294967295.0);
}
float dnoise(vec3 P){
    vec3 i = floor(P), f = fract(P);
    f = f*f*(3.0-2.0*f);
    ivec3 b = ivec3(i);
    float c000=ihash(b+ivec3(0,0,0)), c100=ihash(b+ivec3(1,0,0));
    float c010=ihash(b+ivec3(0,1,0)), c110=ihash(b+ivec3(1,1,0));
    float c001=ihash(b+ivec3(0,0,1)), c101=ihash(b+ivec3(1,0,1));
    float c011=ihash(b+ivec3(0,1,1)), c111=ihash(b+ivec3(1,1,1));
    return mix(mix(mix(c000,c100,f.x), mix(c010,c110,f.x), f.y),
               mix(mix(c001,c101,f.x), mix(c011,c111,f.x), f.y), f.z);
}
float dfbm(vec3 p, int oct){
    float s=0.0, a=0.5, nrm=0.0;
    for(int i=0;i<oct;i++){ s += a*dnoise(p); nrm += a; p *= 2.0; a *= 0.5; }
    return nrm > 0.0 ? s/nrm : 0.0;
}
// Surface gradient of dfbm at planet-fixed point P (metres), along tangents
// t1,t2, over offset eps (metres). Returns the 2D slope used to bend normals.
vec2 dfbmSlope(vec3 P, vec3 t1, vec3 t2, float scale, float eps, int oct){
    float h0 = dfbm(P*scale, oct);
    float hu = dfbm((P + t1*eps)*scale, oct);
    float hv = dfbm((P + t2*eps)*scale, oct);
    return vec2(hu - h0, hv - h0);
}
)";

static const std::string kSurfVS =
    std::string(SE_GLSL_VERSION) + SE_GLSL_LOGDEPTH + kNoise + R"(
layout(location=0) in vec2 a_uv;     // [0,1] within the chunk
layout(location=1) in float a_skirt; // 1 on the skirt ring, else 0
uniform mat4  u_viewProj;
uniform mat4  u_rot;
uniform vec3  u_relPos;
uniform float u_radius;
uniform float u_relief;
uniform vec3  u_seed;
uniform float u_logDepthFC;
uniform vec3  u_fnormal, u_fax, u_fay;  // face basis
uniform vec2  u_origin;                  // chunk origin in [-1,1] face space
uniform float u_size;                    // chunk size in face space
uniform float u_cell;                    // one grid cell in face space (for normals)
uniform float u_skirtDepth;              // meters to drop the skirt ring
uniform float u_tMountain, u_tCanyon, u_tWarp, u_tTerrace;
out float v_height;
out vec3  v_local;
out vec3  v_camRel;
out vec3  v_worldN;    // displaced terrain normal (world)
out vec3  v_sphereN;   // smooth sphere normal (world; "up")
out vec3  v_localPos;  // planet-fixed displaced position (m) for stable detail

vec3 faceDir(vec2 fp){ return spherifyG(u_fnormal + u_fax*fp.x + u_fay*fp.y); }
float terr(vec3 n){ return terrain(n, u_seed, u_tWarp, u_tMountain, u_tCanyon, u_tTerrace); }

void main(){
    vec2 fp = u_origin + a_uv * u_size;          // face param in [-1,1]
    vec3 nC  = faceDir(fp);
    float hC = (u_relief > 0.0) ? terr(nC) : 0.0;       // gas giants: relief==0
    vec3 localC = nC * (u_radius + hC * u_relief);       // signed displacement

    // Terrain normal by central difference of the displaced surface across one
    // grid cell. As chunks subdivide on approach, the normal sharpens with them.
    vec3 nrmLocal = nC;
    if(u_relief > 0.0){
        vec3 nU = faceDir(fp + vec2(u_cell, 0.0));
        vec3 nV = faceDir(fp + vec2(0.0, u_cell));
        vec3 localU = nU * (u_radius + terr(nU) * u_relief);
        vec3 localV = nV * (u_radius + terr(nV) * u_relief);
        nrmLocal = normalize(cross(localU - localC, localV - localC));
        if(dot(nrmLocal, nC) < 0.0) nrmLocal = -nrmLocal;   // force outward
    }

    vec3 displaced = localC - nC * (a_skirt * u_skirtDepth);
    vec3 worldRel = mat3(u_rot) * displaced + u_relPos;
    vec4 clip = u_viewProj * vec4(worldRel, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    v_height  = hC;
    v_local   = nC;
    v_camRel  = worldRel;
    v_worldN  = normalize(mat3(u_rot) * nrmLocal);
    v_sphereN = normalize(mat3(u_rot) * nC);
    v_localPos = localC;
}
)";

static const std::string kSurfFS =
    std::string(SE_GLSL_VERSION) + kNoise + kDetailNoise + R"(
in float v_height;
in vec3  v_local;
in vec3  v_camRel;
in vec3  v_worldN;
in vec3  v_sphereN;
in vec3  v_localPos;
uniform vec3  u_baseColor;     // gas band base
uniform vec3  u_seed;
uniform float u_isGas;
uniform vec3  u_sunRel;
uniform vec3  u_sunColor;
uniform vec3  u_colLow;        // lowland / vegetation / regolith
uniform vec3  u_colHigh;       // highland / bare rock / cliff
uniform vec3  u_colPeak;       // snow / peak
uniform float u_waterLevel;    // sea-level height (-2 => no sea on this body)
uniform float u_snowLevel;     // height above which is snow ( 2 => none)
out vec4 frag;
void main(){
    vec3 N   = normalize(v_worldN);
    vec3 upN = normalize(v_sphereN);
    vec3 L   = normalize(u_sunRel - v_camRel);

    if(u_isGas > 0.5){
        float lat = v_local.y;
        float flow = fbm(vec3(lat*6.0, 0.0, 0.0) + u_seed, 4);
        float band = sin(lat*14.0 + flow*4.0);
        vec3 col = mix(u_baseColor*0.65, u_baseColor*1.25, smoothstep(-0.4, 0.4, band));
        col *= 0.9 + 0.2*fbm(v_local*8.0 + u_seed, 3);
        float ndl = max(dot(N, L), 0.0);
        frag = vec4(col * (0.12 + u_sunColor * ndl * 1.5), 1.0);
        return;
    }

    // Close-up detail: bend the normal with robust planet-fixed micro-relief
    // (two scales of rock/dune grain). Faded with distance so it never shimmers
    // far away, and intensifies as you descend -> the surface gains texture.
    float dist   = length(v_camRel);
    float detAmp = 1.0 - smoothstep(3000.0, 22000.0, dist);
    if(detAmp > 0.001){
        vec3 ref = abs(upN.y) < 0.99 ? vec3(0,1,0) : vec3(1,0,0);
        vec3 t1 = normalize(cross(ref, upN));
        vec3 t2 = cross(upN, t1);
        vec2 g = dfbmSlope(v_localPos, t1, t2, 0.020, 3.0, 4) * 5.0
               + dfbmSlope(v_localPos, t1, t2, 0.110, 0.7, 3) * 2.2;
        N = normalize(N - (t1*g.x + t2*g.y) * detAmp);
    }
    float ndl   = max(dot(N, L), 0.0);
    float slope = clamp(1.0 - dot(N, upN), 0.0, 1.0);   // 0 flat .. ~1 vertical

    float h   = v_height;
    float sea = u_waterLevel;
    bool hasSea = sea > -1.5;
    float lat = abs(upN.y);
    vec3 col;
    if(hasSea && h < sea){
        // Submerged seabed: bright sand in the shallows -> dark in the deep.
        float depth = clamp((sea - h) / max(0.001, sea + 1.0), 0.0, 1.0);
        vec3 sand = mix(u_colLow, vec3(0.78, 0.70, 0.50), 0.55);
        col = mix(sand, u_colHigh * 0.30, depth);
    } else {
        float span = max(0.05, 1.0 - sea);
        float t = clamp((h - sea) / span, 0.0, 1.0);
        vec3 ground = mix(u_colLow, u_colHigh, smoothstep(0.0, 0.5, t));
        if(hasSea){                                   // sandy beach at the waterline
            float beach = 1.0 - smoothstep(0.0, 0.02, h - sea);
            ground = mix(ground, vec3(0.82, 0.75, 0.55), beach * 0.6);
        }
        // Steep faces are scoured bare rock -> cliffs & ravine walls stand out.
        float rock = smoothstep(0.30, 0.65, slope);
        ground = mix(ground, u_colHigh * 0.75, rock);
        // Snow on high, poleward, gentle ground; sheer cliffs stay bare.
        float snowFac = h + lat * 0.45 - slope * 0.7;
        ground = mix(ground, u_colPeak, smoothstep(u_snowLevel, u_snowLevel + 0.12, snowFac));
        col = ground;
    }
    // Multi-scale albedo texturing (robust noise, planet-fixed so it is stable):
    // broad tonal patches + mid grain always, fine grain only resolves up close.
    float macro = dfbm(v_localPos * 0.0008, 4);
    float meso  = dfbm(v_localPos * 0.0120, 4);
    float micro = dfbm(v_localPos * 0.1300, 3);
    col *= 0.82 + 0.24 * macro;
    col *= 0.90 + 0.18 * meso;
    col *= mix(1.0, 0.86 + 0.30 * micro, detAmp);

    vec3 lit = col * (0.12 + u_sunColor * ndl * 1.5);
    frag = vec4(lit, 1.0);
}
)";

// Distant-planet marker: a screen-facing soft disc so planets are findable from
// across the system, fading out as the real sphere becomes resolvable.
static const char* kMarkerVS = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"(
layout(location=0) in vec2 a_corner;
uniform mat4  u_view;
uniform mat4  u_proj;
uniform vec3  u_relPos;
uniform float u_size;
uniform float u_logDepthFC;
out vec2 v_uv;
void main(){
    vec3 centerView = (u_view * vec4(u_relPos, 1.0)).xyz;
    vec3 posView    = centerView + vec3(a_corner * u_size, 0.0);
    vec4 clip = u_proj * vec4(posView, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    v_uv = a_corner;
}
)";

static const char* kMarkerFS = SE_GLSL_VERSION R"(
in vec2 v_uv;
uniform vec3  u_color;
uniform float u_alpha;
out vec4 frag;
void main(){
    float r = length(v_uv);
    if(r > 1.0) discard;
    float a = (1.0 - smoothstep(0.25, 1.0, r)) * u_alpha;
    frag = vec4(u_color, a);
}
)";

// Atmosphere shell. We rasterize the (enlarged) sphere only to cover the screen
// region; the actual colour is a single-scattering raymarch of the view ray
// through the atmosphere (Rayleigh + a Mie forward-glow), in camera-relative
// space. Optical depth is normalised by atmosphere thickness so the look is
// scale-independent and tunable via u_betaR / u_betaM / u_intensity.
static const char* kAtmoVS = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"(
layout(location=0) in vec3 a_pos;
uniform mat4  u_viewProj;
uniform vec3  u_relPos;
uniform float u_atmRadius;
uniform float u_logDepthFC;
out vec3 v_camRel;
void main(){
    vec3 camRel = u_relPos + a_pos * u_atmRadius;
    vec4 clip = u_viewProj * vec4(camRel, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    v_camRel = camRel;
}
)";

static const char* kAtmoFS = SE_GLSL_VERSION R"(
in vec3 v_camRel;
uniform vec3  u_relPos;        // planet centre relative to camera
uniform float u_planetRadius;
uniform float u_atmRadius;
uniform vec3  u_sunRel;        // sun relative to camera
uniform vec3  u_sunColor;
uniform vec3  u_betaR;         // per-channel Rayleigh coefficient (tinted)
uniform float u_betaM;         // Mie coefficient
uniform float u_intensity;
out vec4 frag;
const float PI = 3.14159265;
void main(){
    vec3 O = vec3(0.0);
    vec3 dir = normalize(v_camRel);
    vec3 C = u_relPos;
    float Ra = u_atmRadius, Rp = u_planetRadius;

    vec3  oc = O - C;
    float b  = dot(oc, dir);
    float disc = b*b - (dot(oc,oc) - Ra*Ra);
    if(disc <= 0.0) discard;
    float sq = sqrt(disc);
    float t0 = max(-b - sq, 0.0);
    float tEnd = -b + sq;
    // Clamp the far end to the planet's near surface (don't scatter through it).
    float dp = b*b - (dot(oc,oc) - Rp*Rp);
    if(dp > 0.0){ float tp = -b - sqrt(dp); if(tp > 0.0) tEnd = min(tEnd, tp); }
    if(tEnd <= t0) discard;

    float H  = max(1.0, Ra - Rp);
    float Hr = H * 0.28;
    vec3  S  = normalize(u_sunRel - C);

    const int VS = 16; const int LS = 6;
    float seg = (tEnd - t0) / float(VS);
    vec3 sum = vec3(0.0);
    float odV = 0.0;
    for(int i = 0; i < VS; i++){
        vec3 P = O + dir * (t0 + seg * (float(i) + 0.5));
        float h = length(P - C) - Rp;
        if(h < 0.0) continue;
        float dens = exp(-h / Hr);
        odV += dens * seg / H;
        // Optical depth from P toward the sun (in shadow if it crosses the planet).
        vec3  ocl = P - C;
        float bl  = dot(ocl, S);
        float dl  = bl*bl - (dot(ocl,ocl) - Ra*Ra);
        float tl  = -bl + sqrt(max(dl, 0.0));
        float lseg = tl / float(LS);
        float odL = 0.0; bool shadow = false;
        for(int j = 0; j < LS; j++){
            float hl = length(P + S*lseg*(float(j)+0.5) - C) - Rp;
            if(hl < 0.0){ shadow = true; break; }
            odL += exp(-hl / Hr) * lseg / H;
        }
        if(shadow) continue;
        sum += dens * exp(-u_betaR * (odV + odL)) * (seg / H);
    }

    float mu = dot(dir, S);
    float phaseR = 3.0 / (16.0*PI) * (1.0 + mu*mu);
    float g = 0.76, gg = g*g;
    float phaseM = (1.0 - gg) / (4.0*PI * pow(max(1e-3, 1.0 + gg - 2.0*g*mu), 1.5));
    vec3 col = u_sunColor * u_intensity * (u_betaR * phaseR + vec3(u_betaM) * phaseM) * sum;
    col = vec3(1.0) - exp(-max(col, vec3(0.0)));   // soft saturate: bright but never blows out
    frag = vec4(col, 1.0);
}
)";

// Build the shared chunk grid: (N+1)^2 interior verts + a skirt ring around the
// 4 edges. Vertex = (u, v, skirt). Drawn double-sided, so winding is unimportant.
static void buildGrid(int N, GLuint& vao, GLuint& vbo, GLuint& ibo, int& indexCount){
    std::vector<float> v;          // u,v,skirt
    std::vector<unsigned> idx;
    auto add = [&](float u, float w, float s){ v.push_back(u); v.push_back(w); v.push_back(s); };

    const int side = N + 1;
    for(int j = 0; j <= N; j++)
        for(int i = 0; i <= N; i++)
            add((float)i/N, (float)j/N, 0.0f);

    auto interior = [&](int i, int j){ return (unsigned)(j*side + i); };
    for(int j = 0; j < N; j++){
        for(int i = 0; i < N; i++){
            unsigned a = interior(i,j), b = interior(i+1,j);
            unsigned c = interior(i,j+1), d = interior(i+1,j+1);
            idx.insert(idx.end(), { a,c,b,  b,c,d });
        }
    }

    // Skirt ring: one skirt vertex per edge vertex, stitched to the edge.
    auto skirtEdge = [&](int i0,int j0,int di,int dj){
        unsigned base = (unsigned)(v.size()/3);
        for(int k = 0; k <= N; k++){
            int i = i0 + di*k, j = j0 + dj*k;
            add((float)i/N, (float)j/N, 1.0f);   // skirt copy of this edge vertex
        }
        for(int k = 0; k < N; k++){
            unsigned e0 = interior(i0+di*k,     j0+dj*k);
            unsigned e1 = interior(i0+di*(k+1), j0+dj*(k+1));
            unsigned s0 = base + k, s1 = base + k + 1;
            idx.insert(idx.end(), { e0,s0,e1,  e1,s0,s1 });
        }
    };
    skirtEdge(0,0,   1,0);   // bottom (j=0)
    skirtEdge(0,N,   1,0);   // top    (j=N)
    skirtEdge(0,0,   0,1);   // left   (i=0)
    skirtEdge(N,0,   0,1);   // right  (i=N)

    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(v.size()*sizeof(float)), v.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size()*sizeof(unsigned)), idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 3*sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 3*sizeof(float), (void*)(2*sizeof(float)));
    glBindVertexArray(0);
    indexCount = (int)idx.size();
}

// Cloud shell: a thin sphere above the surface, procedural fBm coverage, lit by
// the sun, alpha-blended. Sampled in the planet-fixed frame so clouds rotate
// with the planet.
static const std::string kCloudVS =
    std::string(SE_GLSL_VERSION) + SE_GLSL_LOGDEPTH + R"(
layout(location=0) in vec3 a_pos;
uniform mat4  u_viewProj;
uniform mat4  u_rot;
uniform vec3  u_relPos;
uniform float u_radius;
uniform float u_logDepthFC;
out vec3 v_local;
out vec3 v_camRel;
out vec3 v_worldN;
void main(){
    vec3 n = normalize(a_pos);
    vec3 camRel = mat3(u_rot) * (n * u_radius) + u_relPos;
    vec4 clip = u_viewProj * vec4(camRel, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    v_local = n;
    v_camRel = camRel;
    v_worldN = normalize(mat3(u_rot) * n);
}
)";

static const std::string kCloudFS =
    std::string(SE_GLSL_VERSION) + kNoise + R"(
in vec3 v_local;
in vec3 v_camRel;
in vec3 v_worldN;
uniform vec3  u_seed;
uniform vec3  u_sunRel;
uniform vec3  u_sunColor;
uniform vec3  u_cloudColor;
uniform float u_coverage;
out vec4 frag;
void main(){
    vec3 dir = normalize(v_local);                       // exact sphere dir (mesh-independent)
    float base = fbm(dir * 4.0  + u_seed,        6);     // large cloud masses
    float det  = fbm(dir * 13.0 + u_seed * 1.7,  4);     // finer detail
    float n = base * 0.6 + det * 0.4;
    float cov = smoothstep(u_coverage, u_coverage + 0.12, n);
    cov *= cov;                                          // feather edges, thin the coverage
    if(cov < 0.02) discard;
    vec3 N = normalize(v_worldN);
    vec3 L = normalize(u_sunRel - v_camRel);
    float ndl = max(dot(N, L), 0.0);
    vec3 col = u_cloudColor * (0.12 + u_sunColor * ndl * 1.2);
    frag = vec4(col, cov * 0.9);
}
)";

// Ocean: a sea-level surface drawn through the SAME chunk quadtree as the
// terrain (so its triangles stay small near the camera — a single fixed-
// tessellation sphere had ~100 km triangles up close, which broke vertex log-
// depth and got near-plane clipped, making the water vanish as you moved). The
// shading uses multi-scale animated wave normals, a Schlick-Fresnel sky term,
// and an HDR sun-glitter that shatters into sparkles. Lava seas reuse it
// emissively. Fragments over dry land are discarded for crisp coastlines.
static const std::string kOceanVS =
    std::string(SE_GLSL_VERSION) + SE_GLSL_LOGDEPTH + kNoise + R"(
layout(location=0) in vec2 a_uv;     // [0,1] within the chunk
layout(location=1) in float a_skirt; // 1 on the skirt ring, else 0
uniform mat4  u_viewProj;
uniform mat4  u_rot;
uniform vec3  u_relPos;
uniform float u_seaRadius;
uniform float u_logDepthFC;
uniform vec3  u_fnormal, u_fax, u_fay;
uniform vec2  u_origin;
uniform float u_size;
uniform float u_skirtDepth;
out vec3 v_local;
out vec3 v_camRel;
void main(){
    vec2 fp = u_origin + a_uv * u_size;
    vec3 n  = spherifyG(u_fnormal + u_fax*fp.x + u_fay*fp.y);
    vec3 pos = n * u_seaRadius - n * (a_skirt * u_skirtDepth);
    vec3 camRel = mat3(u_rot) * pos + u_relPos;
    vec4 clip = u_viewProj * vec4(camRel, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
    v_local  = n;
    v_camRel = camRel;
}
)";

static const std::string kOceanFS =
    std::string(SE_GLSL_VERSION) + kNoise + kDetailNoise + R"(
in vec3 v_local;
in vec3 v_camRel;
uniform mat4  u_rot;
uniform vec3  u_seed;
uniform vec3  u_sunRel;
uniform vec3  u_sunColor;
uniform vec3  u_colWater;      // deep water (or molten) colour
uniform float u_waterLevel;    // sea-level height (matches the terrain field)
uniform float u_seaRadius;
uniform float u_lava;          // 1 => molten lava sea
uniform float u_time;          // wall-clock seconds (wave animation)
uniform float u_coast;         // 1 => chunk touches land/shallows (sample terrain)
uniform float u_tMountain, u_tCanyon, u_tWarp, u_tTerrace;
out vec4 frag;

// Two stable swell scales in planet-fixed metres (don't swim as the camera
// moves; they scroll slowly with time). Kept coarse and low-octave so wave
// features stay well above the pixel footprint -> no specular shimmer.
float swellH(vec3 P, float t){
    return dfbm(P*0.0045 + vec3(t*0.25, 0.0, t*0.18), 2) * 0.75
         + dfbm(P*0.0130 + vec3(-t*0.35, 0.0, t*0.22), 2) * 0.30;
}
// Fine chop in camera-relative metres (only added in a near band where the
// footprint is tiny; allowed to drift since real ripples move). Two octaves so
// crests carry small ripples -> sharper, more water-like glints up close.
float chopH(vec3 P, float t){
    return dfbm(P*0.16 + vec3(t*1.0,  t*0.6, 0.0), 2) * 0.6
         + dfbm(P*0.52 + vec3(-t*1.4, t*0.9, 0.0), 2) * 0.4;
}

void main(){
    vec3 nLocal = normalize(v_local);
    bool lava = u_lava > 0.5;

    // Coastal chunks sample the full terrain field (to discard over dry land for
    // a crisp shoreline and tint the shallows); fully-deep open-water chunks skip
    // that ~25-tap evaluation entirely — a big speedup over open ocean.
    float shallow = 0.0;
    if(u_coast > 0.5){
        float terr = terrain(nLocal, u_seed, u_tWarp, u_tMountain, u_tCanyon, u_tTerrace);
        if(terr > u_waterLevel + 0.0015) discard;
        shallow = clamp(1.0 - max(0.0, u_waterLevel - terr) / 0.10, 0.0, 1.0);
    }

    vec3 baseN = normalize(mat3(u_rot) * nLocal);
    vec3 ref = abs(nLocal.y) < 0.99 ? vec3(0,1,0) : vec3(1,0,0);
    vec3 t1 = normalize(cross(ref, nLocal));
    vec3 t2 = cross(nLocal, t1);

    float dist = length(v_camRel);
    float t = u_time;
    vec3  pf = nLocal * u_seaRadius;   // planet-fixed metres (stable swells)
    vec3  pc = v_camRel;               // camera-relative metres (fine ripples)

    // Wave normal: gentle swells FADED OUT with distance so far water is a
    // smooth glossy mirror. (Sub-pixel wave detail + a tight specular is what
    // turned the sea into white-noise sparkle; fading to the smooth sphere
    // normal at range fixes it.) Fine chop is added only in a near band.
    float swellFade = 1.0 - smoothstep(9000.0, 60000.0, dist);
    float chopFade  = (1.0 - smoothstep(700.0, 3500.0, dist)) * (lava ? 0.0 : 1.0);
    vec2 slope = vec2(0.0);
    if(swellFade > 0.001){
        float es = 55.0;
        float s0 = swellH(pf, t), su = swellH(pf + t1*es, t), sv = swellH(pf + t2*es, t);
        slope += vec2(su - s0, sv - s0) * (lava ? 1.4 : 2.0) * swellFade;
    }
    if(chopFade > 0.001){
        float ec = 2.5;
        float c0 = chopH(pc, t), cu = chopH(pc + t1*ec, t), cv = chopH(pc + t2*ec, t);
        slope += vec2(cu - c0, cv - c0) * 2.4 * chopFade;
    }
    vec3 N = normalize(baseN - mat3(u_rot) * (t1*slope.x + t2*slope.y));

    vec3 V = normalize(-v_camRel);
    vec3 L = normalize(u_sunRel - v_camRel);
    float ndl = max(dot(N, L), 0.0);

    if(lava){
        float crack = dfbm(pf*0.03 + vec3(t*0.15), 4);
        vec3 col  = mix(u_colWater * 0.16, u_colWater, smoothstep(0.42, 0.72, crack + 0.12));
        float glow = smoothstep(0.5, 0.85, crack);
        vec3 lit = col * (0.5 + u_sunColor * ndl * 0.5) + u_colWater * (0.9 + 0.8 * glow);
        frag = vec4(lit, 1.0);
        return;
    }

    // Schlick fresnel (water F0 ~ 0.02): grazing angles are almost pure mirror.
    float fres = 0.02 + 0.98 * pow(1.0 - max(dot(N, V), 0.0), 5.0);

    // Sun reflection as two lobes: a tight bright CORE (a defined sun image on
    // smooth distant water; sharp sparkles on resolved ripple crests up close)
    // plus a soft broad HALO of glow around it. Safe to make the core tight
    // because the wave normals are smooth (faded) wherever they'd be sub-pixel.
    vec3  H    = normalize(L + V);
    float nh   = max(dot(N, H), 0.0);
    float core = pow(nh, 480.0);
    float halo = pow(nh, 32.0);
    float glint = (core * 2.4 + halo * 0.22) * step(0.0001, ndl);

    // Upwelling body light (from the seabed + in-water scatter) is broadly lit
    // by the sun's ELEVATION (smooth sphere normal), NOT Lambert-shaded by the
    // wave normal — that diffuse bumpiness is what made it look like plastic.
    // The waves instead reveal themselves through Fresnel reflection + glints.
    float sunUp   = max(dot(baseN, L), 0.0);
    vec3 deep     = u_colWater;
    vec3 shallowC = mix(u_colWater, vec3(0.10, 0.42, 0.46), 0.80);
    vec3 body     = mix(deep, shallowC, shallow);
    vec3 bodyLit  = body * (0.22 + u_sunColor * 0.62 * sunUp);
    vec3 sky      = vec3(0.16, 0.27, 0.46) + u_sunColor * 0.22;

    vec3 col = mix(bodyLit, sky, fres);    // wave structure shows via Fresnel
    col += u_sunColor * glint;
    col = vec3(1.0) - exp(-col * 1.4);     // soft HDR tone-map (no flat white)

    // Deep water is opaque so the (hidden) LOD skirts never show through; only
    // the shallows stay translucent to reveal the seabed.
    float alpha = mix(1.0, 0.5, shallow);
    frag = vec4(col, alpha);
}
)";

bool PlanetRenderer::init(){
    if(!surfaceProg_.build(kSurfVS.c_str(), kSurfFS.c_str())) return false;
    if(!atmoProg_.build(kAtmoVS, kAtmoFS)) return false;
    if(!cloudProg_.build(kCloudVS.c_str(), kCloudFS.c_str())) return false;
    if(!oceanProg_.build(kOceanVS.c_str(), kOceanFS.c_str())) return false;
    if(!markerProg_.build(kMarkerVS, kMarkerFS)) return false;
    buildGrid(gridN_, gridVao_, gridVbo_, gridIbo_, gridIndexCount_);
    atmoSphere_ = makeUVSphere(48, 64);   // shared by clouds (needs finer detail) + atmosphere

    const float quad[] = { -1,-1, 1,-1, 1,1, -1,-1, 1,1, -1,1 };
    glGenVertexArrays(1, &markerVao_);
    glBindVertexArray(markerVao_);
    glGenBuffers(1, &markerVbo_);
    glBindBuffer(GL_ARRAY_BUFFER, markerVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2*sizeof(float), (void*)0);
    glBindVertexArray(0);
    return true;
}

// Conservative planet-fixed AABB of a chunk (center + 4 corners on the sphere
// of radius `sphereR`, padded by the chunk span, relief and skirt depth), for
// frustum culling against a frustum expressed in the same frame.
static void chunkAABB(const FaceBasis& F, double u0, double v0, double size,
                      double sphereR, double pad, dvec3& bmin, dvec3& bmax){
    const double us[5] = { u0 + size*0.5, u0, u0 + size, u0,        u0 + size };
    const double vs[5] = { v0 + size*0.5, v0, v0,        v0 + size, v0 + size };
    for(int i = 0; i < 5; i++){
        dvec3 c{ F.n.x + F.ax.x*us[i] + F.ay.x*vs[i],
                 F.n.y + F.ax.y*us[i] + F.ay.y*vs[i],
                 F.n.z + F.ax.z*us[i] + F.ay.z*vs[i] };
        dvec3 p = spherify(c) * sphereR;
        if(i == 0){ bmin = bmax = p; continue; }
        bmin.x = std::min(bmin.x, p.x); bmin.y = std::min(bmin.y, p.y); bmin.z = std::min(bmin.z, p.z);
        bmax.x = std::max(bmax.x, p.x); bmax.y = std::max(bmax.y, p.y); bmax.z = std::max(bmax.z, p.z);
    }
    bmin -= dvec3{pad, pad, pad};
    bmax += dvec3{pad, pad, pad};
}

void PlanetRenderer::emitChunk(const Body& body, const dvec3& camLocal,
                               int face, double u0, double v0, double size, int depth){
    const FaceBasis& F = FACES[face];
    // Chunk center on the (undisplaced) sphere, planet-fixed meters.
    double cu = u0 + size*0.5, cv = v0 + size*0.5;
    dvec3 cube{ F.n.x + F.ax.x*cu + F.ay.x*cv,
                F.n.y + F.ax.y*cu + F.ay.y*cv,
                F.n.z + F.ax.z*cu + F.ay.z*cv };
    dvec3 center = spherify(cube) * body.radius;
    double dist = length(camLocal - center);
    double chunkWorldSize = body.radius * size;     // ~ arc length of the chunk

    // Frustum-cull whole subtrees: off-screen chunks (most of the planet when
    // close to the ground) cost neither subdivision nor draws, and the chunk
    // budget concentrates on what is actually visible. The AABB pad covers the
    // patch curvature, the signed relief band and the skirt depth.
    {
        dvec3 bmin, bmax;
        double pad = chunkWorldSize * 0.75 + body.seaLevel * 2.5 + 1.0;
        chunkAABB(F, u0, v0, size, body.radius, pad, bmin, bmax);
        if(chunkFrus_.classifyAABB(bmin, bmax) == Frustum::OUTSIDE) return;
    }

    // Subdivide when the chunk is large relative to its distance.
    const double splitFactor = 2.5;
    if(depth < maxDepth_ && chunkWorldSize > dist / splitFactor && chunkBudget_ > 4){
        double h = size * 0.5;
        emitChunk(body, camLocal, face, u0,     v0,     h, depth+1);
        emitChunk(body, camLocal, face, u0+h,   v0,     h, depth+1);
        emitChunk(body, camLocal, face, u0,     v0+h,   h, depth+1);
        emitChunk(body, camLocal, face, u0+h,   v0+h,   h, depth+1);
        return;
    }

    if(chunkBudget_ <= 0) return;
    chunkBudget_--;

    // Skirt deep enough to span the gap to a one-level-coarser neighbour. With
    // signed relief the surface can dip below the datum too, so allow for the
    // full relief band on either side.
    float skirtDepth = (float)(chunkWorldSize * 0.5 + body.seaLevel * 2.5 + 1.0);
    glUniform3f(surfaceProg_.loc("u_fnormal"), F.n.x, F.n.y, F.n.z);
    glUniform3f(surfaceProg_.loc("u_fax"),     F.ax.x, F.ax.y, F.ax.z);
    glUniform3f(surfaceProg_.loc("u_fay"),     F.ay.x, F.ay.y, F.ay.z);
    glUniform2f(surfaceProg_.loc("u_origin"),  (float)u0, (float)v0);
    surfaceProg_.set("u_size", (float)size);
    surfaceProg_.set("u_cell", (float)(size / gridN_));   // one cell, for normals
    surfaceProg_.set("u_skirtDepth", skirtDepth);
    glDrawElements(GL_TRIANGLES, gridIndexCount_, GL_UNSIGNED_INT, nullptr);
}

// Ocean counterpart of emitChunk: same quadtree, but draws a flat sea-level grid
// (no terrain displacement) with oceanProg_. Chunks that are entirely dry land
// are skipped; the rest are shaded per-fragment (coastline carved by discard).
void PlanetRenderer::emitOceanChunk(const Body& body, const dvec3& camLocal, double seaRadius,
                                    int face, double u0, double v0, double size, int depth){
    const FaceBasis& F = FACES[face];
    double cu = u0 + size*0.5, cv = v0 + size*0.5;
    dvec3 cube{ F.n.x + F.ax.x*cu + F.ay.x*cv,
                F.n.y + F.ax.y*cu + F.ay.y*cv,
                F.n.z + F.ax.z*cu + F.ay.z*cv };
    dvec3 cdir = spherify(cube);
    double chunkWorldSize = seaRadius * size;

    // Same frustum cull as the terrain chunks (waves displace far less than
    // terrain, but keep the generous pad — culling is only ever conservative).
    {
        dvec3 bmin, bmax;
        double pad = chunkWorldSize * 0.75 + body.seaLevel * 2.5 + 1.0;
        chunkAABB(F, u0, v0, size, seaRadius, pad, bmin, bmax);
        if(chunkFrus_.classifyAABB(bmin, bmax) == Frustum::OUTSIDE) return;
    }

    const double splitFactor = 2.5;
    if(depth < maxDepth_ && chunkWorldSize > length(camLocal - cdir*seaRadius) / splitFactor
       && chunkBudget_ > 4){
        double h = size * 0.5;
        emitOceanChunk(body, camLocal, seaRadius, face, u0,   v0,   h, depth+1);
        emitOceanChunk(body, camLocal, seaRadius, face, u0+h, v0,   h, depth+1);
        emitOceanChunk(body, camLocal, seaRadius, face, u0,   v0+h, h, depth+1);
        emitOceanChunk(body, camLocal, seaRadius, face, u0+h, v0+h, h, depth+1);
        return;
    }

    if(chunkBudget_ <= 0) return;
    // Cull chunks that are all dry land: if the LOWEST terrain across the chunk
    // (sampled at the centre + four corners) still sits a whole chunk-height
    // above the sea, no part of it can hold water. Sampling corners (not just the
    // centre) keeps thin coastal water at fine LOD; the size-scaled margin keeps
    // coarse chunks (correct) while skipping small near chunks over a continent.
    // The 5 samples are memoized across frames: the height field is a pure
    // function of (body seed, chunk), and re-running the full CPU terrain fBm
    // stack for ~2000 leaf chunks every frame cost ~10+ ms near a coastline.
    double minTerrR, maxTerrR;
    {
        // Chunks are dyadic, so (face, depth, grid coords) identify one exactly.
        uint64_t ui  = (uint64_t)((u0 + 1.0) / size + 0.5);
        uint64_t vi  = (uint64_t)((v0 + 1.0) / size + 0.5);
        uint64_t key = hashSeed(body.seed,
                                ((uint64_t)face << 56) | ((uint64_t)(uint32_t)depth << 48),
                                (ui << 24) | vi);
        auto it = oceanMemo_.find(key);
        if(it != oceanMemo_.end()){
            minTerrR = it->second.minR;
            maxTerrR = it->second.maxR;
        } else {
            minTerrR = surfaceRadius(body, cdir); maxTerrR = minTerrR;
            const double corners[4][2] = {{u0,v0}, {u0+size,v0}, {u0,v0+size}, {u0+size,v0+size}};
            for(const auto& c : corners){
                dvec3 cc{ F.n.x + F.ax.x*c[0] + F.ay.x*c[1],
                          F.n.y + F.ax.y*c[0] + F.ay.y*c[1],
                          F.n.z + F.ax.z*c[0] + F.ay.z*c[1] };
                double r = surfaceRadius(body, spherify(cc));
                minTerrR = std::min(minTerrR, r);
                maxTerrR = std::max(maxTerrR, r);
            }
            if(oceanMemo_.size() >= 400000) oceanMemo_.clear();   // ~10 MB cap
            oceanMemo_.emplace(key, ChunkMinMax{ (float)minTerrR, (float)maxTerrR });
        }
    }
    if(minTerrR > seaRadius + chunkWorldSize) return;
    chunkBudget_--;

    // Mark a chunk "deep" (skip the per-fragment terrain() sample, render solid
    // deep water) ONLY when its highest sampled point is below the shallow band
    // by more than the chunk's own span — so terrain can't spike up into the
    // shallows between samples, AND the deep/shallow boundary always lands in
    // uniformly deep water (no blocky seam). Otherwise sample terrain per-pixel.
    double deepThresh = seaRadius - (0.10 * body.seaLevel + chunkWorldSize);
    float coast = (maxTerrR > deepThresh) ? 1.0f : 0.0f;
    oceanProg_.set("u_coast", coast);

    // Skirt to hide LOD-boundary cracks. On a FLAT ocean the gap is only the
    // curvature sagitta of one coarse cell (~chunkWorldSize^2 / 512R) — tiny and
    // INVISIBLE for any chunk you see up close, so a tall skirt just shows as a
    // grid of walls at grazing angles. Use that quadratic (with margin), capped
    // linearly so the giant near-root chunk can't drop a skirt through the core.
    float skirtDepth = (float)std::min(chunkWorldSize * chunkWorldSize / (64.0 * body.radius),
                                       chunkWorldSize * 0.02);
    glUniform3f(oceanProg_.loc("u_fnormal"), F.n.x, F.n.y, F.n.z);
    glUniform3f(oceanProg_.loc("u_fax"),     F.ax.x, F.ax.y, F.ax.z);
    glUniform3f(oceanProg_.loc("u_fay"),     F.ay.x, F.ay.y, F.ay.z);
    glUniform2f(oceanProg_.loc("u_origin"),  (float)u0, (float)v0);
    oceanProg_.set("u_size", (float)size);
    oceanProg_.set("u_skirtDepth", skirtDepth);
    glDrawElements(GL_TRIANGLES, gridIndexCount_, GL_UNSIGNED_INT, nullptr);
}

void PlanetRenderer::render(const RenderContext& ctx, const Body& body, const dvec3& relPos, const quat& orientation){
    vec3 relPosF = vec3(relPos);
    mat4 rot = mat4_fromQuat(orientation);

    // Camera position in the planet-fixed frame (meters): rotate the camera's
    // offset from the planet centre by the inverse planet orientation.
    dvec3 camLocal = orientation.conjugate().rotate(relPos * -1.0);

    // Distant marker: a findable dot that fades out as the real sphere resolves.
    // Drawn first so the opaque surface overwrites it at close range.
    double dist = length(relPos);
    double tanH = std::tan(ctx.fovY * 0.5);
    double apparentPx = (tanH > 0.0 && dist > 0.0)
                      ? (body.radius / dist) / tanH * (ctx.screenH * 0.5) : 0.0;
    {
        float fade = (float)clampd(1.0 - (apparentPx - 0.5) / 2.5, 0.0, 1.0);
        if(fade > 0.001){
            float msize = (float)std::max(body.radius * 1.3, dist * 0.003);
            vec3 mc{ clampf(body.color.x*1.3f+0.1f,0,1),
                     clampf(body.color.y*1.3f+0.1f,0,1),
                     clampf(body.color.z*1.3f+0.1f,0,1) };
            glEnable(GL_DEPTH_TEST);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            markerProg_.use();
            markerProg_.set("u_view", ctx.view);
            markerProg_.set("u_proj", ctx.proj);
            markerProg_.set("u_relPos", relPosF);
            markerProg_.set("u_size", msize);
            markerProg_.set("u_logDepthFC", ctx.logDepthFC);
            markerProg_.set("u_color", mc);
            markerProg_.set("u_alpha", fade);
            glBindVertexArray(markerVao_);
            glDrawArrays(GL_TRIANGLES, 0, 6);
            glBindVertexArray(0);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }
    }

    // A sub-pixel body is fully represented by its marker: skip the surface,
    // ocean, cloud and atmosphere passes (a chunk-quadtree walk plus a dozen
    // draws each, invisible at this size).
    if(apparentPx < 0.5) return;

    // Frustum for chunk culling, in the planet-fixed frame chunk geometry is
    // generated in: clip = viewProj * (rot * pLocal + relPos), so the combined
    // matrix is viewProj * T(relPos) * rot.
    chunkFrus_ = Frustum::fromViewProj((ctx.viewProj * mat4::translation(relPosF) * rot).m);

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);   // double-sided

    surfaceProg_.use();
    surfaceProg_.set("u_viewProj", ctx.viewProj);
    surfaceProg_.set("u_rot", rot);
    surfaceProg_.set("u_relPos", relPosF);
    surfaceProg_.set("u_radius", (float)body.radius);
    surfaceProg_.set("u_relief", (float)body.seaLevel);
    surfaceProg_.set("u_logDepthFC", ctx.logDepthFC);
    surfaceProg_.set("u_isGas", body.isGasGiant ? 1.0f : 0.0f);
    surfaceProg_.set("u_baseColor", body.color);
    surfaceProg_.set("u_sunRel", ctx.sunRelCam);
    surfaceProg_.set("u_sunColor", ctx.sunColor);
    surfaceProg_.set("u_colLow",   body.colLow);
    surfaceProg_.set("u_colHigh",  body.colHigh);
    surfaceProg_.set("u_colPeak",  body.colPeak);
    surfaceProg_.set("u_waterLevel",    body.waterLevel);
    surfaceProg_.set("u_snowLevel",     body.snowLevel);
    surfaceProg_.set("u_tMountain", body.terrMountain);
    surfaceProg_.set("u_tCanyon",   body.terrCanyon);
    surfaceProg_.set("u_tWarp",     body.terrWarp);
    surfaceProg_.set("u_tTerrace",  body.terrTerrace);
    float sx = (float)((body.seed & 0xFFFF) * 0.001);
    float sy = (float)(((body.seed >> 16) & 0xFFFF) * 0.001);
    float sz = (float)(((body.seed >> 32) & 0xFFFF) * 0.001);
    surfaceProg_.set("u_seed", vec3{sx, sy, sz});

    glBindVertexArray(gridVao_);
    chunkBudget_ = 3000;
    for(int f = 0; f < 6; f++)
        emitChunk(body, camLocal, f, -1.0, -1.0, 2.0, 0);
    glBindVertexArray(0);

    // Ocean / lava sea: a sea-level surface walked through the SAME chunk
    // quadtree as the terrain (so triangles stay small up close), drawn after
    // the opaque surface so the seabed shows through the shallows.
    if(!body.isGasGiant && body.waterLevel > -1.5){
        double seaRadius = body.radius + (double)body.waterLevel * body.seaLevel;
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_TRUE);   // sea surface occludes clouds/atmosphere behind it
        oceanProg_.use();
        oceanProg_.set("u_viewProj", ctx.viewProj);
        oceanProg_.set("u_rot", rot);
        oceanProg_.set("u_relPos", relPosF);
        oceanProg_.set("u_seaRadius", (float)seaRadius);
        oceanProg_.set("u_logDepthFC", ctx.logDepthFC);
        oceanProg_.set("u_seed", vec3{sx, sy, sz});
        oceanProg_.set("u_sunRel", ctx.sunRelCam);
        oceanProg_.set("u_sunColor", ctx.sunColor);
        oceanProg_.set("u_colWater", body.colWater);
        oceanProg_.set("u_waterLevel", body.waterLevel);
        oceanProg_.set("u_lava", body.waterEmissive);
        oceanProg_.set("u_time", ctx.time);
        oceanProg_.set("u_tMountain", body.terrMountain);
        oceanProg_.set("u_tCanyon",   body.terrCanyon);
        oceanProg_.set("u_tWarp",     body.terrWarp);
        oceanProg_.set("u_tTerrace",  body.terrTerrace);
        glBindVertexArray(gridVao_);
        chunkBudget_ = 2200;
        for(int f = 0; f < 6; f++)
            emitOceanChunk(body, camLocal, seaRadius, f, -1.0, -1.0, 2.0, 0);
        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // Cloud shell (above the surface, below the atmosphere top).
    if(body.hasClouds && body.cloudHeight > 0.0){
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        cloudProg_.use();
        cloudProg_.set("u_viewProj", ctx.viewProj);
        cloudProg_.set("u_rot", rot);
        cloudProg_.set("u_relPos", relPosF);
        cloudProg_.set("u_radius", (float)(body.radius + body.cloudHeight));
        cloudProg_.set("u_logDepthFC", ctx.logDepthFC);
        cloudProg_.set("u_sunRel", ctx.sunRelCam);
        cloudProg_.set("u_sunColor", ctx.sunColor);
        cloudProg_.set("u_cloudColor", body.cloudColor);
        cloudProg_.set("u_coverage", body.cloudCoverage);
        cloudProg_.set("u_seed", vec3{sx + 11.3f, sy + 7.7f, sz + 3.1f}); // offset from terrain
        atmoSphere_.draw();
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // Atmosphere shell: additive single-scattering raymarch. The fragment
    // shader marches the FULL camera->shell path regardless of which fragment
    // invoked it, so each covered pixel must be rasterized exactly once:
    // drawn double-sided, the sky ring past the limb was added TWICE from
    // outside but once from inside (a brightness pop at the shell boundary).
    // Rasterize only the far hemisphere (with this mesh's inward winding,
    // back-face culling keeps it), which covers the whole silhouette from
    // outside and surrounds the camera inside. The depth test is off because
    // the march already clamps at the planet surface analytically — this also
    // lets the haze veil the terrain and any bodies drawn before this one
    // (aerial perspective) instead of being z-killed behind them.
    if(body.hasAtmosphere && body.atmosphereHeight > 0.0){
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);   // additive in-scatter
        glDepthMask(GL_FALSE);
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);

        // Rayleigh coefficients. The wavelength ratio (red<green<blue) must stay
        // mostly intact for a believable blue sky + warm horizon, so the per-
        // planet atmosphere colour only LIGHTLY tints it (heavy tinting starved
        // the red and turned horizons green). scatterStrength = optical depth
        // (low => blue sky), intensity (shader) = brightness.
        const float scatterStrength = 1.6f;
        vec3 ac = body.atmosphereColor;
        auto mixf = [](float a, float b, float t){ return a + (b - a) * t; };
        vec3 tint{ mixf(1.f, ac.x, 0.35f), mixf(1.f, ac.y, 0.35f), mixf(1.f, ac.z, 0.35f) };
        vec3 rayl{0.25f, 0.50f, 1.0f};
        vec3 betaR{ rayl.x*tint.x*scatterStrength,
                    rayl.y*tint.y*scatterStrength,
                    rayl.z*tint.z*scatterStrength };

        atmoProg_.use();
        atmoProg_.set("u_viewProj", ctx.viewProj);
        atmoProg_.set("u_relPos", relPosF);
        atmoProg_.set("u_atmRadius", (float)(body.radius + body.atmosphereHeight));
        atmoProg_.set("u_planetRadius", (float)body.radius);
        atmoProg_.set("u_logDepthFC", ctx.logDepthFC);
        atmoProg_.set("u_sunRel", ctx.sunRelCam);
        atmoProg_.set("u_sunColor", ctx.sunColor);
        atmoProg_.set("u_betaR", betaR);
        atmoProg_.set("u_betaM", 0.12f);
        atmoProg_.set("u_intensity", 26.0f);
        atmoSphere_.draw();
        glDisable(GL_CULL_FACE);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
}

void PlanetRenderer::destroy(){
    surfaceProg_.destroy();
    atmoProg_.destroy();
    cloudProg_.destroy();
    oceanProg_.destroy();
    markerProg_.destroy();
    atmoSphere_.destroy();
    if(markerVbo_) glDeleteBuffers(1, &markerVbo_);
    if(markerVao_) glDeleteVertexArrays(1, &markerVao_);
    markerVao_ = markerVbo_ = 0;
    if(gridIbo_) glDeleteBuffers(1, &gridIbo_);
    if(gridVbo_) glDeleteBuffers(1, &gridVbo_);
    if(gridVao_) glDeleteVertexArrays(1, &gridVao_);
    gridVao_ = gridVbo_ = gridIbo_ = 0;
}

} // namespace se
