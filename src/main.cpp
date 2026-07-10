// SpaceEngine (C++/OpenGL) — seamless-scale universe demo.
//
// Controls:
//   Mouse        look (captured)        Tab   toggle mouse capture
//   W/S A/D      move / strafe          R/Spc up   F/Ctrl down
//   Q/E          roll                   Shift  boost x8
//   Wheel        throttle (fly speed)   [ / ]  time warp down / up
//   P            pause/resume time      O / 0  toggle orbit lines
//   Esc          quit                   (collision keeps you above the surface)
//
// Every star in the galaxy is enterable: fly toward any star and its planetary
// system is generated on approach.
#include "platform/window_win32.h"
#include "platform/gl_loader.h"
#include "gfx/gl.h"
#include "gfx/camera.h"
#include "gfx/renderer.h"
#include "universe/universe.h"
#include "universe/astro.h"
#include "universe/gasgiant.h"
#include <GL/gl.h>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <string>

using namespace se;

static std::string formatDist(double m){
    char buf[64];
    double a = std::fabs(m);
    if(a < 1.0e3)         std::snprintf(buf, sizeof buf, "%.1f m", m);
    else if(a < 1.0e9)    std::snprintf(buf, sizeof buf, "%.1f km", m / 1.0e3);
    else if(a < 0.25*LY)  std::snprintf(buf, sizeof buf, "%.3f AU", m / AU);
    else                  std::snprintf(buf, sizeof buf, "%.3f ly", m / LY);
    return buf;
}

// Pressure readout for the dive HUD: bar -> kbar -> Mbar as it climbs.
static std::string formatPressure(double pa){
    char buf[48];
    double bar = pa / 1.0e5;
    if(bar < 1.0e3)      std::snprintf(buf, sizeof buf, "%.1f bar",  bar);
    else if(bar < 1.0e6) std::snprintf(buf, sizeof buf, "%.2f kbar", bar / 1.0e3);
    else                 std::snprintf(buf, sizeof buf, "%.3f Mbar", bar / 1.0e6);
    return buf;
}

int main(){
    Window win;
    if(!win.create(1280, 720, "SpaceEngine (C++/OpenGL)")){
        std::fprintf(stderr, "Failed to create window\n");
        return 1;
    }
    if(!loadGLFunctions()){
        std::fprintf(stderr, "Some GL functions failed to load; aborting.\n");
        return 1;
    }
    std::printf("GL_VERSION : %s\nGL_RENDERER: %s\n",
                (const char*)glGetString(GL_VERSION),
                (const char*)glGetString(GL_RENDERER));
    std::fflush(stdout);

    // --- Build the universe -------------------------------------------------
    // A field of galaxies across observable-universe scale. Only the galaxy the
    // camera is in/near is resolved into its full 200k-star catalogue; the rest
    // are distant billboards. The home galaxy (a spiral) sits at the origin.
    Universe universe;
    // Per-morphology star counts are set in Universe (spiral 200k, barred 300k,
    // elliptical 750k); this default is used for the rest (irregular, lenticular).
    universe.init(0xC0FFEEull, /*galaxies*/ 2000000, /*universeRadius*/ 1.0e25,
                  /*defaultStars*/ 500000, /*galaxyRadius*/ 5.0e20);

    Renderer renderer;
    if(!renderer.init() || !renderer.initBackground(universe)){
        std::fprintf(stderr, "Renderer init failed (see shader errors above)\n");
        return 1;
    }
    renderer.resize(win.width(), win.height());

    // --- Camera: start a few AU out from a star in a spiral arm -------------
    int startStar = universe.nearestStar(dvec3{2.6e20, 0.0, 1.0e20});
    if(startStar < 0){   // no active galaxy / empty catalogue: don't index with -1
        std::fprintf(stderr, "No start star found (empty universe?)\n");
        return 1;
    }
    Camera cam;
    cam.ref = universe.graph().root();
    cam.posRelRef = universe.starPos(startStar) + dvec3{0.0, 0.3*AU, 4.0*AU};
    cam.orientation = quat{0,0,0,1};
    cam.fovY = 55.0 * DEG2RAD;
    cam.speed = 0.3 * AU;

    win.setCaptureMouse(true);

    // --- Timing / sim state -------------------------------------------------
    LARGE_INTEGER freq, prev; QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&prev);
    double simTime  = 0.0;
    double animTime = 0.0;         // wall-clock seconds for surface animation (waves)
    double timeWarp = 5.0e5;
    bool   paused   = true;        // start with time stopped (warp 0)
    bool   showOrbits = true;
    double titleTimer = 0.0; int frames = 0; double fps = 0.0;

    while(!win.shouldClose()){
        win.pollEvents();
        if(win.input.keyDown(VK_ESCAPE)) break;

        LARGE_INTEGER now; QueryPerformanceCounter(&now);
        double dt = (double)(now.QuadPart - prev.QuadPart) / (double)freq.QuadPart;
        prev = now;
        if(dt > 0.1) dt = 0.1;
        animTime += dt;   // advances with real time even when the sim is paused

        if(win.input.keyPressed(VK_TAB)) win.setCaptureMouse(!win.mouseCaptured());
        if(win.input.keyPressed('P'))    paused = !paused;
        if(win.input.keyPressed('O') || win.input.keyPressed('0')) showOrbits = !showOrbits;
        if(win.input.keyPressed(0xDD))   timeWarp *= 2.0;   // ']'
        if(win.input.keyPressed(0xDB))   timeWarp /= 2.0;   // '['

        if(!paused) simTime += dt * timeWarp;

        // Activate/deactivate systems and advance orbits.
        universe.update(cam, simTime);
        System* sys = universe.activeSystem();

        // Nearest body in the active system drives rebasing + speed scaling.
        Body* nearest = nullptr;
        double nearestSurf = 1.0e30;
        if(sys){
            for(const auto& b : sys->bodies()){
                double d = length(cam.relativeTo(b->node));
                double surf = d - b->radius;
                if(surf < nearestSurf){ nearestSurf = surf; nearest = b.get(); }
            }
            if(nearest) cam.rebaseTo(nearest->node);
        }

        // --- Gas-giant descent: a gas giant has NO solid surface. Sinking past
        //     the cloud tops thickens the air until drag throttles you to a crawl,
        //     and you fall toward a crushing, white-hot metallic-hydrogen floor
        //     instead of bouncing off the clouds like a wall. --------------------
        bool       diving = false;
        GasProfile gprof{};
        GasState   gstate{};
        double ctrlDist = nearestSurf < 0 ? 1.0 : nearestSurf;
        if(nearest && !nearest->isGasGiant){
            // Speed must scale to the REAL local surface, not the datum sphere:
            // terrain is displaced up to ±1.6x seaLevel about the datum, so in a
            // canyon or over an ocean floor the datum-based distance goes
            // negative and would clamp flight to a permanent ~2 m/s crawl.
            quat orient = bodyOrientation(*nearest);
            dvec3 camLocal = orient.conjugate().rotate(cam.posRelRef);
            double dist = length(camLocal);
            if(dist > 1.0){
                double surfR = surfaceRadius(*nearest, camLocal * (1.0 / dist));
                if(nearest->waterLevel > -1.5f){
                    double seaR = nearest->radius + (double)nearest->waterLevel * nearest->seaLevel;
                    if(seaR > surfR) surfR = seaR;
                }
                ctrlDist = std::max(1.0, dist - surfR);
            }
        }
        if(nearest && nearest->isGasGiant){
            gprof = gasProfile(*nearest);
            quat orient = bodyOrientation(*nearest);
            double r = length(orient.conjugate().rotate(cam.posRelRef));
            if(r < nearest->radius + nearest->atmosphereHeight){
                diving = true;
                gstate = gasGiantState(gprof, r);
                // Speed auto-scales to the distance to the crush floor, exactly the
                // way a normal planet scales to its surface — so you plunge in FAST
                // up high (no artificial cap). The dense deep fluid then drags you
                // down via a smooth factor that only bites once the air is genuinely
                // thick, braking you to a crawl as you near the metallic floor.
                double distToCrush = std::max(1.0, r - gprof.crushRadius);
                double drag = 1.0 / (1.0 + gstate.density / 15.0);   // ~1 thin, ->0 dense
                ctrlDist = std::max(0.1, distToCrush * drag);
            }
        }

        cam.update(win.input, dt, ctrlDist);

        // Collision: keep the camera above the surface (rocky/ocean worlds) or
        // above the crush depth (gas giants). After rebaseTo(nearest), posRelRef
        // is the camera offset from that body.
        double altAboveGround = nearestSurf;
        if(nearest){
            quat orient = bodyOrientation(*nearest);
            dvec3 camLocal = orient.conjugate().rotate(cam.posRelRef);
            double dist = length(camLocal);
            if(dist > 1.0){
                dvec3 dir = camLocal * (1.0 / dist);
                if(nearest->isGasGiant){
                    // The metallic-hydrogen layer is the true bottom — unpassable.
                    double crushR = gprof.crushRadius;
                    if(dist < crushR){ cam.posRelRef = orient.rotate(dir * crushR); dist = crushR; }
                    altAboveGround = dist - nearest->radius;   // <0 => below cloud tops
                } else {
                    double surfR = surfaceRadius(*nearest, dir);
                    // On water/lava worlds the sea surface is a floor too, so you
                    // skim the ocean instead of dropping to the bare seabed.
                    if(nearest->waterLevel > -1.5f){
                        double seaR = nearest->radius + (double)nearest->waterLevel * nearest->seaLevel;
                        if(seaR > surfR) surfR = seaR;
                    }
                    double eye = clampd(nearest->radius * 1.0e-6, 1.5, 50.0);
                    if(dist < surfR + eye){ cam.posRelRef = orient.rotate(dir * (surfR + eye)); dist = surfR + eye; }
                    altAboveGround = dist - surfR;   // height above local terrain
                }
            }
        }

        renderer.resize(win.width(), win.height());
        renderer.render(cam, universe, showOrbits, simTime, animTime);
        win.swapBuffers();

        // Title-bar telemetry HUD.
        frames++; titleTimer += dt;
        if(titleTimer >= 0.25){
            fps = frames / titleTimer; frames = 0; titleTimer = 0;
            char title[320];
            if(sys && nearest && diving){
                // Descent telemetry: how deep, and how close to death.
                char where[64];
                if(gstate.depth >= 0.0) std::snprintf(where, sizeof where, "depth %s", formatDist(gstate.depth).c_str());
                else                    std::snprintf(where, sizeof where, "alt %s",   formatDist(-gstate.depth).c_str());
                std::snprintf(title, sizeof title,
                    "DIVING %s  |  %s  |  %s/s  |  P %s  |  T %.0f K  |  wind %.0f m/s  |  %s  |  %s",
                    nearest->name.c_str(), where, formatDist(cam.speed).c_str(),
                    formatPressure(gstate.pressurePa).c_str(),
                    gstate.temperatureK, gstate.windSpeed,
                    gasLayerName(gstate.layer), gasDangerText(gstate.danger));
            } else if(sys && nearest){
                std::snprintf(title, sizeof title,
                    "SpaceEngine  |  %s: alt %s  |  speed %s/s  |  warp x%.0f  |  t=%.1f d  |  %.0f fps",
                    nearest->name.c_str(), formatDist(altAboveGround).c_str(),
                    formatDist(cam.speed).c_str(), paused ? 0.0 : timeWarp, simTime / SECONDS_PER_DAY, fps);
            } else {
                dvec3 camWorld = SceneGraph::relativePosition(universe.graph().root(), cam.ref) + cam.posRelRef;
                int agi = universe.activeGalaxyIndex();
                if(agi >= 0){
                    int ns = universe.nearestStar(camWorld);
                    double d = ns >= 0 ? length(universe.starPos(ns) - camWorld) : 0.0;
                    std::snprintf(title, sizeof title,
                        "SpaceEngine  |  %s galaxy  |  nearest star %s  |  speed %s/s  |  %.0f fps",
                        galaxyTypeName(universe.galaxies()[agi].type),
                        formatDist(d).c_str(), formatDist(cam.speed).c_str(), fps);
                } else {
                    int ng = universe.nearestGalaxy(camWorld);
                    double d = ng >= 0 ? length(universe.galaxies()[ng].center - camWorld) : 0.0;
                    const char* tn = ng >= 0 ? galaxyTypeName(universe.galaxies()[ng].type) : "?";
                    std::snprintf(title, sizeof title,
                        "SpaceEngine  |  intergalactic  |  nearest galaxy (%s) %s  |  speed %s/s  |  %.0f fps",
                        tn, formatDist(d).c_str(), formatDist(cam.speed).c_str(), fps);
                }
            }
            SetWindowTextA(win.hwnd(), title);
        }
    }

    renderer.destroy();
    win.destroy();
    return 0;
}
