#pragma once
// Gas-giant descent overlay. When the camera sinks below a gas giant's cloud
// tops there is nothing solid to see — only an ever-thickening, churning,
// lightning-lit murk that goes black as sunlight dies and then glows from the
// heat of the deep interior. This draws that as a full-screen veil whose colour,
// opacity, thermal glow and lightning are driven by the live atmospheric state
// (pressure/temperature/density) computed in gasgiant.*. It is the thing that
// makes falling into a gas giant feel like falling into a grave.
#include "gfx/gl.h"
#include "gfx/render_context.h"
#include "core/math.h"

namespace se {

// CPU-side visual parameters for one frame of the descent, derived from the
// atmospheric state by the renderer (see Renderer::render). The camera basis +
// the "down" (gravity) direction let the shader sample a WORLD-ANCHORED cloud
// field along each pixel's view ray, so the murk rotates as you look around and
// streams past as you sink — instead of being a static screen-space texture.
struct GasDiveParams {
    vec3  fogColor{0,0,0};   // sunlit murk colour (already dimmed for depth)
    vec3  glowColor{0,0,0};  // blackbody colour of the surrounding heat
    vec3  camRight{1,0,0};   // world-space camera basis (view ray reconstruction)
    vec3  camUp{0,1,0};
    vec3  camFwd{0,0,-1};
    vec3  downDir{0,-1,0};   // world direction toward the planet centre (gravity)
    vec3  windDir{1,0,0};    // world-space zonal-wind direction (clouds blow along it)
    vec3  camPos{0,0,0};     // camera position relative to the planet centre (m) —
                             // the clouds are sampled in this PLANET-FIXED frame, so
                             // they parallax correctly as you fly (not a skybox)
    float glow     = 0.0f;   // thermal glow strength (rises deep & hot)
    float opacity  = 0.0f;   // overall veil alpha (rises with density/depth)
    float lightning= 0.0f;   // storm-lightning amplitude (cloud decks only)
    float cloudiness=0.0f;   // 0 = clear haze, 1 = puffy billowing cloud decks
    float windSpeed= 0.0f;   // local zonal wind speed (m/s) — drives cloud & rain drift
    float precip   = 0.0f;   // wind-blown precipitation amount (rain / diamond rain)
    float diamond  = 0.0f;   // 0 = dull rain streaks, 1 = bright twinkling diamonds
    float tanHalf  = 0.5f;   // tan(fovY/2), for the view-ray fan
    float aspect   = 1.7778f;// screen aspect
};

class GasDiveRenderer {
public:
    bool init();
    void render(const RenderContext& ctx, const GasDiveParams& p);
    void destroy();

private:
    Program prog_;
    GLuint  vao_ = 0, vbo_ = 0;
    float   windPhase_ = 0.0f;   // accumulated wind drift (m): integral of windSpeed dt
    float   lastTime_  = -1.0f;  // previous ctx.time, to integrate the phase
};

} // namespace se
