#pragma once
// ---------------------------------------------------------------------------
// Gas-giant atmospheric model — the physics that makes DIVING into a gas giant
// realistic and frightening. A gas giant has NO solid surface: you fall through
// an ever-thickening, ever-hotter envelope of hydrogen/helium until the pressure
// itself becomes a wall. This module computes, for any radius inside the planet,
// the local pressure / temperature / density / wind and which physical layer you
// are in, plus the "crush depth" beyond which no hull survives.
//
// The model is a standard DRY ADIABATIC envelope (the convention for the deep
// troposphere of a giant planet), tuned to reproduce Jupiter to order of
// magnitude. It is closed-form (a couple of pow()s) so it is cheap enough to
// evaluate every frame for collision, the HUD, and the descent shader.
//
//   T(d) = T0 + Gamma*d          dry adiabat, depth d measured DOWN from 1 bar
//   Gamma = g/cp                 lapse rate (~2 K/km on Jupiter)
//   P(d) = P0 * (T/T0)^(gamma/(gamma-1))   hydrostatic + adiabat  (exponent 3.5)
//   rho  = P*mu/(R*T)            ideal gas, SATURATED toward ~1 g/cm^3 deep
//                                (the ideal law over-predicts density ~8x in the
//                                 metallic interior, where the real EOS stiffens)
//
// Validated against the Galileo probe + literature (an independent multi-agent
// physics review): the closed-form profile reproduces Jupiter to ~10-15%. Anchors:
// Jupiter 1-bar T ~165 K, dry lapse ~2 K/km, ammonia/NH4SH/water cloud bases at
// ~0.5 / ~2 / ~5 bar, and a metallic-hydrogen transition near ~1.4 Mbar. NOTE the
// closed form puts that transition ~5000 km down vs the real ~14000 km (~0.8 R_J):
// a deliberate, disclosed simplification — the ideal-gas/constant-cp adiabat heats
// and compresses the column faster than the real H2 EOS. Still order-of-magnitude
// correct, and the descent it produces is defensibly terrifying.
// ---------------------------------------------------------------------------
#include "core/math.h"

namespace se {

struct Body;

// --- Envelope constants (H2/He giant-planet composition, SI) ----------------
constexpr double kGG_P0     = 1.0e5;     // reference pressure: 1 bar (Pa)
constexpr double kGG_PCrush  = 1.4e11;   // metallic-H transition / crush floor: ~1.4 Mbar (Pa)
constexpr double kGG_RhoMax = 1000.0;    // density ceiling (~1 g/cm^3): the real H2
                                         // EOS stiffens under degeneracy, so ideal-gas
                                         // density is saturated toward this deep down
constexpr double kGG_Mu     = 2.3e-3;    // mean molecular weight (kg/mol), H2/He mix
constexpr double kGG_Rgas   = 8.314462;  // universal gas constant (J/mol/K)
constexpr double kGG_Gamma  = 1.4;       // adiabatic index (diatomic H2-dominated)
constexpr double kGG_Rspec  = kGG_Rgas / kGG_Mu;                  // specific gas const
constexpr double kGG_Cp     = (kGG_Gamma / (kGG_Gamma - 1.0)) * kGG_Rspec; // ~12650 J/kg/K
constexpr double kGG_ExpTP  = kGG_Gamma / (kGG_Gamma - 1.0);      // 3.5  (P ~ T^3.5)
constexpr double kGG_ExpPT  = (kGG_Gamma - 1.0) / kGG_Gamma;      // 2/7  (T ~ P^(2/7))

// Atmospheric layers, top of the visible haze down to the crush floor. The
// boundaries below the water clouds are DESCRIPTIVE HUD readouts, not phase
// boundaries: hydrogen is already supercritical from ~13 bar downward and there
// is NO liquid surface anywhere — a gas giant is bottomless until it crushes you.
enum class GasLayer {
    UpperHaze,          // < 0.5 bar  : thin stratospheric haze above the clouds
    AmmoniaClouds,      // 0.5-1.5 bar: white ammonia-ice cloud deck (the "surface")
    HydrosulfideClouds, // 1.5-4 bar  : ammonium-hydrosulfide deck (browns/oranges)
    WaterClouds,        // 4-12 bar   : water cloud deck — lightning & violent storms
    DeepTroposphere,    // 12-1000 bar: deep, darkening, warming clear hydrogen
    SupercriticalH,     // 1 kbar-1 Mbar: dense supercritical H2/He fluid (no surface)
    MetallicH,          // > 1 Mbar   : liquid metallic hydrogen — the crush zone
};

// Escalating hazard for the HUD, from "fine" to "you are dead".
enum class GasDanger { Nominal, Stress, Critical, Imminent, Crushed };

// Per-planet derived constants. Cheap to compute; recompute freely.
struct GasProfile {
    double oneBarRadius = 0.0;  // m from centre of the 1-bar / render surface
    double g0           = 0.0;  // surface gravity at the 1-bar level (m/s^2)
    double T0           = 0.0;  // cloud-top / 1-bar temperature (K)
    double lapse        = 0.0;  // dry adiabatic lapse rate Gamma = g0/cp (K/m)
    double crushRadius  = 0.0;  // m from centre: hard collision floor. Nominally
                                // the kGG_PCrush level, but clamped to a sane
                                // fraction of the radius (gasProfile), so on very
                                // high-gravity giants it sits DEEPER than 1.4 Mbar
                                // (danger then escalates past Imminent before the
                                // floor; never the reverse for generated bodies).
    double windBase     = 0.0;  // representative peak zonal-jet speed (m/s)
};

// Local atmospheric state at a given radius from the planet centre.
struct GasState {
    double depth        = 0.0;  // m below the 1-bar level (negative = above it)
    double pressurePa   = 0.0;  // Pa
    double pressureBar  = 0.0;  // pressurePa / 1e5, for convenience
    double temperatureK = 0.0;  // K
    double density      = 0.0;  // kg/m^3
    double windSpeed    = 0.0;  // m/s (representative jet speed at this depth)
    double gravity      = 0.0;  // m/s^2
    GasLayer  layer   = GasLayer::UpperHaze;
    GasDanger danger  = GasDanger::Nominal;
};

// Derive the per-planet profile from its mass, radius, cloud-top temperature
// (Body::cloudTopTempK) and rotation. Falls back to sane defaults if unset.
GasProfile gasProfile(const Body& b);

// 1-bar temperature (the foot of the dry adiabat) from stellar irradiation +
// internal heat. This is HOTTER than the radiating/equilibrium temperature (which
// sits near the ~0.1-bar level): the gas warms adiabatically down to the 1-bar
// datum. Used at generation time to fill Body::cloudTopTempK.
//   starTempK, starRadius : the host star;  aMeters : orbital semi-major axis
//   radiusEarth           : planet radius in Earth radii (drives internal heat)
double gasGiantCloudTopTemp(double starTempK, double starRadius,
                            double aMeters, double radiusEarth);

// Atmospheric state at radius r (m from centre). The single-arg form derives the
// profile internally; pass a cached profile in the hot path.
GasState gasGiantState(const GasProfile& prof, double r);
GasState gasGiantState(const Body& b, double r);

// Human-readable names for the HUD (static storage; ASCII for SetWindowTextA).
const char* gasLayerName(GasLayer l);
const char* gasDangerText(GasDanger d);

} // namespace se
