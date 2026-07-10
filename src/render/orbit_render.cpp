#include "render/orbit_render.h"
#include "gfx/glsl_common.h"

namespace se {

static const char* kVS = SE_GLSL_VERSION SE_GLSL_LOGDEPTH R"(
layout(location=0) in vec3 a_pos;       // unit circle (cos, 0, sin)
uniform mat4  u_viewProj;
uniform vec3  u_focusRel;                // parent focus relative to camera
uniform vec3  u_P;                       // perifocal basis (toward periapsis)
uniform vec3  u_Q;                       // perifocal basis (in-plane, +90 deg)
uniform float u_a;                       // semi-major axis
uniform float u_b;                       // semi-minor axis
uniform float u_e;                       // eccentricity
uniform float u_logDepthFC;
void main(){
    float xp = u_a * a_pos.x - u_a * u_e; // ellipse with focus at origin
    float yp = u_b * a_pos.z;
    vec3 worldRel = u_P * xp + u_Q * yp + u_focusRel;
    vec4 clip = u_viewProj * vec4(worldRel, 1.0);
    se_applyLogDepth(clip, u_logDepthFC);
    gl_Position = clip;
}
)";

static const char* kFS = SE_GLSL_VERSION R"(
uniform vec3 u_color;
out vec4 frag;
void main(){ frag = vec4(u_color, 0.45); }
)";

bool OrbitRenderer::init(){
    if(!prog_.build(kVS, kFS)) return false;
    // Chord sagitta is a*(1-cos(pi/N)): at 256 segments a 1 AU orbit's drawn
    // line passes ~11,000 km (≈ 2 Earth radii) from the planet it belongs to.
    // 1024 brings that under 700 km; line rendering cost is negligible.
    circle_ = makeCircleLine(1024);
    return true;
}

void OrbitRenderer::render(const RenderContext& ctx, const Orbit& orbit, const vec3& focusRel, const vec3& color){
    dvec3 P, Q;
    orbit.perifocalBasis(P, Q);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    prog_.use();
    prog_.set("u_viewProj", ctx.viewProj);
    prog_.set("u_focusRel", focusRel);
    prog_.set("u_P", vec3{(float)P.x, (float)P.y, (float)P.z});
    prog_.set("u_Q", vec3{(float)Q.x, (float)Q.y, (float)Q.z});
    prog_.set("u_a", (float)orbit.a);
    prog_.set("u_b", (float)orbit.semiMinor());
    prog_.set("u_e", (float)orbit.e);
    prog_.set("u_logDepthFC", ctx.logDepthFC);
    prog_.set("u_color", color);
    circle_.draw();

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void OrbitRenderer::destroy(){
    prog_.destroy();
    circle_.destroy();
}

} // namespace se
