#include "universe/gasgiant.h"
#include "universe/system.h"
#include "universe/astro.h"
#include <cmath>
#include <algorithm>

namespace se {

double gasGiantCloudTopTemp(double starTempK, double starRadius,
                            double aMeters, double radiusEarth){
    // Equilibrium (radiating) temperature of a fast-rotating body: balance absorbed
    // sunlight against thermal re-radiation over the whole sphere.
    //   Teq = Tstar * sqrt(R*/2a) * (1-A)^(1/4),  bond albedo A ~ 0.4 (cloudy giant).
    double Teq = 50.0;
    if(starTempK > 0.0 && starRadius > 0.0 && aMeters > 0.0)
        Teq = starTempK * std::sqrt(starRadius / (2.0 * aMeters)) * std::pow(0.6, 0.25);
    // Giant planets also glow from leftover formation heat / contraction; bigger,
    // more massive worlds run hotter (Jupiter ~99 K, Saturn ~77 K, Neptune ~52 K).
    // Combine insolation and internal flux in quadrature (T^4 ~ flux).
    double Tint = clampd(45.0 + 9.0 * (radiusEarth - 4.0), 45.0, 130.0);
    double Teff = std::pow(Teq*Teq*Teq*Teq + Tint*Tint*Tint*Tint, 0.25);
    // Teff is the temperature near the ~0.1-bar radiating level. The DRY-ADIABAT
    // FOOT we want sits a decade of pressure deeper (the 1-bar datum), so warm it
    // by ~one sub-adiabatic decade. Calibrated so a Jupiter analog lands ~165-175 K.
    double T0 = Teff * 1.35;
    return clampd(T0, 55.0, 450.0);
}

GasProfile gasProfile(const Body& b){
    GasProfile p;
    p.oneBarRadius = b.radius;
    p.g0    = (b.radius > 0.0) ? G * b.mass / (b.radius * b.radius) : 24.8;
    p.T0    = (b.cloudTopTempK > 1.0) ? b.cloudTopTempK : 150.0;
    p.lapse = (kGG_Cp > 0.0) ? p.g0 / kGG_Cp : 2.0e-3;

    // Crush depth: invert the adiabat for the depth at which P reaches kGG_PCrush.
    //   P/P0 = (T/T0)^3.5  and  T = T0 + lapse*d
    //   => d_crush = (T0/lapse) * ((P_crush/P0)^(2/7) - 1)
    double ratio  = std::pow(kGG_PCrush / kGG_P0, kGG_ExpPT);   // ~63x temperature rise
    double dCrush = (p.lapse > 0.0) ? (p.T0 / p.lapse) * (ratio - 1.0) : b.radius * 0.2;
    // Keep the descent shaft deep but bounded (procedural planets vary a lot).
    dCrush = clampd(dCrush, b.radius * 0.04, b.radius * 0.6);
    p.crushRadius = b.radius - dCrush;

    // Representative peak zonal-jet speed. Scale with equatorial rotation speed
    // (faster spinners drive stronger banded jets), clamped to a realistic band.
    double vrot = (b.rotationPeriod > 0.0) ? (TAU * b.radius / b.rotationPeriod) : 0.0;
    p.windBase = clampd(0.012 * vrot + 55.0, 80.0, 650.0);
    return p;
}

static GasLayer classifyLayer(double bar){
    if(bar < 0.5)        return GasLayer::UpperHaze;
    if(bar < 1.5)        return GasLayer::AmmoniaClouds;       // NH3 ice, base ~0.8 bar
    if(bar < 4.0)        return GasLayer::HydrosulfideClouds;  // NH4SH, base ~2.5 bar
    if(bar < 12.0)       return GasLayer::WaterClouds;         // water, base ~5-7 bar
    if(bar < 1.0e3)      return GasLayer::DeepTroposphere;
    if(bar < 1.0e6)      return GasLayer::SupercriticalH;
    return GasLayer::MetallicH;
}

GasState gasGiantState(const GasProfile& p, double r){
    GasState s;
    s.gravity = p.g0;
    s.depth   = p.oneBarRadius - r;                  // + going down, - above clouds
    double T  = p.T0 + p.lapse * s.depth;            // dry adiabat
    if(T < 30.0) T = 30.0;                            // cold upper-haze floor
    s.temperatureK = T;

    double tr = (p.T0 > 0.0) ? (T / p.T0) : 1.0;
    if(tr < 1.0e-3) tr = 1.0e-3;
    s.pressurePa  = kGG_P0 * std::pow(tr, kGG_ExpTP);  // P = P0 (T/T0)^3.5
    s.pressureBar = s.pressurePa / 1.0e5;
    // Ideal-gas density, then saturated toward ~1 g/cm^3: the ideal law over-
    // predicts density ~8x in the kbar-Mbar interior, where the real (degenerate,
    // non-ideal) H2 EOS stiffens. tanh keeps it exact while dilute, capped while dense.
    double rhoIdeal = s.pressurePa * kGG_Mu / (kGG_Rgas * T);
    s.density = kGG_RhoMax * std::tanh(rhoIdeal / kGG_RhoMax);

    s.layer = classifyLayer(s.pressureBar);

    // Zonal winds are strongest through the cloud decks and upper troposphere,
    // tapering into the deep, dense, supercritical interior.
    double windFade = std::exp(-std::max(0.0, s.pressureBar - 1.0) / 600.0);
    s.windSpeed = p.windBase * (0.25 + 0.75 * windFade);

    // Hazard escalates with BOTH crushing pressure and searing heat — whichever
    // is worse. The crush floor is the point of no return.
    GasDanger byP = GasDanger::Nominal;
    if(r <= p.crushRadius)        byP = GasDanger::Crushed;
    else if(s.pressureBar > 1.0e5) byP = GasDanger::Imminent;   // > ~0.1 Mbar
    else if(s.pressureBar > 1.0e3) byP = GasDanger::Critical;   // > 1 kbar
    else if(s.pressureBar > 50.0)  byP = GasDanger::Stress;     // below the water deck
    GasDanger byT = GasDanger::Nominal;
    if(T > 6000.0)      byT = GasDanger::Imminent;   // hotter than the Sun's surface
    else if(T > 2000.0) byT = GasDanger::Critical;   // rock/metal would melt
    else if(T > 600.0)  byT = GasDanger::Stress;
    s.danger = (GasDanger)std::max((int)byP, (int)byT);
    return s;
}

GasState gasGiantState(const Body& b, double r){ return gasGiantState(gasProfile(b), r); }

const char* gasLayerName(GasLayer l){
    switch(l){
        case GasLayer::UpperHaze:          return "upper haze";
        case GasLayer::AmmoniaClouds:      return "ammonia-ice clouds";
        case GasLayer::HydrosulfideClouds: return "hydrosulfide clouds";
        case GasLayer::WaterClouds:        return "water-cloud storm deck";
        case GasLayer::DeepTroposphere:    return "deep clear hydrogen";
        case GasLayer::SupercriticalH:     return "supercritical H2/He fluid";
        case GasLayer::MetallicH:          return "liquid metallic hydrogen";
    }
    return "?";
}

// Describes the ENVIRONMENT's lethality (the camera is a massless observer with
// no hull). The crush floor is simply impassable. These zones are also the natural
// hooks for hull damage once a piloted ship mode exists.
const char* gasDangerText(GasDanger d){
    switch(d){
        case GasDanger::Nominal:  return "stable";
        case GasDanger::Stress:   return "PRESSURE RISING";
        case GasDanger::Critical: return "** CRUSHING PRESSURE - a ship would buckle **";
        case GasDanger::Imminent: return "!! LETHAL CRUSHING DEPTH !!";
        case GasDanger::Crushed:  return "### CRUSH DEPTH - CANNOT DESCEND FURTHER ###";
    }
    return "";
}

} // namespace se
