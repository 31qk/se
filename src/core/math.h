#pragma once
// ---------------------------------------------------------------------------
// Minimal math library for the engine.
//
// Conventions:
//   * World positions are stored in DOUBLE precision (dvec3), in METERS.
//   * GPU-facing data (matrices, attributes) is SINGLE precision (vec3/mat4).
//   * Matrices are column-major (OpenGL native): m[col*4 + row].
//   * Right-handed coordinate system.
//
// The seamless-scale trick lives elsewhere (scene graph + camera): we never
// send absolute world positions to the GPU, only small camera-relative
// offsets cast down to float. This header just provides the types.
// ---------------------------------------------------------------------------
#include <cmath>
#include <cstdint>

namespace se {

constexpr double PI  = 3.14159265358979323846;
constexpr double TAU = 6.28318530717958647692;
constexpr double DEG2RAD = PI / 180.0;
constexpr double RAD2DEG = 180.0 / PI;

inline double clampd(double v, double lo, double hi){ return v < lo ? lo : (v > hi ? hi : v); }
inline float  clampf(float v, float lo, float hi){ return v < lo ? lo : (v > hi ? hi : v); }
inline double lerpd(double a, double b, double t){ return a + (b - a) * t; }
inline double smoothstepd(double a, double b, double x){   // Hermite ease, clamped to [0,1]
    double t = (b > a) ? (x - a) / (b - a) : 0.0;
    t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
    return t * t * (3.0 - 2.0 * t);
}

// ----------------------------- dvec3 (f64) ---------------------------------
struct dvec3 {
    double x = 0, y = 0, z = 0;
    dvec3() = default;
    dvec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    explicit dvec3(double s) : x(s), y(s), z(s) {}

    dvec3 operator+(const dvec3& o) const { return {x+o.x, y+o.y, z+o.z}; }
    dvec3 operator-(const dvec3& o) const { return {x-o.x, y-o.y, z-o.z}; }
    dvec3 operator*(double s) const { return {x*s, y*s, z*s}; }
    dvec3 operator/(double s) const { return {x/s, y/s, z/s}; }
    dvec3 operator-() const { return {-x, -y, -z}; }
    dvec3& operator+=(const dvec3& o){ x+=o.x; y+=o.y; z+=o.z; return *this; }
    dvec3& operator-=(const dvec3& o){ x-=o.x; y-=o.y; z-=o.z; return *this; }
    dvec3& operator*=(double s){ x*=s; y*=s; z*=s; return *this; }
};
inline double dot(const dvec3& a, const dvec3& b){ return a.x*b.x + a.y*b.y + a.z*b.z; }
inline dvec3 cross(const dvec3& a, const dvec3& b){
    return { a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x };
}
inline double length(const dvec3& v){ return std::sqrt(dot(v, v)); }
inline double lengthSq(const dvec3& v){ return dot(v, v); }
inline dvec3 normalize(const dvec3& v){
    double l = length(v);
    return l > 0 ? v * (1.0 / l) : dvec3{0,0,0};
}
inline dvec3 lerp(const dvec3& a, const dvec3& b, double t){ return a + (b - a) * t; }

// ----------------------------- vec3 (f32) ----------------------------------
struct vec3 {
    float x = 0, y = 0, z = 0;
    vec3() = default;
    vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    explicit vec3(float s) : x(s), y(s), z(s) {}
    // Explicit: narrowing f64 world coordinates to f32 destroys the precision
    // this engine is built around, so every such cast must be visible at the
    // call site (and should only ever be applied to small camera-relative
    // offsets, never absolute positions).
    explicit vec3(const dvec3& d) : x((float)d.x), y((float)d.y), z((float)d.z) {}
    vec3 operator+(const vec3& o) const { return {x+o.x, y+o.y, z+o.z}; }
    vec3 operator-(const vec3& o) const { return {x-o.x, y-o.y, z-o.z}; }
    vec3 operator*(float s) const { return {x*s, y*s, z*s}; }
};
inline float dot(const vec3& a, const vec3& b){ return a.x*b.x + a.y*b.y + a.z*b.z; }
inline vec3 cross(const vec3& a, const vec3& b){
    return { a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x };
}
inline float lengthf(const vec3& v){ return std::sqrt(dot(v, v)); }
inline vec3 normalizef(const vec3& v){ float l = lengthf(v); return l>0 ? v*(1.0f/l) : vec3{0,0,0}; }

struct vec4 { float x=0, y=0, z=0, w=0; };

// ----------------------------- mat4 (column-major f32) ---------------------
struct mat4 {
    float m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

    static mat4 identity(){ return mat4{}; }

    static mat4 translation(const vec3& t){
        mat4 r; r.m[12]=t.x; r.m[13]=t.y; r.m[14]=t.z; return r;
    }
    static mat4 scale(float s){
        mat4 r; r.m[0]=s; r.m[5]=s; r.m[10]=s; return r;
    }
    static mat4 scale(const vec3& s){
        mat4 r; r.m[0]=s.x; r.m[5]=s.y; r.m[10]=s.z; return r;
    }

    // Right-handed perspective. We feed a *linear* far plane but the depth in
    // the shader is overridden by a logarithmic formula (see renderer/shaders),
    // so 'far' here mainly sets the projection scale; near sets FOV-correct z.
    static mat4 perspective(float fovyRad, float aspect, float znear, float zfar){
        float f = 1.0f / std::tan(fovyRad * 0.5f);
        mat4 r; for(int i=0;i<16;i++) r.m[i]=0;
        r.m[0]  = f / aspect;
        r.m[5]  = f;
        r.m[10] = (zfar + znear) / (znear - zfar);
        r.m[11] = -1.0f;
        r.m[14] = (2.0f * zfar * znear) / (znear - zfar);
        return r;
    }

    // Column-major multiply: result = a * b
    mat4 operator*(const mat4& b) const {
        mat4 r;
        for(int c=0;c<4;c++)
        for(int rIdx=0;rIdx<4;rIdx++){
            float s=0;
            for(int k=0;k<4;k++) s += m[k*4+rIdx] * b.m[c*4+k];
            r.m[c*4+rIdx]=s;
        }
        return r;
    }
};

// ----------------------------- quat (f64 orientation) ----------------------
struct quat {
    double x=0, y=0, z=0, w=1;
    quat() = default;
    quat(double x_, double y_, double z_, double w_) : x(x_), y(y_), z(z_), w(w_) {}

    static quat fromAxisAngle(const dvec3& axis, double angle){
        dvec3 a = normalize(axis);
        double s = std::sin(angle * 0.5);
        return { a.x*s, a.y*s, a.z*s, std::cos(angle*0.5) };
    }
    quat operator*(const quat& q) const {
        return {
            w*q.x + x*q.w + y*q.z - z*q.y,
            w*q.y - x*q.z + y*q.w + z*q.x,
            w*q.z + x*q.y - y*q.x + z*q.w,
            w*q.w - x*q.x - y*q.y - z*q.z
        };
    }
    quat normalized() const {
        double l = std::sqrt(x*x + y*y + z*z + w*w);
        if(l <= 0) return {0,0,0,1};
        double inv = 1.0/l; return { x*inv, y*inv, z*inv, w*inv };
    }
    quat conjugate() const { return {-x, -y, -z, w}; }

    dvec3 rotate(const dvec3& v) const {
        // v' = q * v * q^-1, optimized form
        dvec3 u{x, y, z};
        double s = w;
        return u * (2.0 * dot(u, v))
             + v * (s*s - dot(u, u))
             + cross(u, v) * (2.0 * s);
    }
};

// Build a column-major rotation matrix from a quaternion.
inline mat4 mat4_fromQuat(const quat& q){
    double xx=q.x*q.x, yy=q.y*q.y, zz=q.z*q.z;
    double xy=q.x*q.y, xz=q.x*q.z, yz=q.y*q.z;
    double wx=q.w*q.x, wy=q.w*q.y, wz=q.w*q.z;
    mat4 r;
    r.m[0]=(float)(1-2*(yy+zz)); r.m[1]=(float)(2*(xy+wz));   r.m[2]=(float)(2*(xz-wy));   r.m[3]=0;
    r.m[4]=(float)(2*(xy-wz));   r.m[5]=(float)(1-2*(xx+zz)); r.m[6]=(float)(2*(yz+wx));   r.m[7]=0;
    r.m[8]=(float)(2*(xz+wy));   r.m[9]=(float)(2*(yz-wx));   r.m[10]=(float)(1-2*(xx+yy));r.m[11]=0;
    r.m[12]=0; r.m[13]=0; r.m[14]=0; r.m[15]=1;
    return r;
}

// View matrix from a camera orientation (rotation only; translation handled
// per-object as a camera-relative offset). The view rotation is the inverse
// (conjugate) of the camera orientation.
inline mat4 mat4_viewFromQuat(const quat& camOrientation){
    return mat4_fromQuat(camOrientation.conjugate());
}

} // namespace se
