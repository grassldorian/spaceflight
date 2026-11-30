// AstroCore: double-precision 3D vector, 3x3 matrix and quaternion.
// Kept independent of Unreal so the orbital maths can be tested standalone;
// game code converts to/from FVector3d at the module boundary.
#pragma once

#include <cmath>

namespace astro {

struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    constexpr Vec3d() = default;
    constexpr Vec3d(double inX, double inY, double inZ) : x(inX), y(inY), z(inZ) {}

    constexpr Vec3d operator+(const Vec3d& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3d operator-(const Vec3d& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3d operator-() const { return {-x, -y, -z}; }
    constexpr Vec3d operator*(double s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3d operator/(double s) const { return {x / s, y / s, z / s}; }

    Vec3d& operator+=(const Vec3d& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3d& operator-=(const Vec3d& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3d& operator*=(double s) { x *= s; y *= s; z *= s; return *this; }

    constexpr double LengthSquared() const { return x * x + y * y + z * z; }
    double Length() const { return std::sqrt(LengthSquared()); }

    // Returns the zero vector for a zero-length input.
    Vec3d Normalized() const {
        const double len = Length();
        return len > 0.0 ? *this / len : Vec3d{};
    }
};

constexpr Vec3d operator*(double s, const Vec3d& v) { return v * s; }

constexpr double Dot(const Vec3d& a, const Vec3d& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

constexpr Vec3d Cross(const Vec3d& a, const Vec3d& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline double Distance(const Vec3d& a, const Vec3d& b) { return (a - b).Length(); }

// Angle between two vectors in [0, pi], accurate for small and near-pi angles.
inline double AngleBetween(const Vec3d& a, const Vec3d& b) {
    return std::atan2(Cross(a, b).Length(), Dot(a, b));
}

// Row-major 3x3 matrix. Rotation helpers build *active* right-handed rotations
// (they rotate vectors counter-clockwise about the axis).
struct Mat3d {
    double m[3][3] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};

    static Mat3d Identity() { return Mat3d{}; }

    static Mat3d RotationX(double angle) {
        const double c = std::cos(angle), s = std::sin(angle);
        Mat3d r;
        r.m[1][1] = c; r.m[1][2] = -s;
        r.m[2][1] = s; r.m[2][2] = c;
        return r;
    }

    static Mat3d RotationY(double angle) {
        const double c = std::cos(angle), s = std::sin(angle);
        Mat3d r;
        r.m[0][0] = c;  r.m[0][2] = s;
        r.m[2][0] = -s; r.m[2][2] = c;
        return r;
    }

    static Mat3d RotationZ(double angle) {
        const double c = std::cos(angle), s = std::sin(angle);
        Mat3d r;
        r.m[0][0] = c; r.m[0][1] = -s;
        r.m[1][0] = s; r.m[1][1] = c;
        return r;
    }

    static Mat3d FromColumns(const Vec3d& c0, const Vec3d& c1, const Vec3d& c2) {
        Mat3d r;
        r.m[0][0] = c0.x; r.m[0][1] = c1.x; r.m[0][2] = c2.x;
        r.m[1][0] = c0.y; r.m[1][1] = c1.y; r.m[1][2] = c2.y;
        r.m[2][0] = c0.z; r.m[2][1] = c1.z; r.m[2][2] = c2.z;
        return r;
    }

    Vec3d Column(int c) const { return {m[0][c], m[1][c], m[2][c]}; }

    Vec3d operator*(const Vec3d& v) const {
        return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
                m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
    }

    Mat3d operator*(const Mat3d& o) const {
        Mat3d r;
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                r.m[row][col] = m[row][0] * o.m[0][col] + m[row][1] * o.m[1][col] + m[row][2] * o.m[2][col];
            }
        }
        return r;
    }

    Mat3d Transposed() const {
        Mat3d r;
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                r.m[row][col] = m[col][row];
            }
        }
        return r;
    }
};

// Unit quaternion (w + xi + yj + zk) for orientations.
struct Quatd {
    double w = 1.0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    constexpr Quatd() = default;
    constexpr Quatd(double inW, double inX, double inY, double inZ) : w(inW), x(inX), y(inY), z(inZ) {}

    static Quatd FromAxisAngle(const Vec3d& axis, double angle) {
        const Vec3d n = axis.Normalized();
        const double s = std::sin(0.5 * angle);
        return {std::cos(0.5 * angle), n.x * s, n.y * s, n.z * s};
    }

    // Converts a proper rotation matrix to a quaternion (Shepperd's method).
    static Quatd FromMatrix(const Mat3d& r) {
        const double trace = r.m[0][0] + r.m[1][1] + r.m[2][2];
        Quatd q;
        if (trace > 0.0) {
            const double s = 2.0 * std::sqrt(trace + 1.0);
            q.w = 0.25 * s;
            q.x = (r.m[2][1] - r.m[1][2]) / s;
            q.y = (r.m[0][2] - r.m[2][0]) / s;
            q.z = (r.m[1][0] - r.m[0][1]) / s;
        } else if (r.m[0][0] > r.m[1][1] && r.m[0][0] > r.m[2][2]) {
            const double s = 2.0 * std::sqrt(1.0 + r.m[0][0] - r.m[1][1] - r.m[2][2]);
            q.w = (r.m[2][1] - r.m[1][2]) / s;
            q.x = 0.25 * s;
            q.y = (r.m[0][1] + r.m[1][0]) / s;
            q.z = (r.m[0][2] + r.m[2][0]) / s;
        } else if (r.m[1][1] > r.m[2][2]) {
            const double s = 2.0 * std::sqrt(1.0 + r.m[1][1] - r.m[0][0] - r.m[2][2]);
            q.w = (r.m[0][2] - r.m[2][0]) / s;
            q.x = (r.m[0][1] + r.m[1][0]) / s;
            q.y = 0.25 * s;
            q.z = (r.m[1][2] + r.m[2][1]) / s;
        } else {
            const double s = 2.0 * std::sqrt(1.0 + r.m[2][2] - r.m[0][0] - r.m[1][1]);
            q.w = (r.m[1][0] - r.m[0][1]) / s;
            q.x = (r.m[0][2] + r.m[2][0]) / s;
            q.y = (r.m[1][2] + r.m[2][1]) / s;
            q.z = 0.25 * s;
        }
        return q.Normalized();
    }

    Quatd operator*(const Quatd& o) const {
        return {w * o.w - x * o.x - y * o.y - z * o.z,
                w * o.x + x * o.w + y * o.z - z * o.y,
                w * o.y - x * o.z + y * o.w + z * o.x,
                w * o.z + x * o.y - y * o.x + z * o.w};
    }

    constexpr Quatd Conjugate() const { return {w, -x, -y, -z}; }

    Quatd Normalized() const {
        const double len = std::sqrt(w * w + x * x + y * y + z * z);
        return len > 0.0 ? Quatd{w / len, x / len, y / len, z / len} : Quatd{};
    }

    Vec3d Rotate(const Vec3d& v) const {
        const Vec3d u{x, y, z};
        const Vec3d t = 2.0 * Cross(u, v);
        return v + w * t + Cross(u, t);
    }

    Mat3d ToMatrix() const {
        return Mat3d::FromColumns(Rotate({1.0, 0.0, 0.0}), Rotate({0.0, 1.0, 0.0}), Rotate({0.0, 0.0, 1.0}));
    }
};

}  // namespace astro
