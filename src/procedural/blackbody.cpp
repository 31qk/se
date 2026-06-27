#include "procedural/blackbody.h"
#include <cmath>
#include <algorithm>

namespace se {

// Tanner Helland's approximation of the Planckian locus in sRGB, remapped to
// linear-ish [0,1]. Good enough for star colours across 1000K..40000K.
vec3 blackbodyRGB(double tempK){
    double t = clampd(tempK, 1000.0, 40000.0) / 100.0;
    double r, g, b;

    if(t <= 66.0){
        r = 255.0;
        g = 99.4708025861 * std::log(t) - 161.1195681661;
    } else {
        r = 329.698727446 * std::pow(t - 60.0, -0.1332047592);
        g = 288.1221695283 * std::pow(t - 60.0, -0.0755148492);
    }
    if(t >= 66.0)      b = 255.0;
    else if(t <= 19.0) b = 0.0;
    else               b = 138.5177312231 * std::log(t - 10.0) - 305.0447927307;

    auto norm = [](double c){ return clampf((float)(c / 255.0), 0.0f, 1.0f); };
    return { norm(r), norm(g), norm(b) };
}

vec3 starTint(double tempK){
    vec3 c = blackbodyRGB(tempK);
    // Lift toward white so the hot core of a star still reads as white, but keep
    // enough of the Planckian hue that red dwarfs look amber and blue giants look
    // blue (a heavier lift washed the whole galaxy to grey-white).
    float k = 0.20f;
    return { c.x * (1 - k) + k, c.y * (1 - k) + k, c.z * (1 - k) + k };
}

} // namespace se
