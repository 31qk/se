#include "universe/system.h"
#include "universe/astro.h"
#include "universe/gasgiant.h"
#include "procedural/rng.h"
#include "procedural/blackbody.h"
#include <cmath>

namespace se {

static vec3 jitter(Rng& r, vec3 base, float amt){
    return vec3{ clampf(base.x + (float)r.gaussian()*amt, 0.f, 1.f),
                 clampf(base.y + (float)r.gaussian()*amt, 0.f, 1.f),
                 clampf(base.z + (float)r.gaussian()*amt, 0.f, 1.f) };
}

// Pick a surface class from insolation/seed and fill the body's palette. Moons
// are forced airless rock/ice (no oceans) so they never mirror their planet.
static void assignSurface(Body& b, double insol, bool isMoon, Rng& rng){
    using S = Body::Surface;
    if(isMoon){
        b.surface = (insol < 0.5 || rng.next() < 0.35) ? S::Ice : S::Rock;
    } else {
        if(insol > 4.0)         b.surface = S::Lava;
        else if(insol > 1.7)    b.surface = S::Desert;
        else if(insol < 0.35)   b.surface = S::Ice;
        else if(rng.next()<0.6) b.surface = S::Ocean;
        else                    b.surface = S::Rock;
    }
    b.waterLevel = -2.0f; b.snowLevel = 2.0f; b.waterEmissive = 0.0f;
    b.hasAtmosphere = false; b.atmosphereHeight = 0.0;

    // Terrain shaping defaults (overridden per class below). Airless moons get a
    // larger relief and more terracing so they read as rugged & cratered.
    double R = b.radius;
    b.seaLevel     = R * (isMoon ? rng.range(0.009, 0.017) : rng.range(0.006, 0.012));
    b.terrMountain = (float)rng.range(0.95, 1.45);
    b.terrCanyon   = (float)rng.range(0.35, 0.60);
    b.terrWarp     = (float)rng.range(0.22, 0.40);
    b.terrTerrace  = isMoon ? (float)rng.range(0.05, 0.22) : 0.0f;

    switch(b.surface){
    case S::Ocean:
        b.colWater = jitter(rng, vec3{0.02f,0.10f,0.28f}, 0.04f);   // deep ocean
        b.colLow   = jitter(rng, vec3{0.24f,0.42f,0.20f}, 0.10f);
        b.colHigh  = jitter(rng, vec3{0.40f,0.33f,0.25f}, 0.07f);
        b.colPeak  = vec3{0.95f,0.96f,0.98f};
        // Gentler relief: an atmosphere caps how tall mountains can plausibly get.
        b.seaLevel     = R * rng.range(0.0045, 0.0085);
        b.terrMountain = (float)rng.range(0.95, 1.40);
        b.terrCanyon   = (float)rng.range(0.30, 0.50);
        b.terrWarp     = (float)rng.range(0.26, 0.42);
        b.terrTerrace  = (float)rng.range(0.0, 0.14);
        b.waterLevel = (float)rng.range(-0.05, 0.12);
        b.snowLevel  = (float)rng.range(0.46, 0.74);
        b.hasAtmosphere = true;
        b.atmosphereColor = jitter(rng, vec3{0.35f,0.55f,0.95f}, 0.08f);
        b.atmosphereHeight = b.radius * rng.range(0.020, 0.035);
        b.hasClouds = true;
        b.cloudColor = jitter(rng, vec3{0.95f,0.96f,0.98f}, 0.04f);
        b.cloudCoverage = (float)rng.range(0.52, 0.66);   // scattered, not full cover
        b.cloudHeight = b.radius * rng.range(0.004, 0.007);
        break;
    case S::Desert:
        b.colLow  = jitter(rng, vec3{0.72f,0.50f,0.30f}, 0.10f);
        b.colHigh = jitter(rng, vec3{0.52f,0.30f,0.20f}, 0.10f);
        b.colPeak = jitter(rng, vec3{0.80f,0.70f,0.55f}, 0.05f);
        // Mesas & deep canyons: strong terracing + carving (Mars/Utah look).
        b.seaLevel     = R * rng.range(0.007, 0.013);
        b.terrMountain = (float)rng.range(1.05, 1.55);
        b.terrCanyon   = (float)rng.range(0.45, 0.75);
        b.terrWarp     = (float)rng.range(0.22, 0.36);
        b.terrTerrace  = (float)rng.range(0.30, 0.62);
        if(rng.next() < 0.6){
            b.hasAtmosphere = true;
            b.atmosphereColor = jitter(rng, vec3{0.80f,0.55f,0.35f}, 0.08f);
            b.atmosphereHeight = b.radius * rng.range(0.010, 0.020);
            if(rng.next() < 0.5){   // occasional dust clouds
                b.hasClouds = true;
                b.cloudColor = jitter(rng, vec3{0.85f,0.75f,0.60f}, 0.05f);
                b.cloudCoverage = (float)rng.range(0.62, 0.80);
                b.cloudHeight = b.radius * rng.range(0.005, 0.010);
            }
        }
        break;
    case S::Ice:
        b.colLow  = jitter(rng, vec3{0.70f,0.78f,0.86f}, 0.06f);
        b.colHigh = jitter(rng, vec3{0.55f,0.62f,0.72f}, 0.06f);
        b.colPeak = vec3{0.97f,0.98f,1.00f};
        // Fractured ridges and crevasses across an icy crust.
        b.seaLevel     = R * rng.range(0.005, 0.010);
        b.terrMountain = (float)rng.range(0.95, 1.35);
        b.terrCanyon   = (float)rng.range(0.40, 0.65);
        b.terrWarp     = (float)rng.range(0.20, 0.34);
        b.terrTerrace  = (float)rng.range(0.0, 0.20);
        b.snowLevel = (float)rng.range(-0.60, 0.10);
        if(!isMoon && rng.next() < 0.4){
            b.hasAtmosphere = true;
            b.atmosphereColor = jitter(rng, vec3{0.70f,0.80f,0.95f}, 0.06f);
            b.atmosphereHeight = b.radius * rng.range(0.010, 0.018);
        }
        break;
    case S::Lava:
        b.colWater = jitter(rng, vec3{1.00f,0.45f,0.10f}, 0.05f);
        b.colLow   = jitter(rng, vec3{0.18f,0.10f,0.09f}, 0.04f);
        b.colHigh  = jitter(rng, vec3{0.32f,0.18f,0.14f}, 0.05f);
        b.colPeak  = jitter(rng, vec3{0.40f,0.16f,0.10f}, 0.04f);
        // Jagged volcanic relief with molten lakes pooled in the lowlands.
        b.seaLevel     = R * rng.range(0.006, 0.011);
        b.terrMountain = (float)rng.range(1.05, 1.55);
        b.terrCanyon   = (float)rng.range(0.45, 0.70);
        b.terrWarp     = (float)rng.range(0.24, 0.40);
        b.terrTerrace  = (float)rng.range(0.0, 0.18);
        b.waterLevel = (float)rng.range(-0.06, 0.10);
        b.waterEmissive = 1.0f;
        b.hasAtmosphere = true;
        b.atmosphereColor = jitter(rng, vec3{0.90f,0.40f,0.20f}, 0.06f);
        b.atmosphereHeight = b.radius * rng.range(0.012, 0.020);
        break;
    case S::Rock:
    default: {
        float g = (float)rng.range(0.30, 0.62);
        b.colLow  = jitter(rng, vec3{g, g*0.95f, g*0.85f}, 0.05f);
        b.colHigh = jitter(rng, vec3{g*0.72f, g*0.66f, g*0.60f}, 0.05f);
        b.colPeak = jitter(rng, vec3{g*1.25f+0.10f, g*1.20f+0.10f, g*1.15f+0.10f}, 0.04f);
        // Bare rock: tall sharp ranges, deep canyons, prominent cliffs.
        b.seaLevel     = R * (isMoon ? rng.range(0.010, 0.018) : rng.range(0.008, 0.014));
        b.terrMountain = (float)rng.range(1.15, 1.75);
        b.terrCanyon   = (float)rng.range(0.45, 0.68);
        b.terrWarp     = (float)rng.range(0.25, 0.42);
        b.terrTerrace  = (float)rng.range(0.12, 0.40);
        break; }
    }
    // Keep the atmosphere shell above the tallest possible peak (max terrain
    // height is the 1.6x relief ceiling in terrain()) so no mountain ever spikes
    // through its own sky on thin-atmosphere worlds. Clouds are deliberately left
    // lower so peaks can rise realistically through the cloud deck.
    if(b.hasAtmosphere){
        double peakTop = 1.6 * b.seaLevel;
        if(b.atmosphereHeight < peakTop * 1.35) b.atmosphereHeight = peakTop * 1.35;
    }
    b.color = b.colLow;   // marker / HUD colour
}

void System::generate(uint64_t seed, SceneGraph& graph, Node* systemNode){
    bodies_.clear();
    belts_.clear();
    Rng rng(seed ? seed : 1);

    // --- Star ---------------------------------------------------------------
    auto starB = std::make_unique<Body>();
    Body* star = starB.get();
    double mSun = rng.range(0.25, 2.6);                  // solar masses
    star->type        = Body::Type::Star;
    star->name        = "Star";
    star->mass        = mSun * SOLAR_MASS;
    star->radius      = SOLAR_RADIUS * std::pow(mSun, 0.78);
    star->temperatureK= 5772.0 * std::pow(mSun, 0.52);
    star->color       = starTint(star->temperatureK);
    star->seed        = rng.nextU64();
    star->rotationPeriod = rng.range(8, 30) * SECONDS_PER_DAY;
    star->node        = graph.createNode("Star", systemNode, dvec3{0,0,0});
    star_ = star;
    bodies_.push_back(std::move(starB));

    double muStar = G * star->mass;
    double frostLine = 2.7 * AU * std::sqrt(std::max(0.3, mSun)); // rough

    // --- Planets ------------------------------------------------------------
    int planetCount = rng.rangeI(3, 8);
    double a = rng.range(0.3, 0.7) * AU;
    std::vector<double> orbitRadii;   // semi-major axes, for belt placement
    for(int i = 0; i < planetCount; i++){
        auto pB = std::make_unique<Body>();
        Body* p = pB.get();
        p->type   = Body::Type::Planet;
        p->name   = "Planet " + std::to_string(i + 1);
        p->parent = star;
        p->muParent = muStar;
        p->seed   = hashSeed(seed, (uint64_t)i + 1);

        p->orbit.a            = a;
        orbitRadii.push_back(a);
        p->orbit.e            = rng.range(0.0, 0.07);
        p->orbit.inclination  = rng.gaussian() * 3.0 * DEG2RAD;
        p->orbit.lonAscNode   = rng.range(0, TAU);
        p->orbit.argPeriapsis = rng.range(0, TAU);
        p->orbit.meanAnomaly0 = rng.range(0, TAU);
        p->rotationPeriod     = rng.range(8, 40) * 3600.0;
        p->axialTilt          = rng.range(0, 0.45);

        double insol = (1.0 * AU) / a * std::sqrt(std::max(0.3, mSun));
        bool gas = a > frostLine && rng.next() < 0.6;
        if(gas){
            p->isGasGiant     = true;
            p->surface        = Body::Surface::GasGiant;
            double rEarth     = rng.range(4.0, 11.0);
            p->radius         = rEarth * EARTH_RADIUS;
            p->mass           = std::pow(rEarth, 2.2) * EARTH_MASS * rng.range(5, 25);
            Rng cr(p->seed);
            p->color          = vec3{ (float)cr.range(0.55,0.85), (float)cr.range(0.45,0.70), (float)cr.range(0.30,0.60) };
            p->hasAtmosphere  = true;
            p->atmosphereColor= vec3{ p->color.x*0.7f+0.2f, p->color.y*0.7f+0.2f, p->color.z*0.7f+0.3f };
            p->atmosphereHeight = p->radius * 0.06;
            // Cloud-top (1-bar) temperature: drives the whole descent physics in
            // gasgiant.* — pressure, heat, and the crush depth you fall toward.
            p->cloudTopTempK  = gasGiantCloudTopTemp(star->temperatureK, star->radius, a, rEarth);

            // Some gas giants carry a banded ring system in their equatorial plane.
            if(cr.next() < 0.55){
                p->hasRings   = true;
                p->ringInner  = p->radius * cr.range(1.28, 1.65);
                p->ringOuter  = p->ringInner * cr.range(1.35, 2.15);
                // Icy/dusty tint, biased toward neutral but nudged by the planet hue.
                vec3 base{0.82f, 0.78f, 0.70f};
                p->ringColor  = vec3{ clampf(base.x*0.62f + p->color.x*0.38f, 0.f, 1.f),
                                      clampf(base.y*0.62f + p->color.y*0.38f, 0.f, 1.f),
                                      clampf(base.z*0.62f + p->color.z*0.38f, 0.f, 1.f) };
                p->ringOpacity = (float)cr.range(0.42, 0.80);
                p->ringSeed    = cr.nextU64();
            }
        } else {
            double rEarth     = rng.range(0.4, 1.7);
            p->radius         = rEarth * EARTH_RADIUS;
            p->mass           = std::pow(rEarth, 3.0) * EARTH_MASS;
            p->seaLevel       = p->radius * rng.range(0.0010, 0.0030); // placeholder; refined in assignSurface()
            Rng cr(p->seed ^ 0xABCDEFull);
            assignSurface(*p, insol, false, cr);
        }

        dvec3 p0 = p->orbit.positionAt(0.0, muStar);
        p->node = graph.createNode(p->name.c_str(), systemNode, p0);

        // --- Moons ----------------------------------------------------------
        int moonCount = p->isGasGiant ? rng.rangeI(1, 3) : rng.rangeI(0, 1);
        double muPlanet = G * p->mass;
        for(int m = 0; m < moonCount; m++){
            auto mB = std::make_unique<Body>();
            Body* mo = mB.get();
            mo->type   = Body::Type::Moon;
            mo->name   = p->name + " Moon " + std::to_string(m + 1);
            mo->parent = p;
            mo->muParent = muPlanet;
            mo->seed   = hashSeed(p->seed, (uint64_t)m + 100);
            mo->radius = p->radius * rng.range(0.08, 0.28);
            mo->mass   = std::pow(mo->radius / EARTH_RADIUS, 3.0) * EARTH_MASS;
            mo->orbit.a            = p->radius * rng.range(3.5, 18.0);
            mo->orbit.e            = rng.range(0.0, 0.05);
            mo->orbit.inclination  = rng.gaussian() * 5.0 * DEG2RAD;
            mo->orbit.lonAscNode   = rng.range(0, TAU);
            mo->orbit.argPeriapsis = rng.range(0, TAU);
            mo->orbit.meanAnomaly0 = rng.range(0, TAU);
            mo->rotationPeriod     = mo->orbit.period(muPlanet); // tidally locked
            mo->seaLevel = mo->radius * rng.range(0.0015, 0.0040);  // placeholder; refined in assignSurface()
            Rng cr(mo->seed ^ 0x13579BDFull);
            assignSurface(*mo, insol, true, cr);   // airless rock/ice, no oceans

            dvec3 m0 = mo->orbit.positionAt(0.0, muPlanet);
            mo->node = graph.createNode(mo->name.c_str(), p->node, m0);
            bodies_.push_back(std::move(mB));
        }

        bodies_.push_back(std::move(pB));
        a *= rng.range(1.45, 1.95);    // Titius-Bode-like spacing
    }

    // --- Asteroid belts -----------------------------------------------------
    // A dense main belt in the widest planetary gap, and an optional sparse
    // outer ("Kuiper") belt beyond the last planet.
    Rng br(hashSeed(seed, 0xBE17ull));
    auto addBelt = [&](double inner, double outer, int count, double vspread){
        if(outer <= inner || count <= 0) return;
        AsteroidBelt belt;
        belt.inner = inner; belt.outer = outer;
        belt.thickness = vspread;
        belt.count = count;
        double rMid = std::sqrt(inner * outer);
        belt.meanMotion = std::sqrt(muStar / (rMid * rMid * rMid));
        belt.color = vec3{ (float)br.range(0.46, 0.60),
                           (float)br.range(0.42, 0.52),
                           (float)br.range(0.34, 0.44) };
        belt.seed = br.nextU64();
        belts_.push_back(belt);
    };

    if(orbitRadii.size() >= 2){
        int    bestI = -1; double bestRatio = 1.0;
        for(size_t i = 0; i + 1 < orbitRadii.size(); i++){
            double ratio = orbitRadii[i + 1] / orbitRadii[i];
            if(ratio > bestRatio){ bestRatio = ratio; bestI = (int)i; }
        }
        // Planet spacing is in [1.45, 1.95), so the gate must be reachable; the
        // outer > inner*1.08 check below still rejects too-tight placements.
        if(bestI >= 0 && bestRatio > 1.6 && br.next() < 0.75){
            double inner = orbitRadii[bestI]     * 1.22;
            double outer = orbitRadii[bestI + 1] * 0.80;
            if(outer > inner * 1.08){
                // RNG draws in named locals: the order of evaluation of function
                // ARGUMENTS is compiler-defined, and "same seed -> same cosmos"
                // must hold across compilers.
                int    count   = br.rangeI(1800, 4800);
                double vspread = std::sqrt(inner * outer) * br.range(0.012, 0.030);
                addBelt(inner, outer, count, vspread);
            }
        }
    }
    if(!orbitRadii.empty() && br.next() < 0.55){
        double inner   = orbitRadii.back() * br.range(1.35, 1.70);
        double outer   = inner * br.range(1.50, 2.40);
        int    count   = br.rangeI(1500, 3600);
        double vspread = std::sqrt(inner * outer) * br.range(0.020, 0.050);
        addBelt(inner, outer, count, vspread);
    }
}

quat bodyOrientation(const Body& b){
    quat qTilt = quat::fromAxisAngle(dvec3{1,0,0}, b.axialTilt);
    quat qSpin = quat::fromAxisAngle(dvec3{0,1,0}, b.spin);
    return (qTilt * qSpin).normalized();
}

// --- CPU mirror of the GPU value-noise/fBm (planet_render.cpp kNoise) so that
// collision uses the same terrain height the shader displaces by. Done in float
// to match GLSL precision closely.
static float cf_fract(float x){ return x - std::floor(x); }
static float cf_h31(float x, float y, float z){
    x = cf_fract(x*0.3183099f + 0.1f); y = cf_fract(y*0.3183099f + 0.1f); z = cf_fract(z*0.3183099f + 0.1f);
    x *= 17.0f; y *= 17.0f; z *= 17.0f;
    return cf_fract(x*y*z*(x+y+z));
}
static float cf_vnoise(float x, float y, float z){
    float ix = std::floor(x), iy = std::floor(y), iz = std::floor(z);
    float fx = x-ix, fy = y-iy, fz = z-iz;
    fx = fx*fx*(3.0f-2.0f*fx); fy = fy*fy*(3.0f-2.0f*fy); fz = fz*fz*(3.0f-2.0f*fz);
    auto m = [](float a, float b, float t){ return a + (b-a)*t; };
    float c000=cf_h31(ix,iy,iz),     c100=cf_h31(ix+1,iy,iz);
    float c010=cf_h31(ix,iy+1,iz),   c110=cf_h31(ix+1,iy+1,iz);
    float c001=cf_h31(ix,iy,iz+1),   c101=cf_h31(ix+1,iy,iz+1);
    float c011=cf_h31(ix,iy+1,iz+1), c111=cf_h31(ix+1,iy+1,iz+1);
    return m(m(m(c000,c100,fx), m(c010,c110,fx), fy),
             m(m(c001,c101,fx), m(c011,c111,fx), fy), fz);
}
static float cf_fbm(float x, float y, float z, int oct){
    float s=0, a=0.5f, nrm=0;
    for(int i=0;i<oct;i++){ s += a*cf_vnoise(x,y,z); nrm += a; x*=2; y*=2; z*=2; a*=0.5f; }
    return nrm>0 ? s/nrm : 0;
}
static float cf_ridged(float x, float y, float z, int oct){
    float s=0, a=0.5f, f=1.0f, nrm=0;
    for(int i=0;i<oct;i++){
        float n = cf_vnoise(x*f, y*f, z*f);
        n = 1.0f - std::fabs(2.0f*n - 1.0f);
        n = n*n;
        s += a*n; nrm += a; f*=2.0f; a*=0.5f;
    }
    return nrm>0 ? s/nrm : 0;
}
static float cf_smoothstep(float a, float b, float x){
    float t = (x - a) / (b - a);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t*t*(3.0f - 2.0f*t);
}

// EXACT mirror of the GPU terrain() in planet_render.cpp (kNoise). Any change
// there must be reflected here or collision will drift from the visible surface.
static float cf_terrain(const dvec3& p, float sx, float sy, float sz,
                        float warp, float mtn, float can, float ter){
    float px=(float)p.x, py=(float)p.y, pz=(float)p.z;
    // Domain warp.
    float qx=px*1.6f+sx, qy=py*1.6f+sy, qz=pz*1.6f+sz;
    float wx=cf_fbm(qx,      qy,      qz,      2) - 0.5f;
    float wy=cf_fbm(qx+5.2f, qy+5.2f, qz+5.2f, 2) - 0.5f;
    float wz=cf_fbm(qx+9.7f, qy+9.7f, qz+9.7f, 2) - 0.5f;
    float pwx=px+wx*warp, pwy=py+wy*warp, pwz=pz+wz*warp;

    float cont = cf_fbm(pwx*1.3f+sx, pwy*1.3f+sy, pwz*1.3f+sz, 8)*2.0f - 1.0f;
    float land = cf_smoothstep(-0.30f, 0.30f, cont);

    float ridge     = cf_ridged(pwx*2.8f+sx*1.7f, pwy*2.8f+sy*1.7f, pwz*2.8f+sz*1.7f, 7);
    float mountains = ridge*ridge*land*mtn;
    float cv        = cf_ridged(pwx*5.3f+sx*2.3f, pwy*5.3f+sy*2.3f, pwz*5.3f+sz*2.3f, 6);
    float canyon    = cf_smoothstep(0.82f, 1.0f, cv)*land*can;

    float h = cont*0.55f + mountains - canyon*0.8f;

    float t  = h*7.0f;
    float ti = std::floor(t);
    float stepped = (ti + cf_smoothstep(0.55f, 0.85f, t - ti)) / 7.0f;
    h = h + (stepped - h)*ter;   // mix(h, stepped, ter)

    return h < -1.0f ? -1.0f : (h > 1.6f ? 1.6f : h);
}

double surfaceRadius(const Body& b, const dvec3& dir){
    if(b.isGasGiant || b.type == Body::Type::Star) return b.radius;
    dvec3 n = normalize(dir);
    float sx = (float)((b.seed & 0xFFFF) * 0.001);
    float sy = (float)(((b.seed >> 16) & 0xFFFF) * 0.001);
    float sz = (float)(((b.seed >> 32) & 0xFFFF) * 0.001);
    float h = cf_terrain(n, sx, sy, sz, b.terrWarp, b.terrMountain, b.terrCanyon, b.terrTerrace);
    return b.radius + (double)h * b.seaLevel;   // signed displacement about the datum
}

void System::update(double t){
    for(auto& b : bodies_){
        // Axial rotation for every body (drives surface spin in the renderer).
        if(b->rotationPeriod > 0.0)
            b->spin = std::fmod(t / b->rotationPeriod * TAU, TAU);
        // Star sits at the system origin; planets and moons follow their orbits.
        if(b->type == Body::Type::Star || !b->node || !b->parent) continue;
        b->node->localPos = b->orbit.positionAt(t, b->muParent);
    }
}

} // namespace se
