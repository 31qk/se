#include "universe/orbit.h"
#include <cmath>

namespace se {

double Orbit::meanMotion(double mu) const {
    if(a <= 0.0 || mu <= 0.0) return 0.0;
    return std::sqrt(mu / (a * a * a));
}

double Orbit::period(double mu) const {
    double n = meanMotion(mu);
    return n > 0.0 ? (TAU / n) : 0.0;
}

double Orbit::solveEccentricAnomaly(double M, double e){
    // Normalise M to [-pi, pi] for fast convergence.
    M = std::fmod(M, TAU);
    if(M >  PI) M -= TAU;
    if(M < -PI) M += TAU;

    // Initial guess: E=M converges for modest e, but for e >= 0.8 Newton needs
    // a guess on M's side of the origin — a fixed E=+PI diverges to a wrong
    // (non-principal) root for negative M near -PI.
    double E = (e < 0.8) ? M : (M >= 0.0 ? PI : -PI);
    for(int i = 0; i < 30; i++){            // Newton-Raphson
        double f  = E - e * std::sin(E) - M;
        double fp = 1.0 - e * std::cos(E);
        double d  = f / fp;
        E -= d;
        if(std::fabs(d) < 1e-12) break;
    }
    return E;
}

dvec3 Orbit::positionAt(double t, double mu) const {
    double n = meanMotion(mu);
    double M = meanAnomaly0 + n * t;
    double E = solveEccentricAnomaly(M, e);

    // Position in the orbital plane (periapsis along +x).
    double cosE = std::cos(E), sinE = std::sin(E);
    double xp = a * (cosE - e);
    double yp = a * std::sqrt(std::max(0.0, 1.0 - e * e)) * sinE;

    // Rotate by argument of periapsis (omega), inclination (i), node (Omega).
    double co = std::cos(argPeriapsis), so = std::sin(argPeriapsis);
    double ci = std::cos(inclination),  si = std::sin(inclination);
    double cO = std::cos(lonAscNode),   sO = std::sin(lonAscNode);

    // Standard 3-1-3 rotation from perifocal to reference frame (y is "up").
    double x = (co * cO - so * sO * ci) * xp + (-so * cO - co * sO * ci) * yp;
    double z = (co * sO + so * cO * ci) * xp + (-so * sO + co * cO * ci) * yp;
    double y = (so * si) * xp + (co * si) * yp;

    return dvec3{ x, y, z };
}

double Orbit::semiMinor() const {
    return a * std::sqrt(std::max(0.0, 1.0 - e * e));
}

void Orbit::perifocalBasis(dvec3& P, dvec3& Q) const {
    double co = std::cos(argPeriapsis), so = std::sin(argPeriapsis);
    double ci = std::cos(inclination),  si = std::sin(inclination);
    double cO = std::cos(lonAscNode),   sO = std::sin(lonAscNode);
    P = dvec3{ co*cO - so*sO*ci,  so*si,  co*sO + so*cO*ci };
    Q = dvec3{ -so*cO - co*sO*ci, co*si, -so*sO + co*cO*ci };
}

} // namespace se
