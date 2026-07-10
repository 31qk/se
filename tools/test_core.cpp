// Headless correctness tests for the precision/simulation core. No GPU needed.
// See README.md for the build command (compiles the CPU-only modules + this TU).
#include "core/math.h"
#include "scene/scenegraph.h"
#include "universe/orbit.h"
#include "universe/system.h"
#include "universe/gasgiant.h"
#include "universe/galaxy.h"
#include "universe/star_octree.h"
#include "universe/universe.h"
#include "universe/astro.h"
#include "procedural/noise.h"
#include "procedural/blackbody.h"
#include "procedural/rng.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <algorithm>

using namespace se;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* msg){
    if(ok){ g_pass++; }
    else  { g_fail++; std::printf("  FAIL: %s\n", msg); }
}
static void approx(double a, double b, double tol, const char* msg){
    bool ok = std::fabs(a-b) <= tol;
    if(!ok) std::printf("  FAIL-DETAIL: got %.17g, want %.17g (tol %.3g)\n", a, b, tol);
    check(ok, msg);
}

// --- The headline test: meter precision next to a body 27 ly from origin ----
static void testPrecision(){
    std::printf("[precision] hierarchical floating origin\n");
    SceneGraph g;
    // System far out in the galaxy.
    Node* sys    = g.createNode("sys",    g.root(), dvec3{2.6e20, 0.0, 1.0e20});
    Node* star   = g.createNode("star",   sys,      dvec3{0,0,0});
    Node* planet = g.createNode("planet", star,     dvec3{1.5e11, 0, 0});       // 1 AU
    // Two points 1 meter apart on the planet surface (planet radius ~6.371e6 m).
    Node* a = g.createNode("a", planet, dvec3{6.371e6,       0, 0});
    Node* b = g.createNode("b", planet, dvec3{6.371e6 + 1.0, 0, 0});

    dvec3 rel = SceneGraph::relativePosition(a, b);
    approx(rel.x, 1.0, 1e-6, "LCA relative keeps 1 m precision at galactic distance");
    approx(rel.y, 0.0, 1e-6, "LCA relative y == 0");

    // Naive absolute subtraction loses the meter (demonstrates why we need this).
    dvec3 naive = b->worldFromRoot() - a->worldFromRoot();
    double naiveErr = std::fabs(naive.x - 1.0);
    check(naiveErr > 1e-3, "naive absolute subtraction DOES lose precision (as expected)");
    std::printf("    naive error at this distance: %.4g m\n", naiveErr);

    // Ancestor relationship: planet relative to moon-less child.
    dvec3 pa = SceneGraph::relativePosition(planet, a);
    approx(pa.x, 6.371e6, 1e-3, "planet->a offset correct");
    dvec3 ap = SceneGraph::relativePosition(a, planet);
    approx(ap.x, -6.371e6, 1e-3, "a->planet offset is negated");
    // Self relative is zero.
    dvec3 zero = SceneGraph::relativePosition(a, a);
    approx(length(zero), 0.0, 0.0, "self relative is zero");
}

static void testKepler(){
    std::printf("[orbit] Kepler solver and geometry\n");
    // Round-trip eccentric anomaly — STRICT comparison of mean anomalies.
    // (A sin(M2)==sin(M) check is blind to the solver converging on a wrong,
    // non-principal root, which is exactly what happened for e>=0.8 with
    // negative M before the sign-aware initial guess.)
    {
        bool ok = true; double worst = 0.0;
        for(double e : {0.0, 0.1, 0.5, 0.8, 0.9, 0.95, 0.99}){
            for(double M = -3.1; M <= 3.1; M += 0.0137){
                double E  = Orbit::solveEccentricAnomaly(M, e);
                double M2 = E - e*std::sin(E);
                double d  = std::fmod(M2 - M, TAU);
                if(d >  PI) d -= TAU;
                if(d < -PI) d += TAU;
                worst = std::max(worst, std::fabs(d));
                if(std::fabs(d) > 1e-9) ok = false;
            }
        }
        if(!ok) std::printf("  FAIL-DETAIL: worst |M2-M| = %.3g\n", worst);
        check(ok, "Kepler round-trip is exact up to e=0.99, including M<0");
    }
    // Earth-like orbit around the Sun: period ~1 year, r in [a(1-e), a(1+e)].
    Orbit o; o.a = AU; o.e = 0.2;
    double mu = G * SOLAR_MASS;
    approx(o.period(mu), SECONDS_PER_YEAR, SECONDS_PER_YEAR*0.02, "1 AU period ~ 1 year");
    double rPeri = length(o.positionAt(0.0, mu));            // M0=0 -> periapsis
    approx(rPeri, o.a*(1.0-o.e), o.a*1e-6, "periapsis radius = a(1-e)");
    double rApo = length(o.positionAt(o.period(mu)*0.5, mu)); // half period -> apoapsis
    approx(rApo, o.a*(1.0+o.e), o.a*1e-3, "apoapsis radius = a(1+e)");
    // Returns to start after one period.
    dvec3 p0 = o.positionAt(0.0, mu);
    dvec3 pT = o.positionAt(o.period(mu), mu);
    approx(length(pT - p0), 0.0, o.a*1e-4, "orbit closes after one period");

    // Oriented orbit (nonzero i / Omega / omega): the perifocal basis is
    // orthonormal, the position stays in the plane it spans, and the radius
    // matches the conic r = a(1 - e cosE).
    Orbit oi;
    oi.a = 2.3 * AU; oi.e = 0.31;
    oi.inclination = 0.61; oi.lonAscNode = 1.9;
    oi.argPeriapsis = 0.75; oi.meanAnomaly0 = 0.4;
    dvec3 P, Q;
    oi.perifocalBasis(P, Q);
    approx(length(P), 1.0, 1e-12, "perifocal P is unit length");
    approx(length(Q), 1.0, 1e-12, "perifocal Q is unit length");
    approx(dot(P, Q), 0.0, 1e-12, "perifocal basis is orthogonal");
    dvec3 nrm = cross(P, Q);
    double Ti = oi.period(mu);
    for(double f : {0.0, 0.21, 0.5, 0.83}){
        dvec3 pos = oi.positionAt(f * Ti, mu);
        approx(dot(pos, nrm), 0.0, oi.a * 1e-9, "oriented orbit stays in its plane");
        double M = oi.meanAnomaly0 + oi.meanMotion(mu) * f * Ti;
        double E = Orbit::solveEccentricAnomaly(M, oi.e);
        approx(length(pos), oi.a * (1.0 - oi.e * std::cos(E)), oi.a * 1e-9,
               "radius matches a(1 - e cosE)");
    }
}

static void testNoise(){
    std::printf("[noise] determinism and range\n");
    Noise n1(42), n2(42), n3(7);
    bool same = true, diff = false; double mn=1e9, mx=-1e9;
    for(int i=0;i<2000;i++){
        double x=i*0.137, y=i*0.071, z=i*0.213;
        double a=n1.perlin(x,y,z), b=n2.perlin(x,y,z), c=n3.perlin(x,y,z);
        if(a!=b) same=false;
        if(std::fabs(a-c)>1e-9) diff=true;
        mn=std::min(mn,a); mx=std::max(mx,a);
    }
    check(same, "same seed -> identical noise");
    check(diff, "different seed -> different noise");
    check(mn>=-1.001 && mx<=1.001, "perlin within [-1,1]");
    double f = n1.fbm(0.3,0.6,0.9,6);
    check(f>=-1.001 && f<=1.001, "fbm within range");
    // Lattice wrap: the permutation repeats every 256 units, so shifting by
    // multiples of 256 is exact — and huge coordinates are well-defined
    // (regression: a bare (int)floor(x) was UB past 2^31).
    approx(n1.perlin(1.25, 2.5, 3.75),
           n1.perlin(1.25 + 256.0, 2.5 - 512.0, 3.75 + 1024.0), 0.0,
           "perlin lattice wraps every 256 units exactly");
    double far = n1.perlin(1.0e13 + 0.37, -2.0e12 + 0.11, 5.0e14 + 0.93);
    check(std::isfinite(far) && far >= -1.001 && far <= 1.001,
          "perlin is finite and in range at planet-scale coordinates");
    bool ridgedOk = true;
    for(int i=0;i<500;i++){
        double v = n1.ridged(i*0.19, i*0.13, i*0.29, 5);
        if(!(v >= -0.001 && v <= 1.001)) ridgedOk = false;
    }
    check(ridgedOk, "ridged stays within [0,1]");
}

static void testBlackbody(){
    std::printf("[blackbody] colour temperature trend\n");
    vec3 cool = blackbodyRGB(3000), hot = blackbodyRGB(20000);
    check(cool.x > cool.z, "3000K is reddish (R>B)");
    check(hot.z >= hot.x*0.9, "20000K is bluish (B>=~R)");
    vec3 sun = blackbodyRGB(5772);
    check(sun.x >= sun.y && sun.y >= sun.z && sun.z > 0.85,
          "5772K is near-white with a slight warm slope");
}

static void testQuat(){
    std::printf("[math] quaternion rotation\n");
    quat id{0,0,0,1};
    dvec3 f = id.rotate(dvec3{0,0,-1});
    approx(f.z, -1.0, 1e-12, "identity keeps forward");
    quat yaw = quat::fromAxisAngle(dvec3{0,1,0}, PI/2);
    dvec3 r = yaw.rotate(dvec3{0,0,-1});       // forward yawed +90 about Y
    approx(r.x, -1.0, 1e-9, "yaw 90 maps -Z to -X");
    approx(r.z, 0.0, 1e-9, "yaw 90 zeroes Z");
    quat q = quat::fromAxisAngle(dvec3{0.3,0.5,0.2}, 1.1);
    quat back = (q * q.conjugate()).normalized();
    approx(back.w, 1.0, 1e-9, "q * conj(q) = identity");

    // Composition order: rotating by (q1*q2) must equal rotating by q2 THEN q1
    // (this pins the multiplication convention; the conj-identity above is
    // algebraically blind to handedness/sign mistakes).
    Rng qr(77);
    bool comp = true, mrot = true;
    for(int i = 0; i < 25; i++){
        dvec3 ax1{qr.range(-1,1), qr.range(-1,1), qr.range(-1,1)};
        dvec3 ax2{qr.range(-1,1), qr.range(-1,1), qr.range(-1,1)};
        if(length(ax1) < 1e-3) ax1 = dvec3{1,0,0};
        if(length(ax2) < 1e-3) ax2 = dvec3{0,1,0};
        quat q1 = quat::fromAxisAngle(ax1, qr.range(-3,3));
        quat q2 = quat::fromAxisAngle(ax2, qr.range(-3,3));
        dvec3 v{qr.range(-2,2), qr.range(-2,2), qr.range(-2,2)};
        if(length((q1*q2).rotate(v) - q1.rotate(q2.rotate(v))) > 1e-9) comp = false;
        // mat4_fromQuat must agree with quat::rotate (f32 matrix tolerance).
        mat4 m = mat4_fromQuat(q1);
        dvec3 mv{ (double)m.m[0]*v.x + (double)m.m[4]*v.y + (double)m.m[8]*v.z,
                  (double)m.m[1]*v.x + (double)m.m[5]*v.y + (double)m.m[9]*v.z,
                  (double)m.m[2]*v.x + (double)m.m[6]*v.y + (double)m.m[10]*v.z };
        if(length(mv - q1.rotate(v)) > 1e-5) mrot = false;
    }
    check(comp, "quat composition: (q1*q2).rotate == q1.rotate(q2.rotate)");
    check(mrot, "mat4_fromQuat agrees with quat::rotate");
}

static void testDeterminism(){
    std::printf("[universe] generation determinism\n");
    SceneGraph g1, g2;
    Node* s1 = g1.createNode("s", g1.root(), dvec3{0,0,0});
    Node* s2 = g2.createNode("s", g2.root(), dvec3{0,0,0});
    System a, b;
    a.generate(0xABCDEF, g1, s1);
    b.generate(0xABCDEF, g2, s2);
    check(a.bodies().size() == b.bodies().size(), "same seed -> same body count");
    bool match = a.bodies().size() == b.bodies().size();
    if(match){
        for(size_t i=0;i<a.bodies().size();i++){
            if(std::fabs(a.bodies()[i]->radius - b.bodies()[i]->radius) > 1e-3) match=false;
        }
    }
    check(match, "same seed -> identical radii");

    Galaxy gg1, gg2;
    gg1.generate(123, GalaxyType::Spiral, quat{0,0,0,1}, 1000, 1e20);
    gg2.generate(123, GalaxyType::Spiral, quat{0,0,0,1}, 1000, 1e20);
    bool gmatch = gg1.stars().size()==gg2.stars().size();
    if(gmatch && !gg1.stars().empty())
        gmatch = (gg1.stars()[500].pos.x == gg2.stars()[500].pos.x);
    check(gmatch, "galaxy generation deterministic");
}

// The gas-giant descent model should reproduce a Jupiter analog to order of
// magnitude (validated independently against the Galileo probe + literature).
static void testGasGiant(){
    std::printf("[gasgiant] atmospheric descent physics\n");

    // A Jupiter analog: R ~ 11 Earth radii, g0 ~ 24.8 m/s^2, ~10 h rotation,
    // Sun-like star at 5.2 AU.
    Body jup;
    jup.isGasGiant    = true;
    jup.radius        = 11.0 * EARTH_RADIUS;                 // ~7.0e7 m
    jup.mass          = 24.8 * jup.radius * jup.radius / G;  // pick M so g0 ~ 24.8
    jup.rotationPeriod= 10.0 * 3600.0;
    jup.cloudTopTempK = gasGiantCloudTopTemp(5772.0, SOLAR_RADIUS, 5.2 * AU, 11.0);

    // 1-bar temperature lands in the Jupiter range (165-175 K), warmer than the
    // ~125 K effective temperature (it is the dry-adiabat foot, a decade deeper).
    check(jup.cloudTopTempK > 150.0 && jup.cloudTopTempK < 190.0, "cloud-top (1-bar) temp is Jupiter-like (150-190 K)");

    GasProfile p = gasProfile(jup);
    approx(p.g0, 24.8, 1.5, "surface gravity ~ 24.8 m/s^2");
    check(p.lapse > 1.7e-3 && p.lapse < 2.2e-3, "dry adiabatic lapse rate ~ 2 K/km");
    check(p.crushRadius > 0.0 && p.crushRadius < jup.radius, "crush floor sits below the cloud tops");
    check(jup.radius - p.crushRadius > 1.0e6, "descent shaft is thousands of km deep");

    // At the 1-bar datum: P == 1 bar, T == the adiabat foot, Jupiter-like density.
    GasState s0 = gasGiantState(p, jup.radius);
    approx(s0.pressureBar, 1.0, 0.02, "P == 1 bar at the reference radius");
    approx(s0.temperatureK, p.T0, 0.6, "T == cloud-top temp at 1 bar");
    check(s0.density > 0.12 && s0.density < 0.25, "1-bar density ~ 0.16 kg/m^3 (Jupiter)");
    check(s0.layer == GasLayer::AmmoniaClouds, "1 bar lands in the ammonia cloud deck");

    // Descent is monotonic: deeper is hotter AND higher pressure — over the
    // WHOLE column (a mid-column kink, e.g. at the density-saturation blend,
    // would pass a two-point check).
    GasState s1 = gasGiantState(p, jup.radius - 3.0e5);   // 300 km down
    check(s1.pressureBar > s0.pressureBar, "pressure rises as you descend");
    check(s1.temperatureK > s0.temperatureK, "temperature rises as you descend");
    {
        bool monoP = true, monoT = true, monoRho = true, monoDanger = true;
        double top = jup.radius + 3.0e5;               // above the cloud tops
        GasState prev = gasGiantState(p, top);
        for(int i = 1; i <= 400; i++){
            double r = top - (top - p.crushRadius) * (i / 400.0);
            GasState s = gasGiantState(p, r);
            if(s.pressurePa   < prev.pressurePa)     monoP      = false;
            if(s.temperatureK < prev.temperatureK)   monoT      = false;
            if(s.density      < prev.density)        monoRho    = false;
            if((int)s.danger  < (int)prev.danger)    monoDanger = false;
            prev = s;
        }
        check(monoP,      "pressure is monotonic down the whole column");
        check(monoT,      "temperature is monotonic down the whole column");
        check(monoRho,    "density is monotonic down the whole column");
        check(monoDanger, "danger escalates monotonically with depth");
    }

    // At the crush floor: ~1.4 Mbar, thousands of K, density saturated near 1 g/cm^3.
    GasState sc = gasGiantState(p, p.crushRadius);
    check(sc.pressureBar > 1.0e6 && sc.pressureBar < 2.0e6, "crush pressure ~ 1.4 Mbar (metallic H)");
    check(sc.temperatureK > 4000.0 && sc.temperatureK < 14000.0, "crush temperature is several thousand K");
    check(sc.density <= kGG_RhoMax + 1.0, "deep density saturates at the ~1 g/cm^3 ceiling");
    check(sc.density > 400.0, "deep density is genuinely dense (not ideal-gas-thin)");
    check(sc.danger == GasDanger::Crushed, "the crush floor reports hull destruction");

    // Closed-form self-consistency: P inverts the adiabat exactly. At an arbitrary
    // depth, T should equal T0*(P/P0)^(2/7).
    GasState sm = gasGiantState(p, jup.radius - 2.0e6);
    double TfromP = p.T0 * std::pow(sm.pressurePa / kGG_P0, kGG_ExpPT);
    approx(TfromP, sm.temperatureK, sm.temperatureK * 1e-4, "adiabat is self-consistent (T <-> P)");

    // A procedurally generated gas giant carries a usable cloud-top temperature.
    // Gas giants are probabilistic per system, so scan a handful of seeds.
    bool foundGas = false;
    for(uint64_t seed = 1; seed <= 40 && !foundGas; seed++){
        SceneGraph g; Node* sn = g.createNode("s", g.root(), dvec3{0,0,0});
        System sys; sys.generate(seed, g, sn);
        for(const auto& b : sys.bodies()){
            if(!b->isGasGiant) continue;
            foundGas = true;
            check(b->cloudTopTempK > 40.0 && b->cloudTopTempK < 450.0, "generated gas giant has a sane 1-bar temp");
            GasProfile gp = gasProfile(*b);
            check(gp.crushRadius > 0.0 && gp.crushRadius < b->radius, "generated gas giant has a crush floor below cloud tops");
        }
    }
    check(foundGas, "a procedurally generated system contains a gas giant");
}

static void testOctree(){
    std::printf("[octree] star-catalogue acceleration\n");
    Rng rng(0xA11CE5);

    // Random clustered cloud (mix of a tight core and a wide field) to exercise
    // both dense and sparse branches.
    const int N = 6000;
    std::vector<dvec3> pts;
    pts.reserve(N);
    for(int i = 0; i < N; i++){
        bool core = rng.next() < 0.3;
        double s = core ? 1.0e18 : 5.0e20;
        pts.push_back(dvec3{ rng.range(-s, s), rng.range(-s*0.05, s*0.05), rng.range(-s, s) });
    }
    StarOctree oct;
    oct.build(pts);

    // The permutation is a true bijection of [0,N).
    check(oct.size() == N, "octree keeps every point");
    check((int)oct.permutation().size() == N, "permutation has one entry per point");
    {
        std::vector<char> seen(N, 0); bool ok = true;
        for(int idx : oct.permutation()){ if(idx < 0 || idx >= N || seen[idx]){ ok = false; break; } seen[idx] = 1; }
        check(ok, "permutation is a valid bijection of [0,N)");
    }

    // Nearest matches an exhaustive scan for many independent queries.
    bool nnExact = true;
    for(int q = 0; q < 800; q++){
        dvec3 p{ rng.range(-6e20, 6e20), rng.range(-3e19, 3e19), rng.range(-6e20, 6e20) };
        int a = oct.nearest(p);
        int b = oct.nearestBruteforce(p);
        if(a < 0 || b < 0){ nnExact = false; break; }
        double da = lengthSq(oct.points()[a] - p);
        double db = lengthSq(oct.points()[b] - p);
        if(da != db){ nnExact = false; break; }   // exact NN: distances must tie
    }
    check(nnExact, "octree nearest == brute-force nearest (exact)");

    // Querying near a known point returns that point as the nearest.
    {
        int target = 1234;
        dvec3 jitter{ 1.0e12, -2.0e12, 5.0e11 };   // tiny offset, well under spacing
        int got = oct.nearest(oct.points()[target] + jitter);
        check(got == target, "nearest finds the obviously-closest point");
    }

    // Radius query == brute-force set within the same radius.
    {
        dvec3 p{ 0, 0, 0 };
        double r = 8.0e19;
        double r2 = r * r;
        std::vector<int> got;
        oct.queryRadius(p, r, got);
        std::vector<int> want;
        for(int i = 0; i < N; i++) if(lengthSq(oct.points()[i] - p) <= r2) want.push_back(i);
        std::sort(got.begin(), got.end());
        check(got.size() == want.size(), "radius query returns the right count");
        bool same = got.size() == want.size();
        if(same) for(size_t i = 0; i < got.size(); i++) if(got[i] != want[i]){ same = false; break; }
        check(same, "radius query returns exactly the in-range set");
    }

    // Frustum culling: an all-accepting frustum draws the whole catalogue as one
    // coalesced range; an all-rejecting one draws nothing.
    {
        const double BIG = 1.0e30;
        Frustum all, none;
        for(int i = 0; i < 6; i++){ all.planes[i][0]=0; all.planes[i][1]=0; all.planes[i][2]=0; all.planes[i][3]=BIG; }
        for(int i = 0; i < 6; i++){ none.planes[i][0]=0; none.planes[i][1]=0; none.planes[i][2]=0; none.planes[i][3]=-BIG; }
        std::vector<int> f, c;
        oct.collectVisibleRanges(all, dvec3{0,0,0}, f, c);
        long sum = 0; for(int v : c) sum += v;
        check(sum == N, "all-visible frustum covers every star");
        check(f.size() == 1 && f[0] == 0 && c[0] == N, "all-visible coalesces to one draw range");
        oct.collectVisibleRanges(none, dvec3{0,0,0}, f, c);
        check(f.empty(), "all-culled frustum draws nothing");
    }

    // Realistic frustum: culling is CONSERVATIVE — it never drops a star that is
    // genuinely inside the view, and it does cull a meaningful fraction.
    {
        dvec3 camWorld{ 1.0e20, 0.0, 1.0e20 };
        mat4 view = mat4_viewFromQuat(quat{0,0,0,1});        // looking down -Z
        mat4 proj = mat4::perspective((float)(55.0*DEG2RAD), 16.0f/9.0f, 0.1f, 1.0e22f);
        mat4 vp = proj * view;
        Frustum fr = Frustum::fromViewProj(vp.m);

        std::vector<int> f, c;
        oct.collectVisibleRanges(fr, camWorld, f, c);
        std::vector<char> emitted(N, 0);
        long emittedCount = 0;
        for(size_t k = 0; k < f.size(); k++)
            for(int i = f[k]; i < f[k] + c[k]; i++){ emitted[i] = 1; emittedCount++; }

        bool noFalseCull = true; int trulyInside = 0;
        for(int i = 0; i < N; i++){
            dvec3 rel = oct.points()[i] - camWorld;
            if(fr.classifyAABB(rel, rel) == Frustum::INSIDE){   // point provably in view
                trulyInside++;
                if(!emitted[i]){ noFalseCull = false; }
            }
        }
        check(noFalseCull, "frustum cull never drops an in-view star");
        check(trulyInside > 0, "test frustum actually sees some stars");
        check(emittedCount < N, "frustum cull removes off-screen stars");
    }

    // A coincident cluster sharing a non-degenerate parent box with an outlier
    // must not chain single-child nodes down to maxDepth: the no-progress guard
    // collapses it to a leaf once a split stops separating points. (A pure
    // all-coincident set is caught earlier by the degenerate-root check.)
    {
        dvec3 clusterAt{ 3.0e19, -1.0e19, 7.0e18 };
        std::vector<dvec3> pts(499, clusterAt);
        pts.push_back(dvec3{ -4.0e20, 5.0e19, -6.0e20 });   // lone outlier -> non-degenerate root
        StarOctree c;
        c.build(pts);                       // default maxDepth 24
        check(c.nodeCount() <= 6, "no-progress guard caps the tree (no deep single-child chain)");
        int got = c.nearest(clusterAt);
        check(got >= 0 && lengthSq(c.points()[got] - clusterAt) == 0.0, "nearest finds a cluster point exactly");
        std::vector<int> hit;
        c.queryRadius(clusterAt, 1.0, hit);
        check((int)hit.size() == 499, "radius query returns the whole coincident cluster");
    }

    // The galaxy wires the octree in and reorders its catalogue to match: a
    // brute scan over stars() agrees with accel().nearest() in the same index space.
    {
        Galaxy g;
        g.generate(0xBEEF, GalaxyType::Spiral, quat{0,0,0,1}, 20000, 5.0e20);
        const auto& stars = g.stars();
        const StarOctree& a = g.accel();
        check((int)stars.size() == a.size(), "galaxy octree indexes the whole catalogue");
        bool agree = true;
        for(int q = 0; q < 200; q++){
            dvec3 p{ rng.range(-5e20, 5e20), rng.range(-5e19, 5e19), rng.range(-5e20, 5e20) };
            int gi = a.nearest(p);
            double bestD = 1e300;
            for(int i = 0; i < (int)stars.size(); i++){
                double d = lengthSq(stars[i].pos - p);
                if(d < bestD){ bestD = d; }
            }
            if(gi < 0 || lengthSq(stars[gi].pos - p) != bestD){ agree = false; break; }
        }
        check(agree, "galaxy accel().nearest matches a scan over stars()");
    }
}

static void testGalaxyTypes(){
    std::printf("[galaxy] morphology generation\n");
    quat orient = quat::fromAxisAngle(dvec3{0.3, 1.0, 0.2}, 0.7);
    for(int t = 0; t < (int)GalaxyType::Count; t++){
        GalaxyType type = (GalaxyType)t;
        Galaxy a, b;
        a.generate(777, type, orient, 5000, 4.0e20);
        b.generate(777, type, orient, 5000, 4.0e20);
        check((int)a.stars().size() == 5000, "morphology generates the requested star count");
        check((int)a.accel().size() == 5000, "octree indexes the whole morphology catalogue");
        bool det = a.stars().size() == b.stars().size();
        if(det) det = (a.stars()[2500].pos.x == b.stars()[2500].pos.x &&
                       a.stars()[2500].seed  == b.stars()[2500].seed);
        check(det, "same seed+type -> identical catalogue");
        double maxR = 0; for(const auto& s : a.stars()) maxR = std::max(maxR, length(s.pos));
        check(maxR < 4.0e20 * 2.0, "stars stay within a sane radius of the centre");
        check(a.type() == type, "galaxy reports its morphology");
    }
    // Same seed, different morphology -> different layout.
    Galaxy sp, el;
    sp.generate(9, GalaxyType::Spiral,     quat{0,0,0,1}, 3000, 4.0e20);
    el.generate(9, GalaxyType::Elliptical, quat{0,0,0,1}, 3000, 4.0e20);
    check(sp.stars()[1500].pos.x != el.stars()[1500].pos.x, "different morphology -> different layout");
    check(galaxyTypeFromSeed(42) == galaxyTypeFromSeed(42), "type-from-seed is deterministic");
}

static void testUniverse(){
    std::printf("[universe] multi-galaxy field\n");
    Universe u;
    u.init(0xABCD, 3000, 1.0e25, 4000, 4.0e20);   // small star counts for test speed
    const auto& gx = u.galaxies();
    check((int)gx.size() == 3000, "universe builds the requested galaxy count");

    // Home: the spiral at the origin, active at start. The galaxy octree reorders
    // the field into leaf order, so home is no longer index 0 — locate it.
    int home = u.nearestGalaxy(dvec3{0,0,0});
    check(home >= 0, "nearestGalaxy locates the home galaxy");
    check(length(gx[home].center) == 0.0, "home galaxy sits at the origin");
    check(gx[home].type == GalaxyType::Spiral, "home galaxy is a spiral");
    check(u.activeGalaxyIndex() == home, "home galaxy is active at start");

    Universe u2; u2.init(0xABCD, 3000, 1.0e25, 4000, 4.0e20);
    int home2 = u2.nearestGalaxy(dvec3{0,0,0});
    check(home == home2, "octree reorder is deterministic");
    check(gx[home].seed == u2.galaxies()[home2].seed, "home galaxy seed matches across runs");
    bool fieldSame = gx.size() == u2.galaxies().size();
    if(fieldSame) for(size_t i = 0; i < gx.size(); i += 97){
        if(length(gx[i].center - u2.galaxies()[i].center) != 0.0 ||
           gx[i].type != u2.galaxies()[i].type){ fieldSame = false; break; }
    }
    check(fieldSame, "galaxy field is bit-identical across runs");
    check(u.galaxy().stars().size() == u2.galaxy().stars().size() &&
          u.galaxy().stars()[123].pos.x == u2.galaxy().stars()[123].pos.x,
          "active galaxy catalogue is bit-identical across runs");

    // The galaxy-centre octree returns the same nearest as a brute-force scan.
    Rng rng(0x9A1);
    bool nnOk = true;
    for(int q = 0; q < 200; q++){
        dvec3 p{ rng.range(-1e25,1e25), rng.range(-1e25,1e25), rng.range(-1e25,1e25) };
        int gi = u.nearestGalaxy(p);
        double bestD = 1e308;
        for(const auto& g : gx) bestD = std::min(bestD, lengthSq(g.center - p));
        if(gi < 0 || lengthSq(gx[gi].center - p) != bestD){ nnOk = false; break; }
    }
    check(nnOk, "galaxy octree nearest == brute-force nearest");

    // Distance-culled visible ranges: with an all-accepting frustum and a maxDist,
    // every galaxy within maxDist is emitted (conservative superset) and far ones
    // are dropped (so the field really culls instead of drawing everything).
    {
        const double BIG = 1.0e30, maxD = 2.0e24;
        Frustum all;
        for(int i=0;i<6;i++){ all.planes[i][0]=0; all.planes[i][1]=0; all.planes[i][2]=0; all.planes[i][3]=BIG; }
        std::vector<int> f, c;
        u.galaxyAccel().collectVisibleRanges(all, dvec3{0,0,0}, f, c, maxD, 0.0);
        std::vector<char> got(gx.size(), 0);
        long total = 0;
        for(size_t r=0;r<f.size();r++){ for(int i=f[r]; i<f[r]+c[r]; i++) got[i]=1; total += c[r]; }
        bool noDrop = true;
        for(size_t i=0;i<gx.size();i++)
            if(length(gx[i].center) <= maxD && !got[i]){ noDrop = false; break; }
        check(noDrop, "distance cull never drops a galaxy within maxDist");
        check(total < (long)gx.size(), "distance cull removes far galaxies");
    }

    int ns = u.nearestStar(u.activeGalaxyCenter() + dvec3{1.0e20, 0, 0});
    check(ns >= 0, "nearestStar finds a star in the active galaxy");

    bool variety = false;
    for(const auto& g : gx) if(g.type != GalaxyType::Spiral){ variety = true; break; }
    check(variety, "the galaxy field contains multiple morphologies");
}

// hashSeed avalanche + Rng contracts. Regression: without the SplitMix64
// finalizer, sibling seeds hashSeed(s, i) / hashSeed(s, i+1) differed in only
// ~4 low bits, so every planet in a system got nearly the same terrain offsets.
static void testHashAndRng(){
    std::printf("[rng] hashSeed avalanche and Rng contracts\n");
    long total = 0; int n = 0, worst = 64;
    for(uint64_t s = 1; s < 400; s += 7){
        for(uint64_t i = 1; i < 8; i++){
            uint64_t d = hashSeed(s, i) ^ hashSeed(s, i + 1);
            int pop = 0;
            while(d){ pop += (int)(d & 1); d >>= 1; }
            total += pop; n++; worst = std::min(worst, pop);
        }
    }
    double avg = (double)total / n;
    check(avg > 24.0 && avg < 40.0, "hashSeed sibling avalanche averages ~32/64 bits");
    check(worst >= 8, "hashSeed has no near-collisions between sibling seeds");
    check(hashSeed(123, 45, 6) == hashSeed(123, 45, 6), "hashSeed is deterministic");
    check(hashSeed(1, 2) != hashSeed(2, 1), "hashSeed is order-dependent");

    Rng r(5);
    check(r.rangeI(7, 7) == 7, "rangeI degenerate range answers lo");
    check(r.rangeI(9, 3) == 9, "rangeI inverted range answers lo (no UB)");
    bool inRange = true, hitLo = false, hitHi = false;
    for(int i = 0; i < 2000; i++){
        int v = r.rangeI(-3, 4);
        if(v < -3 || v > 4) inRange = false;
        if(v == -3) hitLo = true;
        if(v ==  4) hitHi = true;
    }
    check(inRange, "rangeI stays within [lo, hi]");
    check(hitLo && hitHi, "rangeI reaches both bounds");
    bool gBound = true; double gSum = 0.0;
    for(int i = 0; i < 5000; i++){
        double g = r.gaussian();
        if(std::fabs(g) > 1.7321) gBound = false;
        gSum += g;
    }
    check(gBound, "gaussian is hard-bounded to +/- sqrt(3)");
    check(std::fabs(gSum / 5000.0) < 0.05, "gaussian is roughly centred");
}

// CPU terrain field (the collision mirror of the GPU shader): deterministic,
// bounded, and DIFFERENT between sibling planets (seed decorrelation).
static void testTerrainField(){
    std::printf("[terrain] CPU surface-radius field\n");
    SceneGraph g;
    Node* sn = g.createNode("s", g.root(), dvec3{0,0,0});
    System sys;
    sys.generate(0xFEED5, g, sn);
    std::vector<const Body*> solid;
    for(const auto& b : sys.bodies())
        if(b->type != Body::Type::Star && !b->isGasGiant) solid.push_back(b.get());
    check(solid.size() >= 2, "system provides at least two solid bodies");
    if(solid.size() >= 2){
        Rng dr(31);
        bool bounded = true, det = true;
        double sumDiff = 0.0; int cnt = 0;
        for(int i = 0; i < 200; i++){
            dvec3 d{dr.range(-1,1), dr.range(-1,1), dr.range(-1,1)};
            if(length(d) < 1e-3) d = dvec3{0,0,1};
            d = normalize(d);
            for(const Body* b : solid){
                double r1 = surfaceRadius(*b, d);
                if(r1 != surfaceRadius(*b, d)) det = false;
                double h = (r1 - b->radius) / b->seaLevel;
                if(!(h >= -1.001 && h <= 1.601)) bounded = false;
            }
            double h0 = (surfaceRadius(*solid[0], d) - solid[0]->radius) / solid[0]->seaLevel;
            double h1 = (surfaceRadius(*solid[1], d) - solid[1]->radius) / solid[1]->seaLevel;
            sumDiff += std::fabs(h0 - h1); cnt++;
        }
        check(det, "surfaceRadius is deterministic");
        check(bounded, "terrain displacement stays within [-1, 1.6] x seaLevel");
        check(sumDiff / cnt > 0.02, "sibling planets have distinct terrain (seed decorrelation)");
    }
    // Gas giants and stars are datum spheres for collision.
    for(const auto& b : sys.bodies())
        if(b->isGasGiant || b->type == Body::Type::Star)
            check(surfaceRadius(*b, dvec3{0.3, 0.8, -0.5}) == b->radius,
                  "gas giants / stars collide at the datum sphere");
}

// Floating-origin camera: rebasing preserves the world position while shrinking
// working coordinates, and flight obeys the anti-tunnel speed cap even boosted.
static void testCamera(){
    std::printf("[camera] floating-origin rebasing and flight\n");
    SceneGraph g;
    Node* sys  = g.createNode("sys",  g.root(), dvec3{1.0e20, -2.0e19, 3.0e20});
    Node* star = g.createNode("star", sys,      dvec3{0,0,0});
    Node* pl   = g.createNode("pl",   star,     dvec3{1.2e11, 0, 0});
    Camera cam;
    cam.ref = g.root();
    cam.posRelRef = sys->localPos + dvec3{1.2e11 + 7.0e6, 5.0, -3.0};
    dvec3 w0 = SceneGraph::relativePosition(g.root(), cam.ref) + cam.posRelRef;
    cam.rebaseTo(pl);
    dvec3 w1 = SceneGraph::relativePosition(g.root(), cam.ref) + cam.posRelRef;
    approx(length(w1 - w0), 0.0, 1.0, "rebase preserves the world position");
    check(length(cam.posRelRef) < 1.0e8, "rebase shrinks working coordinates to body scale");

    // Sub-metre placement must be constructed IN the local frame (root-relative
    // it would quantize at ~6e4 m out here — the problem hierarchical frames
    // exist to solve). Once local, camera-relative results are exact, and a
    // rebase round-trip through the parent star loses nothing.
    cam.ref = pl;
    cam.posRelRef = dvec3{7.0e6, 5.0, -3.0};
    dvec3 rel = cam.relativeTo(pl);
    approx(rel.x, -7.0e6, 1e-9, "camera-relative body offset is exact");
    approx(rel.y, -5.0,   1e-9, "sub-metre component survives at 3e20 m from origin");
    cam.rebaseTo(star);
    cam.rebaseTo(pl);
    approx(cam.posRelRef.x, 7.0e6, 1e-9, "rebase round-trip is exact (x)");
    approx(cam.posRelRef.y, 5.0,   1e-9, "rebase round-trip is exact (y)");

    InputState in{};
    in.keys['W'] = true;
    cam.orientation = quat{0,0,0,1};
    cam.speed = 100.0;
    dvec3 before = cam.posRelRef;
    cam.update(in, 0.5, 1.0e9);
    dvec3 moved = cam.posRelRef - before;
    approx(moved.z, -50.0, 1e-9, "W moves forward (-Z) by speed*dt");
    approx(moved.x, 0.0, 1e-9, "pure forward motion has no drift");

    // Boost cap: near a surface, Shift must NOT step through the anti-tunnel
    // clamp (displacement stays <= maxSpeed*dt = 2*dist*dt).
    in.keys[VK_SHIFT] = true;
    cam.speed = 1.0e9;
    before = cam.posRelRef;
    cam.update(in, 0.1, 1000.0);           // maxSpeed = 2000 m/s
    moved = cam.posRelRef - before;
    check(length(moved) <= 2000.0 * 0.1 + 1e-6, "boost respects the anti-tunnel speed cap");
}

// Two-level activation lifecycle with the camera anchored to scene-graph
// frames: system -> galaxy anchor -> root, preserving world position at every
// hand-off (regression for the galaxy-frame anchor; without it, camera
// coordinates in a remote galaxy lose metre precision entirely).
static void testLifecycle(){
    std::printf("[universe] activation lifecycle + camera anchoring\n");
    Universe u;
    u.init(0x5EED, 40, 1.0e24, 2500, 4.0e20);
    Camera cam;
    cam.ref = u.graph().root();
    check(u.activeGalaxyIndex() >= 0, "home galaxy is active after init");

    int star = u.nearestStar(dvec3{1.0e20, 0, 1.0e20});
    check(star >= 0, "nearestStar finds a star in the active galaxy");
    dvec3 sp = u.starPos(star);
    auto camWorld = [&]{ return SceneGraph::relativePosition(u.graph().root(), cam.ref) + cam.posRelRef; };

    cam.posRelRef = sp + dvec3{3.0*AU, 0, 0};
    u.update(cam, 0.0);
    check(u.activeSystem() != nullptr, "system activates on approach");
    approx(length(camWorld() - (sp + dvec3{3.0*AU, 0, 0})), 0.0, 1.0e6,
           "world position preserved through system activation");

    cam.posRelRef += dvec3{10.0*LY, 0, 0};
    dvec3 expect = camWorld();
    u.update(cam, 0.0);
    check(u.activeSystem() == nullptr, "system deactivates on departure");
    check(cam.ref != u.graph().root(), "camera anchored to the galaxy frame between systems");
    approx(length(camWorld() - expect), 0.0, 1.0e6,
           "world position preserved through system teardown");

    cam.posRelRef += dvec3{3.0e22, 0, 0};   // far beyond the 28x-radius hand-off
    expect = camWorld();
    u.update(cam, 0.0);
    if(u.activeGalaxyIndex() < 0)
        check(cam.ref == u.graph().root(), "camera rebased to root after galaxy teardown");
    check(length(camWorld() - expect) < 1.0e9, "world position preserved through galaxy teardown");

    cam.rebaseTo(u.graph().root());
    cam.posRelRef = sp + dvec3{2.0*AU, 0, 0};
    u.update(cam, 0.0);   // first update re-activates the galaxy...
    u.update(cam, 0.0);   // ...second one the system
    check(u.activeGalaxyIndex() >= 0, "galaxy re-activates on return");
    check(u.activeSystem() != nullptr, "system re-activates on return");
}

int main(){
    std::printf("=== SpaceEngine core tests ===\n");
    testPrecision();
    testKepler();
    testNoise();
    testBlackbody();
    testQuat();
    testDeterminism();
    testHashAndRng();
    testTerrainField();
    testCamera();
    testLifecycle();
    testGasGiant();
    testOctree();
    testGalaxyTypes();
    testUniverse();
    std::printf("=== %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
