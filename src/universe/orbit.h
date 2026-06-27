#pragma once
// Keplerian orbital mechanics. An Orbit describes a body's path around its
// parent's focus; positionAt(t) returns the offset from that focus at time t.
#include "core/math.h"

namespace se {

struct Orbit {
    double a            = 0.0;   // semi-major axis (m)
    double e            = 0.0;   // eccentricity [0,1)
    double inclination  = 0.0;   // rad
    double lonAscNode   = 0.0;   // longitude of ascending node, Omega (rad)
    double argPeriapsis = 0.0;   // argument of periapsis, omega (rad)
    double meanAnomaly0 = 0.0;   // mean anomaly at epoch t=0 (rad)

    // Mean motion (rad/s) for a parent of gravitational parameter mu = G*M.
    double meanMotion(double mu) const;
    // Orbital period (s).
    double period(double mu) const;
    // Position relative to the parent focus at time t (s), given mu.
    dvec3 positionAt(double t, double mu) const;

    // Solve Kepler's equation M = E - e*sin(E) for eccentric anomaly E.
    static double solveEccentricAnomaly(double M, double e);

    // Perifocal->world basis vectors P (toward periapsis) and Q (in-plane,
    // 90 deg ahead). A point is world = P*xp + Q*yp, matching positionAt. Used
    // to draw the orbit ellipse: xp = a*cos(t) - a*e, yp = b*sin(t).
    void perifocalBasis(dvec3& P, dvec3& Q) const;
    double semiMinor() const;   // b = a*sqrt(1-e^2)
};

} // namespace se
