// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Vector2.h"

/// Three-dimensional vector.
struct Vector3
{
    float x;
    float y;
    float z;

    /// Construct intentionally undefined for performance.
    Vector3()
    {
    }
    
    Vector3(const Vector2& vector, float z_) :
        x(vector.x),
        y(vector.y),
        z(z_)
    {
    }

    Vector3(const Vector2& vector) :
        x(vector.x),
        y(vector.y),
        z(0.0f)
    {
    }
    
    Vector3(float x_, float y_, float z_) :
        x(x_),
        y(y_),
        z(z_)
    {
    }

    Vector3(float x_, float y_) :
        x(x_),
        y(y_),
        z(0.0f)
    {
    }
    
    Vector3(const float* data) :
        x(data[0]),
        y(data[1]),
        z(data[2])
    {
    }
    
    Vector3(const std::string& str)
    {
        FromString(str.c_str());
    }
    
    Vector3(const char* str)
    {
        FromString(str);
    }
    
    Vector3& operator = (const Vector3& rhs)
    {
        x = rhs.x;
        y = rhs.y;
        z = rhs.z;
        return *this;
    }
    
    bool operator == (const Vector3& rhs) const { return x == rhs.x && y == rhs.y && z == rhs.z; }
    bool operator != (const Vector3& rhs) const { return !(*this == rhs); }
    Vector3 operator + (const Vector3& rhs) const { return Vector3(x + rhs.x, y + rhs.y, z + rhs.z); }
    Vector3 operator - () const { return Vector3(-x, -y, -z); }
    Vector3 operator - (const Vector3& rhs) const { return Vector3(x - rhs.x, y - rhs.y, z - rhs.z); }
    Vector3 operator * (float rhs) const { return Vector3(x * rhs, y * rhs, z * rhs); }
    Vector3 operator * (const Vector3& rhs) const { return Vector3(x * rhs.x, y * rhs.y, z * rhs.z); }
    Vector3 operator / (float rhs) const { return Vector3(x / rhs, y / rhs, z / rhs); }
    Vector3 operator / (const Vector3& rhs) const { return Vector3(x / rhs.x, y / rhs.y, z / rhs.z); }

    Vector3& operator += (const Vector3& rhs)
    {
        x += rhs.x;
        y += rhs.y;
        z += rhs.z;
        return *this;
    }
    
    Vector3& operator -= (const Vector3& rhs)
    {
        x -= rhs.x;
        y -= rhs.y;
        z -= rhs.z;
        return *this;
    }
    
    Vector3& operator *= (float rhs)
    {
        x *= rhs;
        y *= rhs;
        z *= rhs;
        return *this;
    }
    
    Vector3& operator *= (const Vector3& rhs)
    {
        x *= rhs.x;
        y *= rhs.y;
        z *= rhs.z;
        return *this;
    }
    
    Vector3& operator /= (float rhs)
    {
        float invRhs = 1.0f / rhs;
        x *= invRhs;
        y *= invRhs;
        z *= invRhs;
        return *this;
    }
    
    Vector3& operator /= (const Vector3& rhs)
    {
        x /= rhs.x;
        y /= rhs.y;
        z /= rhs.z;
        return *this;
    }
    
    void Normalize()
    {
        float lenSquared = LengthSquared();
        if (!::Equals(lenSquared, 1.0f) && lenSquared > 0.0f)
        {
            float invLen = 1.0f / sqrtf(lenSquared);
            x *= invLen;
            y *= invLen;
            z *= invLen;
        }
    }
    
    bool FromString(const std::string& str) { return FromString(str.c_str()); }
    bool FromString(const char* string);

    float Length() const { return sqrtf(x * x + y * y + z * z); }
    float LengthSquared() const { return x * x + y * y + z * z; }
    float DotProduct(const Vector3& rhs) const { return x * rhs.x + y * rhs.y + z * rhs.z; }
    float AbsDotProduct(const Vector3& rhs) const { return ::Abs(x * rhs.x) + ::Abs(y * rhs.y) + ::Abs(z * rhs.z); }

    Vector3 CrossProduct(const Vector3& rhs) const
    {
        return Vector3(
            y * rhs.z - z * rhs.y,
            z * rhs.x - x * rhs.z,
            x * rhs.y - y * rhs.x
        );
    }
    
    Vector3 Abs() const { return Vector3(::Abs(x), ::Abs(y), ::Abs(z)); }
    Vector3 Lerp(const Vector3& rhs, float t) const { return *this * (1.0f - t) + rhs * t; }
    bool Equals(const Vector3& rhs, float epsilon = M_EPSILON) const { return ::Equals(x, rhs.x, epsilon) && ::Equals(y, rhs.y, epsilon) && ::Equals(z, rhs.z, epsilon); }
    float Angle(const Vector3& rhs) const { return ::Acos(DotProduct(rhs) / (Length() * rhs.Length() ) ); }
    bool IsNaN() const { return ::IsNaN(x) || ::IsNaN(y) || ::IsNaN(z); }

    Vector3 Normalized() const
    {
        float lenSquared = LengthSquared();
        if (!::Equals(lenSquared, 1.0f) && lenSquared > 0.0f)
        {
            float invLen = 1.0f / sqrtf(lenSquared);
            return *this * invLen;
        }
        else
            return *this;
    }
    
    const float* Data() const { return &x; }
    std::string ToString() const;

    static const Vector3 ZERO;
    static const Vector3 LEFT;
    static const Vector3 RIGHT;
    static const Vector3 UP;
    static const Vector3 DOWN;
    static const Vector3 FORWARD;
    static const Vector3 BACK;
    static const Vector3 ONE;
};

inline Vector3 operator * (float lhs, const Vector3& rhs) { return rhs * lhs; }
