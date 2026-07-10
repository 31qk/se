#include "gfx/renderer.h"
#include "gfx/gl.h"
#include "universe/gasgiant.h"
#include "procedural/blackbody.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace se {

bool Renderer::init(){
    bool ok = true;
    // starfield + nebulae are initialized later (need the galaxy); see main.
    ok &= star_.init();
    ok &= planet_.init();
    ok &= ring_.init();
    ok &= asteroid_.init();
    ok &= orbit_.init();
    ok &= gasDive_.init();
    ok &= reticle_.init();
    return ok;
}

void Renderer::syncActiveGalaxy(const Universe& universe){
    int agi = universe.activeGalaxyIndex();
    if(agi == lastActiveGalaxy_) return;
    // Active galaxy changed: tear the resolved background down and rebuild it for
    // the new galaxy (or leave it empty when between galaxies). Infrequent
    // (galaxy crossings are minutes apart), so the shader/VBO rebuild is cheap.
    starfield_.destroy(); glow_.destroy(); nebula_.destroy();
    asteroid_.invalidate();   // belt cache is keyed by star index, which is per-galaxy
    if(agi >= 0){
        const Galaxy& g = universe.galaxy();
        if(!(starfield_.init(g) && glow_.init(g) && nebula_.init(g)))
            std::fprintf(stderr, "[renderer] failed to rebuild active-galaxy background\n");
    }
    lastActiveGalaxy_ = agi;
}

void Renderer::render(const Camera& cam, const Universe& universe, bool showOrbits,
                      double simTime, double animTime){
    if(w_ <= 0 || h_ <= 0) return;   // window minimized: nothing to draw, avoid /0

    syncActiveGalaxy(universe);
    const SceneGraph& graph = universe.graph();
    System* system          = universe.activeSystem();
    int     skipStarIndex   = universe.activeStarIndex();
    int     activeGalaxy    = universe.activeGalaxyIndex();
    float   activeStarLum   = (activeGalaxy >= 0 && skipStarIndex >= 0)
                              ? universe.galaxy().stars()[skipStarIndex].luminosity : 1.0f;

    glViewport(0, 0, w_, h_);
    glClearColor(0.0f, 0.0f, 0.01f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);

    RenderContext ctx;
    ctx.screenW = w_; ctx.screenH = h_;
    ctx.fovY = (float)cam.fovY;
    ctx.farPlane = 1.0e26f;   // spans the observable-universe galaxy field (log depth)
    float aspect = (float)w_ / (float)std::max(1, h_);
    ctx.view = cam.view();
    ctx.proj = mat4::perspective(ctx.fovY, aspect, 0.1f, ctx.farPlane);
    ctx.viewProj = ctx.proj * ctx.view;
    ctx.logDepthFC = (float)(2.0 / std::log2((double)ctx.farPlane + 1.0));
    ctx.time = (float)std::fmod(animTime, 10000.0);   // wrap: keep wave noise precise

    // Camera position in the universe (root) frame, and in the active galaxy's
    // centered-local frame (the resolved background renders in local frame to
    // keep the camera-relative f32 cast precise no matter where the galaxy is).
    dvec3 camWorld = SceneGraph::relativePosition(graph.root(), cam.ref) + cam.posRelRef;
    dvec3 camLocal = camWorld - universe.activeGalaxyCenter();

    // Dominant star, for lighting.
    if(system && system->star()){
        ctx.sunRelCam = vec3(cam.relativeTo(system->star()->node));
        ctx.sunColor  = system->star()->color;
    }

    // Daylight star-fade: when inside a sunlit atmosphere, wash out the stars.
    float starBright = 1.0f;
    if(system){
        for(const auto& b : system->bodies()){
            if(!b->hasAtmosphere || b->atmosphereHeight <= 0.0) continue;
            dvec3 toBody = cam.relativeTo(b->node);     // body - camera
            double dist = length(toBody);
            double alt = dist - b->radius;
            if(alt < b->atmosphereHeight && dist > 1.0){
                vec3 up = normalizef(vec3(toBody * -1.0));   // camera up = away from centre
                vec3 sunDir = normalizef(ctx.sunRelCam);     // star is far: direction ~ from camera
                float sunElev = dot(up, sunDir);
                double density = clampd(1.0 - alt / b->atmosphereHeight, 0.0, 1.0);
                double day = clampd((double)sunElev * 3.0, 0.0, 1.0);
                // Smooth gate: full washout well inside the atmosphere, fading
                // back in toward the top of the shell. Full daylight must reach
                // exactly 0: every background pass early-outs at <= 0.004, so a
                // 0.005 floor would keep drawing the whole invisible starfield.
                double g = clampd((density - 0.1) / 0.5, 0.0, 1.0);
                g = g*g*(3.0 - 2.0*g);
                starBright = (float)std::min((double)starBright, 1.0 - day * g);
            }
        }
    }

    // 1) Background. The whole galaxy field renders as distant billboards (the
    //    active galaxy hidden), then — if a galaxy is resolved — its diffuse glow
    //    + nebulosity + resolved stars in the galaxy's centered-local frame.
    //
    // Distant-galaxy visibility range opens smoothly with distance from the active
    // galaxy's centre: decluttered deep inside, full depth by ~15x its radius —
    // which is well inside both the 18x activate / 28x deactivate handoffs, so the
    // field already matches the intergalactic look when the galaxy hands off (no pop).
    double fieldReach = 1.0;
    if(activeGalaxy >= 0){
        double gr = universe.galaxies()[activeGalaxy].radius;
        fieldReach = smoothstepd(5.0 * gr, 15.0 * gr, length(camLocal));
    }
    galaxySprites_.render(ctx, camWorld, activeGalaxy, starBright, universe.galaxyAccel(), fieldReach);
    if(activeGalaxy >= 0){
        glow_.render(ctx, camLocal, starBright);
        nebula_.render(ctx, camLocal, starBright);
        starfield_.render(ctx, camLocal, skipStarIndex, starBright);
    }

    if(system){
        // How much of the star is occluded by bodies in front of it (so the glare
        // reacts — dims — when a planet transits in front of the sun).
        float sunVis = 1.0f;
        if(system->star() && system->star()->node){
            dvec3  sunRel  = cam.relativeTo(system->star()->node);
            double sunDist = length(sunRel);
            if(sunDist > 1.0){
                double sunAngR = system->star()->radius / sunDist;
                dvec3  sunDir  = sunRel * (1.0 / sunDist);
                for(const auto& b : system->bodies()){
                    if(b.get() == system->star() || !b->node) continue;
                    dvec3  bRel  = cam.relativeTo(b->node);
                    double bDist = length(bRel);
                    if(bDist <= 1.0 || bDist >= sunDist) continue;   // behind/at the star
                    double bAngR = b->radius / bDist;
                    dvec3  bDir  = bRel * (1.0 / bDist);
                    double sep     = std::acos(clampd(dot(sunDir, bDir), -1.0, 1.0));
                    double t       = clampd((bAngR + sunAngR - sep) / (2.0 * sunAngR), 0.0, 1.0);
                    double cover   = t * t * (3.0 - 2.0 * t);                      // smooth transit ramp
                    double areaCap = clampd((bAngR*bAngR) / (sunAngR*sunAngR), 0.0, 1.0);
                    if(cover > areaCap) cover = areaCap;   // small occluder blocks at most its own area
                    sunVis *= (float)(1.0 - cover);
                }
            }
        }

        // 3) Bodies, sorted far-to-near (a gas giant's rings draw right after it,
        //    over its depth). Order matters for the blended passes: atmosphere
        //    shells and ring translucency write no depth, so a body drawn later
        //    but sitting farther away would overwrite the haze that should veil
        //    it — e.g. a moon rising behind a planet's limb losing the tint.
        drawOrder_.clear();
        for(const auto& b : system->bodies())
            drawOrder_.push_back({ b.get(), cam.relativeTo(b->node) });
        std::sort(drawOrder_.begin(), drawOrder_.end(),
                  [](const BodyDraw& a, const BodyDraw& b){
                      return lengthSq(a.relCam) > lengthSq(b.relCam);
                  });
        for(const BodyDraw& d : drawOrder_){
            const Body* b = d.body;
            if(b->type == Body::Type::Star){
                star_.render(ctx, vec3(d.relCam), b->radius, b->color, activeStarLum);
            } else {
                planet_.render(ctx, *b, d.relCam, bodyOrientation(*b));
                if(b->hasRings){
                    quat ringRot = quat::fromAxisAngle(dvec3{1,0,0}, b->axialTilt);
                    ring_.render(ctx, *b, d.relCam, ringRot);
                }
            }
        }
        // 4) Orbit ellipses (around each body's parent). Drawn AFTER the bodies:
        //    the lines write no depth, so drawn earlier a body rendered later
        //    would overwrite even the segment passing in FRONT of it. Drawn now,
        //    the depth test hides the segment behind a body and keeps the
        //    segment in front visible.
        if(showOrbits) for(const auto& b : system->bodies()){
            if(!b->parent || !b->parent->node) continue;
            vec3 focusRel = vec3(cam.relativeTo(b->parent->node));
            vec3 col = (b->type == Body::Type::Moon) ? vec3{0.4f,0.45f,0.5f} : vec3{0.35f,0.5f,0.7f};
            orbit_.render(ctx, b->orbit, focusRel, col);
        }
        // 5) Asteroid belts (after the opaque bodies so depth occludes them).
        if(system->star()){
            vec3 starRelCam = vec3(cam.relativeTo(system->star()->node));
            asteroid_.render(ctx, system, skipStarIndex, starRelCam, simTime,
                             ctx.sunColor, starBright);
            // 5) Sun lens flare OVER the whole system (after bodies + belts).
            star_.renderFlare(ctx, starRelCam, system->star()->radius,
                              system->star()->color, activeStarLum, sunVis);
        }
    }

    // 5.5) Gas-giant descent veil. If the camera has sunk into a gas giant's
    //      atmosphere, draw the thickening, glowing, lightning-lit murk over the
    //      whole frame, driven by the live pressure/temperature at this depth.
    if(system){
        const Body* dive = nullptr;
        double diveR = 0.0, diveDepth = -1.0e30;   // pick the body we're deepest in
        for(const auto& b : system->bodies()){
            if(!b->isGasGiant) continue;
            double r = length(cam.relativeTo(b->node));
            double entry = b->radius + b->atmosphereHeight;
            if(r < entry){
                double depth = b->radius - r;       // + below cloud tops
                if(depth > diveDepth){ diveDepth = depth; diveR = r; dive = b.get(); }
            }
        }
        if(dive){
            GasProfile prof = gasProfile(*dive);
            GasState   gs   = gasGiantState(prof, diveR);
            double barP = std::max(1.0e-4, gs.pressureBar);

            // Opacity: murk thickens with pressure (log ramp 0.15 -> 40 bar, so the
            // sun is fully occluded once you sink below the cloud decks — no bright
            // disc bleeding through the deep), plus a faint entry haze across the
            // shell so the boundary is felt.
            double lp = (std::log10(barP) - std::log10(0.15)) / (std::log10(40.0) - std::log10(0.15));
            lp = clampd(lp, 0.0, 1.0); lp = lp*lp*(3.0 - 2.0*lp);
            double atmH = std::max(1.0, dive->atmosphereHeight);
            double shellFrac = clampd((dive->radius + atmH - diveR) / atmH, 0.0, 1.0);
            double opacity = clampd(std::max(lp, 0.15 * shellFrac), 0.0, 1.0);

            // Sunlit murk colour, dimmed as sunlight is extinguished with depth.
            vec3 murk{ dive->color.x*0.5f + dive->atmosphereColor.x*0.5f,
                       dive->color.y*0.5f + dive->atmosphereColor.y*0.5f,
                       dive->color.z*0.5f + dive->atmosphereColor.z*0.5f };
            dvec3 toBody = cam.relativeTo(dive->node);          // body - camera
            vec3 down    = normalizef(vec3(toBody));            // toward the planet centre
            vec3 upDir   = down * -1.0f;                        // away from centre
            vec3 sunDir  = normalizef(ctx.sunRelCam);
            double day   = clampd(0.18 + 0.82 * clampd((double)dot(upDir, sunDir), 0.0, 1.0), 0.0, 1.0);
            double light = std::exp(-std::max(0.0, barP - 0.5) / 25.0);   // sunlight dies by ~100 bar
            float  fogK  = (float)(day * light * 0.85);

            // Thermal glow: the deep envelope incandesces. Colour is the genuine
            // blackbody colour of the local temperature; strength climbs with heat.
            double T = gs.temperatureK;
            double glow = smoothstepd(700.0, 2500.0, T) * 0.7 + smoothstepd(2500.0, 8000.0, T) * 1.4;

            // Storm lightning lives in the cloud decks (~2-60 bar); cloudiness fades
            // the puffy decks into clear deep haze.
            double lightning  = smoothstepd(1.5, 3.5, barP) * (1.0 - smoothstepd(28.0, 80.0, barP));
            double cloudiness = smoothstepd(0.3, 0.5, barP) * (1.0 - smoothstepd(12.0, 60.0, barP));

            // Zonal wind direction: tangent to the planet (perpendicular to gravity
            // and the spin axis), so clouds and precipitation blow along the bands.
            quat o   = bodyOrientation(*dive);
            vec3 axis = vec3(o.rotate(dvec3{0,1,0}));
            vec3 windDir = cross(axis, down);
            float wl = lengthf(windDir);
            if(wl < 1.0e-4f){ windDir = cross(down, vec3{0,1,0}); wl = lengthf(windDir); }
            windDir = (wl > 1.0e-4f) ? windDir * (1.0f/wl) : vec3{1,0,0};

            // Precipitation (rain / diamond rain) is disabled for now — the shader
            // path still exists; set dp.precip/dp.diamond below to re-enable. The
            // amounts would be:
            //   rain    = smoothstepd(2,4,barP) * (1 - smoothstepd(12,45,barP));
            //   diamond = smoothstepd(80,1500,barP) * (1 - smoothstepd(6e5,1.2e6,barP));
            //   precip  = clampd(max(rain*0.7, diamond), 0, 1);

            GasDiveParams dp;
            dp.fogColor  = vec3{ murk.x * ctx.sunColor.x * fogK,
                                 murk.y * ctx.sunColor.y * fogK,
                                 murk.z * ctx.sunColor.z * fogK };
            dp.glowColor = blackbodyRGB(T);
            dp.camRight  = vec3(cam.right());
            dp.camUp     = vec3(cam.up());
            dp.camFwd    = vec3(cam.forward());
            dp.downDir   = down;
            dp.windDir   = windDir;
            dp.camPos    = vec3(toBody * -1.0);   // camera relative to the planet centre (m)
            dp.glow      = (float)glow;
            dp.opacity   = (float)opacity;
            dp.lightning = (float)lightning;
            dp.cloudiness= (float)cloudiness;
            dp.windSpeed = (float)gs.windSpeed;
            dp.precip    = 0.0f;   // particles off for now (default; re-enable above)
            dp.diamond   = 0.0f;
            dp.tanHalf   = (float)std::tan(ctx.fovY * 0.5);
            dp.aspect    = (float)w_ / (float)std::max(1, h_);
            gasDive_.render(ctx, dp);
        }
    }

    // 6) Overlay.
    reticle_.render(w_, h_);

    checkGL("frame");
}

void Renderer::destroy(){
    glow_.destroy();
    starfield_.destroy();
    galaxySprites_.destroy();
    nebula_.destroy();
    star_.destroy();
    planet_.destroy();
    ring_.destroy();
    asteroid_.destroy();
    orbit_.destroy();
    gasDive_.destroy();
    reticle_.destroy();
}

} // namespace se
