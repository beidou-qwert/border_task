// ============================================================================
//  math3d.h — 最小 3D 数学库（列主序，右手系，与 OpenGL 内存布局一致）
//  仅实现渲染/物理当前必需的算子，后续按需扩展。
// ============================================================================
#pragma once
#include <cmath>

namespace bt {

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;

    Vec3() {}
    Vec3(float X, float Y, float Z) : x(X), y(Y), z(Z) {}

    Vec3 operator+(const Vec3 &o) const { return Vec3(x + o.x, y + o.y, z + o.z); }
    Vec3 operator-(const Vec3 &o) const { return Vec3(x - o.x, y - o.y, z - o.z); }
    Vec3 operator-() const              { return Vec3(-x, -y, -z); }
    Vec3 operator*(float s) const       { return Vec3(x * s, y * s, z * s); }

    Vec3 &operator+=(const Vec3 &o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3 &operator-=(const Vec3 &o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3 &operator*=(float s)       { x *= s; y *= s; z *= s; return *this; }

    float length() const    { return std::sqrt(x * x + y * y + z * z); }
    float lengthSq() const  { return x * x + y * y + z * z; }

    Vec3 normalized() const {
        float l = length();
        return (l > 1e-6f) ? Vec3(x / l, y / l, z / l) : Vec3();
    }
};

inline float dot(const Vec3 &a, const Vec3 &b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 cross(const Vec3 &a, const Vec3 &b) {
    return Vec3(a.y * b.z - a.z * b.y,
                a.z * b.x - a.x * b.z,
                a.x * b.y - a.y * b.x);
}

inline Vec3 lerp(const Vec3 &a, const Vec3 &b, float t) {
    return a + (b - a) * t;
}

// 列主序 4x4：m[col * 4 + row]
struct Mat4 {
    float m[16];

    Mat4() { identity(); }

    void identity() {
        for (int i = 0; i < 16; ++i) m[i] = 0.0f;
        m[0] = m[5] = m[10] = m[15] = 1.0f;
    }

    static Mat4 perspective(float fovYRad, float aspect, float zNear, float zFar) {
        Mat4 r;
        float t = std::tan(fovYRad * 0.5f);
        for (int i = 0; i < 16; ++i) r.m[i] = 0.0f;
        r.m[0]  = 1.0f / (aspect * t);
        r.m[5]  = 1.0f / t;
        r.m[10] = (zFar + zNear) / (zNear - zFar);
        r.m[11] = -1.0f;
        r.m[14] = (2.0f * zFar * zNear) / (zNear - zFar);
        return r;
    }

    static Mat4 lookAt(const Vec3 &eye, const Vec3 &center, const Vec3 &up) {
        Vec3 f = (center - eye).normalized();
        Vec3 s = cross(f, up).normalized();
        Vec3 u = cross(s, f);

        Mat4 r;
        r.m[0] = s.x;  r.m[4] = s.y;  r.m[8]  = s.z;
        r.m[1] = u.x;  r.m[5] = u.y;  r.m[9]  = u.z;
        r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
        r.m[3] = 0.0f; r.m[7] = 0.0f; r.m[11] = 0.0f;
        r.m[12] = -dot(s, eye);
        r.m[13] = -dot(u, eye);
        r.m[14] =  dot(f, eye);
        r.m[15] =  1.0f;
        return r;
    }

    // ---- 常用变换（模型矩阵用；列主序，与 m[col*4+row] 一致）----
    static Mat4 translation(const Vec3 &t) {
        Mat4 r;
        r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z;
        return r;
    }

    static Mat4 scaling(const Vec3 &s) {
        Mat4 r;
        r.m[0] = s.x; r.m[5] = s.y; r.m[10] = s.z;
        return r;
    }

    static Mat4 scaling(float s) { return scaling(Vec3(s, s, s)); }

    static Mat4 rotationX(float rad) {
        const float c = std::cos(rad), s = std::sin(rad);
        Mat4 r;
        r.m[5] = c;  r.m[9] = -s;
        r.m[6] = s;  r.m[10] = c;
        return r;
    }

    static Mat4 rotationY(float rad) {
        const float c = std::cos(rad), s = std::sin(rad);
        Mat4 r;
        r.m[0] = c;  r.m[8]  = s;
        r.m[2] = -s; r.m[10] = c;
        return r;
    }

    static Mat4 rotationZ(float rad) {
        const float c = std::cos(rad), s = std::sin(rad);
        Mat4 r;
        r.m[0] = c;  r.m[4] = -s;
        r.m[1] = s;  r.m[5] = c;
        return r;
    }

    // 变换点（含平移）
    Vec3 transformPoint(const Vec3 &p) const {
        return Vec3(m[0] * p.x + m[4] * p.y + m[8]  * p.z + m[12],
                    m[1] * p.x + m[5] * p.y + m[9]  * p.z + m[13],
                    m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]);
    }

    // 变换方向（忽略平移）
    Vec3 transformDirection(const Vec3 &d) const {
        return Vec3(m[0] * d.x + m[4] * d.y + m[8]  * d.z,
                    m[1] * d.x + m[5] * d.y + m[9]  * d.z,
                    m[2] * d.x + m[6] * d.y + m[10] * d.z);
    }

    Mat4 operator*(const Mat4 &o) const {
        Mat4 r;
        for (int c = 0; c < 4; ++c) {
            for (int row = 0; row < 4; ++row) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k)
                    sum += m[k * 4 + row] * o.m[c * 4 + k];
                r.m[c * 4 + row] = sum;
            }
        }
        return r;
    }
};

} // namespace bt
