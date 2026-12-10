// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Vector3.h"

/// Four-dimensional vector.
struct Vector4
{
    float x;
    float y;
    float z;
    float w;

    /// Construct intentionally undefined for performance.
    Vector4()
    {
    }
    
    Vector4(const Vector3& vector, float w_) :
        x(vector.x),
        y(vector.y),
        z(vector.z),
        w(w_)
    {
    }
    
    Vector4(float x_, float y_, float z_, float w_) :
        x(x_),
        y(y_),
        z(z_),
        w(w_)
    {
    }
    
    Vector4(const float* data) :
        x(data[0]),
        y(data[1]),
        z(data[2]),
        w(data[3])
    {
    }

    Vector4(const std::string& str)
    {
        FromString(str.c_str());
    }
    
    Vector4(const char* str)
    {
        FromString(str);
    }
    
    bool operator == (const Vector4& rhs) const { return x == rhs.x && y == rhs.y && z == rhs.z && w == rhs.w; }
    bool operator != (const Vector4& rhs) const { return !(*this == rhs); }
    Vector4 operator + (const Vector4& rhs) const { return Vector4(x + rhs.x, y + rhs.y, z + rhs.z, w + rhs.w); }
    Vector4 operator - () const { return Vector4(-x, -y, -z, -w); }
    Vector4 operator - (const Vector4& rhs) const { return Vector4(x - rhs.x, y - rhs.y, z - rhs.z, w - rhs.w); }
    Vector4 operator * (float rhs) const { return Vector4(x * rhs, y * rhs, z * rhs, w * rhs); }
    Vector4 operator * (const Vector4& rhs) const { return Vector4(x * rhs.x, y * rhs.y, z * rhs.z, w * rhs.w); }
    Vector4 operator / (float rhs) const { return Vector4(x / rhs, y / rhs, z / rhs, w / rhs); }
    Vector4 operator / (const Vector4& rhs) const { return Vector4(x / rhs.x, y / rhs.y, z / rhs.z, w / rhs.w); }

    Vector4& operator += (const Vector4& rhs)
    {
        x += rhs.x;
        y += rhs.y;
        z += rhs.z;
        w += rhs.w;
        return *this;
    }
    
    Vector4& operator -= (const Vector4& rhs)
    {
        x -= rhs.x;
        y -= rhs.y;
        z -= rhs.z;
        w -= rhs.w;
        return *this;
    }
    
    Vector4& operator *= (float rhs)
    {
        x *= rhs;
        y *= rhs;
        z *= rhs;
        w *= rhs;
        return *this;
    }
    
    Vector4& operator *= (const Vector4& rhs)
    {
        x *= rhs.x;
        y *= rhs.y;
        z *= rhs.z;
        w *= rhs.w;
        return *this;
    }
    
    Vector4& operator /= (float rhs)
    {
        float invRhs = 1.0f / rhs;
        x *= invRhs;
        y *= invRhs;
        z *= invRhs;
        w *= invRhs;
        return *this;
    }
    
    Vector4& operator /= (const Vector4& rhs)
    {
        x /= rhs.x;
        y /= rhs.y;
        z /= rhs.z;
        w /= rhs.w;
        return *this;
    }
    
    bool FromString(const std::string& str) { return FromString(str.c_str()); }
    bool FromString(const char* string);
    
    float DotProduct(const Vector4& rhs) const { return x * rhs.x + y * rhs.y + z * rhs.z + w * rhs.w; }
    float AbsDotProduct(const Vector4& rhs) const { return ::Abs(x * rhs.x) + ::Abs(y * rhs.y) + ::Abs(z * rhs.z) + ::Abs(w * rhs.w); }
    Vector4 Abs() const { return Vector4(::Abs(x), ::Abs(y), ::Abs(z), ::Abs(w)); }
    Vector4 Lerp(const Vector4& rhs, float t) const { return *this * (1.0f - t) + rhs * t; }
    bool Equals(const Vector4& rhs, float epsilon = M_EPSILON) const { return ::Equals(x, rhs.x, epsilon) && ::Equals(y, rhs.y, epsilon) && ::Equals(z, rhs.z, epsilon) && ::Equals(w, rhs.w, epsilon); }
    bool IsNaN() const { return ::IsNaN(x) || ::IsNaN(y) || ::IsNaN(z) || ::IsNaN(w); }

    const float* Data() const { return &x; }
    std::string ToString() const;

    static const Vector4 ZERO;
    static const Vector4 ONE;
};

inline Vector4 operator * (float lhs, const Vector4& rhs) { return rhs * lhs; }