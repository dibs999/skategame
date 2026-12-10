// 3D math library: vectors, quaternions, column-major Mat4, AABB, Frustum, ray tests.
//
// Coordinate & Orientation Convention (right-handed, det = +1):
//   Board / Skater local space:
//     +X = forward (nose)
//     +Y = up
//     +Z = right (cross(+X, +Y) = +Z)
//   World heading (yaw, radians, clockwise from +X when viewed from +Y):
//     yaw =  0     -> fwd = (+1, 0,  0), right = ( 0, 0, +1)
//     yaw = +PI/2  -> fwd = ( 0, 0, +1), right = (-1, 0,  0)   [right turn]
//     yaw = -PI/2  -> fwd = ( 0, 0, -1), right = (+1, 0,  0)   [left turn]
//   Use fwdFromYaw(yaw), rightFromYaw(yaw), yawFromDir(d), and Mat4::yawMatrix(yaw)
//   for all heading, skater, board, and camera transforms.
//   Note: Mat4::rotateAxis(axis, a) is standard right-handed CCW rotation, so
//   Mat4::yawMatrix(yaw) == Mat4::rotateAxis({0, 1, 0}, -yaw).
//   Mat4::rotateY(a) matches yaw convention (same as Mat4::yawMatrix(a)) so
//   rotateY(yaw) transforms local +X to fwdFromYaw(yaw) and +Z to rightFromYaw(yaw).
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <algorithm>

static constexpr float PI      = 3.14159265358979323846f;
static constexpr float TAU     = 6.28318530717958647692f;
static constexpr float DEG2RAD = PI / 180.0f;
static constexpr float RAD2DEG = 180.0f / PI;

// ---- Scalar helpers ----
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float smoothstep(float a, float b, float x) {
    float denom = b - a;
    if (std::fabs(denom) < 1e-7f) return x >= b ? 1.0f : 0.0f;
    float t = clampf((x - a) / denom, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
inline float smoothstepf(float a, float b, float x) { return smoothstep(a, b, x); }

// Frame-rate independent exponential damping.
inline float damp(float cur, float target, float rate, float dt) {
    return lerpf(target, cur, std::exp(-rate * dt));
}
inline float dampf(float cur, float target, float rate, float dt) {
    return damp(cur, target, rate, dt);
}
inline float wrapAngle(float a) {
    while (a >  PI) a -= TAU;
    while (a < -PI) a += TAU;
    return a;
}
inline float lerpAngle(float a, float b, float t) {
    return a + wrapAngle(b - a) * t;
}
inline float dampAngle(float cur, float target, float rate, float dt) {
    return cur + wrapAngle(target - cur) * (1.0f - std::exp(-rate * dt));
}
inline unsigned hashu(unsigned x) {
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
inline float randf(unsigned& s) {
    s = hashu(s);
    return (s & 0xFFFFFFU) / float(0x1000000U);
}
inline float randRange(unsigned& s, float lo, float hi) {
    return lo + randf(s) * (hi - lo);
}

// ---- Vec2 ----
struct Vec2 {
    float x = 0.0f, y = 0.0f;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator-() const { return {-x, -y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(const Vec2& o) { x -= o.x; y -= o.y; return *this; }
    Vec2& operator*=(float s) { x *= s; y *= s; return *this; }
    float dot(const Vec2& o) const { return x * o.x + y * o.y; }
    float len2() const { return dot(*this); }
    float len() const { return std::sqrt(len2()); }
    Vec2 normalized() const { float l = len(); return l > 1e-6f ? *this / l : Vec2(0.0f, 0.0f); }
    Vec2 lerp(const Vec2& o, float t) const { return *this + (o - *this) * t; }
};
inline Vec2 operator*(float s, const Vec2& v) { return v * s; }

// ---- Vec3 ----
struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    Vec3& operator*=(const Vec3& o) { x *= o.x; y *= o.y; z *= o.z; return *this; }
    float dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3& o) const {
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
    }
    float len2() const { return dot(*this); }
    float len() const { return std::sqrt(len2()); }
    float dist(const Vec3& o) const { return (*this - o).len(); }
    float dist2(const Vec3& o) const { return (*this - o).len2(); }
    Vec3 normalized() const { float l = len(); return l > 1e-6f ? *this / l : Vec3(0.0f, 0.0f, 0.0f); }
    Vec3 lerp(const Vec3& o, float t) const { return *this + (o - *this) * t; }
    Vec3 projectOnPlane(const Vec3& n) const { return *this - n * dot(n); }
    Vec3 reflect(const Vec3& n) const { return *this - n * (2.0f * dot(n)); }
    static Vec3 vmin(const Vec3& a, const Vec3& b) {
        return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
    }
    static Vec3 vmax(const Vec3& a, const Vec3& b) {
        return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
    }
};
inline Vec3 operator*(float s, const Vec3& v) { return v * s; }

inline Vec3 damp(const Vec3& cur, const Vec3& target, float rate, float dt) {
    return target.lerp(cur, std::exp(-rate * dt));
}
inline Vec3 dampv(const Vec3& cur, const Vec3& target, float rate, float dt) {
    return damp(cur, target, rate, dt);
}

// Standardized yaw basis helpers (right-handed: cross(fwd, up) = right)
inline Vec3 fwdFromYaw(float yaw) { return {std::cos(yaw), 0.0f, std::sin(yaw)}; }
inline Vec3 rightFromYaw(float yaw) { return {-std::sin(yaw), 0.0f, std::cos(yaw)}; }
inline float yawFromDir(const Vec3& d) { return std::atan2(d.z, d.x); }

// ---- Vec4 ----
struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    Vec4() = default;
    Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    Vec4(const Vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    Vec3 xyz() const { return {x, y, z}; }
    Vec4 operator+(const Vec4& o) const { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    Vec4 operator-(const Vec4& o) const { return {x - o.x, y - o.y, z - o.z, w - o.w}; }
    Vec4 operator*(float s) const { return {x * s, y * s, z * s, w * s}; }
    float dot(const Vec4& o) const { return x * o.x + y * o.y + z * o.z + w * o.w; }
};

// ---- Mat4 (column-major, OpenGL layout) ----
struct Mat4 {
    float m[16];
    Mat4() {
        for (int i = 0; i < 16; i++) m[i] = (i % 5 == 0) ? 1.0f : 0.0f;
    }
    float& operator()(int col, int row) { return m[col * 4 + row]; }
    float operator()(int col, int row) const { return m[col * 4 + row]; }

    static Mat4 identity() { return Mat4(); }

    static Mat4 mul(const Mat4& a, const Mat4& b) {
        Mat4 r;
        for (int c = 0; c < 4; c++)
            for (int rr = 0; rr < 4; rr++) {
                float s = 0.0f;
                for (int k = 0; k < 4; k++) s += a(k, rr) * b(c, k);
                r(c, rr) = s;
            }
        return r;
    }
    Mat4 operator*(const Mat4& o) const { return mul(*this, o); }

    Vec4 operator*(const Vec4& v) const {
        return {
            m[0]*v.x + m[4]*v.y + m[8]*v.z  + m[12]*v.w,
            m[1]*v.x + m[5]*v.y + m[9]*v.z  + m[13]*v.w,
            m[2]*v.x + m[6]*v.y + m[10]*v.z + m[14]*v.w,
            m[3]*v.x + m[7]*v.y + m[11]*v.z + m[15]*v.w
        };
    }
    Vec3 transformPoint(const Vec3& v) const {
        Vec4 r = (*this) * Vec4(v, 1.0f);
        float invW = (std::fabs(r.w) > 1e-7f) ? (1.0f / r.w) : 1.0f;
        return {r.x * invW, r.y * invW, r.z * invW};
    }
    Vec3 transformDir(const Vec3& v) const {
        Vec4 r = (*this) * Vec4(v, 0.0f);
        return {r.x, r.y, r.z};
    }

    static Mat4 translation(const Vec3& t) {
        Mat4 r;
        r(3, 0) = t.x; r(3, 1) = t.y; r(3, 2) = t.z;
        return r;
    }
    static Mat4 scale(const Vec3& s) {
        Mat4 r;
        r(0, 0) = s.x; r(1, 1) = s.y; r(2, 2) = s.z;
        return r;
    }
    static Mat4 scale(float s) { return scale({s, s, s}); }

    // Standard right-handed rotation around arbitrary unit axis by angle (radians).
    static Mat4 rotateAxis(const Vec3& axis, float angle) {
        Vec3 a = axis.normalized();
        if (a.len2() < 1e-8f) return identity();
        float c = std::cos(angle), s = std::sin(angle), t = 1.0f - c;
        Mat4 r;
        r(0,0) = t*a.x*a.x + c;     r(0,1) = t*a.x*a.y + s*a.z; r(0,2) = t*a.x*a.z - s*a.y; r(0,3) = 0;
        r(1,0) = t*a.x*a.y - s*a.z; r(1,1) = t*a.y*a.y + c;     r(1,2) = t*a.y*a.z + s*a.x; r(1,3) = 0;
        r(2,0) = t*a.x*a.z + s*a.y; r(2,1) = t*a.y*a.z - s*a.x; r(2,2) = t*a.z*a.z + c;     r(2,3) = 0;
        r(3,0) = 0;                 r(3,1) = 0;                 r(3,2) = 0;                 r(3,3) = 1;
        return r;
    }
    static Mat4 rotateX(float a) { return rotateAxis({1, 0, 0}, a); }
    static Mat4 rotateZ(float a) { return rotateAxis({0, 0, 1}, a); }

    // Yaw rotation matching fwdFromYaw(yaw)=(cos yaw, 0, sin yaw), rightFromYaw(yaw)=(-sin yaw, 0, cos yaw).
    static Mat4 yawMatrix(float yaw) {
        float c = std::cos(yaw), s = std::sin(yaw);
        Mat4 r;
        r(0,0) =  c; r(0,1) = 0; r(0,2) = s; r(0,3) = 0;
        r(1,0) =  0; r(1,1) = 1; r(1,2) = 0; r(1,3) = 0;
        r(2,0) = -s; r(2,1) = 0; r(2,2) = c; r(2,3) = 0;
        r(3,0) =  0; r(3,1) = 0; r(3,2) = 0; r(3,3) = 1;
        return r;
    }
    // Matches yaw convention (maps +X -> fwdFromYaw(a), +Z -> rightFromYaw(a)).
    static Mat4 rotateY(float a) { return yawMatrix(a); }

    // Columns are (xAxis, yAxis, zAxis, pos). For a right-handed orthonormal frame,
    // pass (fwd, up, right, pos) where right = fwd.cross(up), giving det = +1.
    static Mat4 fromBasis(const Vec3& xAxis, const Vec3& yAxis, const Vec3& zAxis, const Vec3& pos) {
        Mat4 r;
        r(0,0) = xAxis.x; r(0,1) = xAxis.y; r(0,2) = xAxis.z; r(0,3) = 0;
        r(1,0) = yAxis.x; r(1,1) = yAxis.y; r(1,2) = yAxis.z; r(1,3) = 0;
        r(2,0) = zAxis.x; r(2,1) = zAxis.y; r(2,2) = zAxis.z; r(2,3) = 0;
        r(3,0) = pos.x;   r(3,1) = pos.y;   r(3,2) = pos.z;   r(3,3) = 1;
        return r;
    }

    static Mat4 perspective(float fovy, float aspect, float zn, float zf) {
        Mat4 r;
        for (int i = 0; i < 16; i++) r.m[i] = 0.0f;
        float t = 1.0f / std::tan(fovy * 0.5f);
        r(0,0) = t / aspect;
        r(1,1) = t;
        r(2,2) = (zf + zn) / (zn - zf);
        r(2,3) = -1.0f;
        r(3,2) = 2.0f * zf * zn / (zn - zf);
        r(3,3) = 0.0f;
        return r;
    }

    static Mat4 ortho(float l, float rt, float b, float t, float zn, float zf) {
        Mat4 r;
        for (int i = 0; i < 16; i++) r.m[i] = 0.0f;
        r(0,0) =  2.0f / (rt - l);
        r(1,1) =  2.0f / (t - b);
        r(2,2) = -2.0f / (zf - zn);
        r(3,0) = -(rt + l) / (rt - l);
        r(3,1) = -(t + b)  / (t - b);
        r(3,2) = -(zf + zn) / (zf - zn);
        r(3,3) =  1.0f;
        return r;
    }

    static Mat4 lookAt(const Vec3& eye, const Vec3& ctr, const Vec3& up) {
        Vec3 f = (ctr - eye).normalized();
        Vec3 s = f.cross(up).normalized();
        Vec3 u = s.cross(f);
        Mat4 r;
        r(0,0) =  s.x; r(1,0) =  s.y; r(2,0) =  s.z; r(3,0) = -s.dot(eye);
        r(0,1) =  u.x; r(1,1) =  u.y; r(2,1) =  u.z; r(3,1) = -u.dot(eye);
        r(0,2) = -f.x; r(1,2) = -f.y; r(2,2) = -f.z; r(3,2) =  f.dot(eye);
        r(0,3) =  0;   r(1,3) =  0;   r(2,3) =  0;   r(3,3) =  1;
        return r;
    }

    // True inverse-transpose of the upper-left 3x3 (column-major), handling non-uniform scale.
    // For M = [c0 | c1 | c2], (M^-1)^T = [c1 x c2 | c2 x c0 | c0 x c1] / det(M).
    void normalMat3(float out[9]) const {
        Vec3 c0(m[0], m[1], m[2]);
        Vec3 c1(m[4], m[5], m[6]);
        Vec3 c2(m[8], m[9], m[10]);
        Vec3 cof0 = c1.cross(c2);
        Vec3 cof1 = c2.cross(c0);
        Vec3 cof2 = c0.cross(c1);
        float det = c0.dot(cof0);
        if (std::fabs(det) > 1e-10f) {
            float inv = 1.0f / det;
            out[0] = cof0.x * inv; out[1] = cof0.y * inv; out[2] = cof0.z * inv;
            out[3] = cof1.x * inv; out[4] = cof1.y * inv; out[5] = cof1.z * inv;
            out[6] = cof2.x * inv; out[7] = cof2.y * inv; out[8] = cof2.z * inv;
        } else {
            out[0] = 1; out[1] = 0; out[2] = 0;
            out[3] = 0; out[4] = 1; out[5] = 0;
            out[6] = 0; out[7] = 0; out[8] = 1;
        }
    }

    // General 4x4 matrix inverse (safe fallback to identity if singular).
    Mat4 inverse() const {
        float inv[16];
        inv[0]  =  m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
        inv[4]  = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
        inv[8]  =  m[4]*m[9]*m[15]  - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
        inv[12] = -m[4]*m[9]*m[14]  + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
        inv[1]  = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
        inv[5]  =  m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
        inv[9]  = -m[0]*m[9]*m[15]  + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
        inv[13] =  m[0]*m[9]*m[14]  - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
        inv[2]  =  m[1]*m[6]*m[15]  - m[1]*m[7]*m[14]  - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7]  - m[13]*m[3]*m[6];
        inv[6]  = -m[0]*m[6]*m[15]  + m[0]*m[7]*m[14]  + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7]  + m[12]*m[3]*m[6];
        inv[10] =  m[0]*m[5]*m[15]  - m[0]*m[7]*m[13]  - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7]  - m[12]*m[3]*m[5];
        inv[14] = -m[0]*m[5]*m[14]  + m[0]*m[6]*m[13]  + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6]  + m[12]*m[2]*m[5];
        inv[3]  = -m[1]*m[6]*m[11]  + m[1]*m[7]*m[10]  + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7]   + m[9]*m[3]*m[6];
        inv[7]  =  m[0]*m[6]*m[11]  - m[0]*m[7]*m[10]  - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7]   - m[8]*m[3]*m[6];
        inv[11] = -m[0]*m[5]*m[11]  + m[0]*m[7]*m[9]   + m[4]*m[1]*m[11] - m[4]*m[3]*m[9]  - m[8]*m[1]*m[7]   + m[8]*m[3]*m[5];
        inv[15] =  m[0]*m[5]*m[10]  - m[0]*m[6]*m[9]   - m[4]*m[1]*m[10] + m[4]*m[2]*m[9]  + m[8]*m[1]*m[6]   - m[8]*m[2]*m[5];
        float det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
        if (std::fabs(det) < 1e-10f) return identity();
        Mat4 r;
        float invDet = 1.0f / det;
        for (int i = 0; i < 16; i++) r.m[i] = inv[i] * invDet;
        return r;
    }
};

// ---- AABB ----
struct AABB {
    Vec3 mn{ 1e30f,  1e30f,  1e30f};
    Vec3 mx{-1e30f, -1e30f, -1e30f};

    AABB() = default;
    AABB(const Vec3& min_, const Vec3& max_) : mn(min_), mx(max_) {}

    bool valid() const { return mn.x <= mx.x && mn.y <= mx.y && mn.z <= mx.z; }
    void reset() { mn = {1e30f, 1e30f, 1e30f}; mx = {-1e30f, -1e30f, -1e30f}; }
    void expand(const Vec3& p) {
        mn = Vec3::vmin(mn, p);
        mx = Vec3::vmax(mx, p);
    }
    void expand(const AABB& b) {
        if (!b.valid()) return;
        mn = Vec3::vmin(mn, b.mn);
        mx = Vec3::vmax(mx, b.mx);
    }
    Vec3 center() const { return (mn + mx) * 0.5f; }
    Vec3 extents() const { return (mx - mn) * 0.5f; }
    bool contains(const Vec3& p) const {
        return p.x >= mn.x && p.x <= mx.x &&
               p.y >= mn.y && p.y <= mx.y &&
               p.z >= mn.z && p.z <= mx.z;
    }
    bool intersects(const AABB& o) const {
        return mn.x <= o.mx.x && mx.x >= o.mn.x &&
               mn.y <= o.mx.y && mx.y >= o.mn.y &&
               mn.z <= o.mx.z && mx.z >= o.mn.z;
    }
    AABB transformed(const Mat4& mat) const {
        if (!valid()) return {};
        Vec3 c = center();
        Vec3 e = extents();
        Vec3 nc = mat.transformPoint(c);
        Vec3 ne(
            std::fabs(mat(0,0))*e.x + std::fabs(mat(1,0))*e.y + std::fabs(mat(2,0))*e.z,
            std::fabs(mat(0,1))*e.x + std::fabs(mat(1,1))*e.y + std::fabs(mat(2,1))*e.z,
            std::fabs(mat(0,2))*e.x + std::fabs(mat(1,2))*e.y + std::fabs(mat(2,2))*e.z
        );
        return {nc - ne, nc + ne};
    }
};

// ---- Frustum (6 inward-facing normalized planes extracted from VP) ----
struct Frustum {
    Vec4 planes[6]; // L, R, B, T, Near, Far

    static Frustum fromVP(const Mat4& vp) {
        Vec4 r0(vp(0,0), vp(1,0), vp(2,0), vp(3,0));
        Vec4 r1(vp(0,1), vp(1,1), vp(2,1), vp(3,1));
        Vec4 r2(vp(0,2), vp(1,2), vp(2,2), vp(3,2));
        Vec4 r3(vp(0,3), vp(1,3), vp(2,3), vp(3,3));
        Frustum f;
        f.planes[0] = r3 + r0; // left
        f.planes[1] = r3 - r0; // right
        f.planes[2] = r3 + r1; // bottom
        f.planes[3] = r3 - r1; // top
        f.planes[4] = r3 + r2; // near
        f.planes[5] = r3 - r2; // far
        for (int i = 0; i < 6; i++) {
            float l = f.planes[i].xyz().len();
            if (l > 1e-6f) f.planes[i] = f.planes[i] * (1.0f / l);
        }
        return f;
    }

    bool intersects(const AABB& b) const {
        if (!b.valid()) return true;
        for (int i = 0; i < 6; i++) {
            const Vec4& p = planes[i];
            float px = (p.x >= 0.0f) ? b.mx.x : b.mn.x;
            float py = (p.y >= 0.0f) ? b.mx.y : b.mn.y;
            float pz = (p.z >= 0.0f) ? b.mx.z : b.mn.z;
            if (p.x * px + p.y * py + p.z * pz + p.w < 0.0f) return false;
        }
        return true;
    }

    bool intersectsSphere(const Vec3& c, float r) const {
        for (int i = 0; i < 6; i++) {
            const Vec4& p = planes[i];
            if (p.x * c.x + p.y * c.y + p.z * c.z + p.w < -r) return false;
        }
        return true;
    }
};

// ---- Ray vs AABB slab test ----
// ro = ray origin, rd = ray direction (need not be unit; t is in units of |rd|).
inline bool rayAABB(const Vec3& ro, const Vec3& rd, const AABB& box,
                    float tMax, float& outT, Vec3& outNormal) {
    float tmin = 0.0f, tmax = tMax;
    Vec3 hitNorm{0, 1, 0};

    auto slab = [&](float o, float d, float mn, float mx, const Vec3& negN, const Vec3& posN) -> bool {
        if (std::fabs(d) < 1e-8f) {
            return (o >= mn && o <= mx);
        }
        float invD = 1.0f / d;
        float t0 = (mn - o) * invD;
        float t1 = (mx - o) * invD;
        Vec3 n0 = negN;
        if (t0 > t1) {
            std::swap(t0, t1);
            n0 = posN;
        }
        if (t0 > tmin) {
            tmin = t0;
            hitNorm = n0;
        }
        if (t1 < tmax) tmax = t1;
        return tmin <= tmax;
    };

    if (!slab(ro.x, rd.x, box.mn.x, box.mx.x, {-1, 0, 0}, {1, 0, 0})) return false;
    if (!slab(ro.y, rd.y, box.mn.y, box.mx.y, {0, -1, 0}, {0, 1, 0})) return false;
    if (!slab(ro.z, rd.z, box.mn.z, box.mx.z, {0, 0, -1}, {0, 0, 1})) return false;
    outT = tmin;
    outNormal = hitNorm;
    return true;
}
