#pragma once
// Approximate blackbody (Planckian) colour for a given temperature in Kelvin,
// used to colour stars realistically (red dwarfs ~3000K through blue giants
// ~30000K). Returns linear RGB roughly normalised so the brightest channel ~1.
#include "core/math.h"

namespace se {

vec3 blackbodyRGB(double tempK);

// Map a spectral-ish temperature to a star tint that keeps some brightness in
// all channels (so stars read as white-hot with a colour cast, not saturated).
vec3 starTint(double tempK);

} // namespace se
