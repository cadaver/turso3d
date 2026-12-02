// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Matrix3.h"

/// Rotation represented as a four-dimensional normalized vector.
struct Quaternion
{
    float w;
    float x;
    float y;
    float z;

    /// Construct intentionally undefined for performance.
    Quaternion()
    {
    }
    
    Quaternion(float w_, float x_, float y_, float z_) :
        w(w_),
        x(x_),
        y(y_),
        z(z_)
    {
    }
    
    Quaternion(const float* data) :
        w(data[0]),
        x(data[1]),
        y(data[2]),
        z(data[3])
    {
    }
    
    Quaternion(float angle, const Vector3& axis)
    {
        FromAngleAxis(angle, axis);
    }
    
    Quaternion(float x, float y, float z)
    {
        FromEulerAngles(x, y, z);
    }
    
    Quaternion(const Vector3& start, const Vector3& end)
    {
        FromRotationTo(start, end);
    }

    Quaternion(const Vector3& xAxis, const Vector3& yAxis, const Vector3& zAxis)
    {
        FromAxes(xAxis, yAxis, zAxis);
    }

    Quaternion(const Matrix3& matrix)
    {
        FromRotationMatrix(matrix);
    }
    
    Quaternion(const std::string& str)
    {
        FromString(str.c_str());
    }
    
    Quaternion(const char* str)
    {
        FromString(str);
    }

    Quaternion& operator += (const Quaternion& rhs)
    {
        w += rhs.w;
        x += rhs.x;
        y += rhs.y;
        z += rhs.z;
        return *this;
    }
  
    Quaternion& operator *= (float rhs)
    {
        w *= rhs;
        x *= rhs;
        y *= rhs;
        z *= rhs;
        return *this;
    }
    
    bool operator == (const Quaternion& rhs) const { return w == rhs.w && x == rhs.x && y == rhs.y && z == rhs.z; }
    bool operator != (const Quaternion& rhs) const { return !(*this == rhs); }
    Quaternion operator * (float rhs) const { return Quaternion(w * rhs, x * rhs, y * rhs, z * rhs); }
    Quaternion operator - () const { return Quaternion(-w, -x, -y, -z); }
    Quaternion operator + (const Quaternion& rhs) const { return Quaternion(w + rhs.w, x + rhs.x, y + rhs.y, z + rhs.z); }
    Quaternion operator - (const Quaternion& rhs) const { return Quaternion(w - rhs.w, x - rhs.x, y - rhs.y, z - rhs.z); }
    
    Quaternion operator * (const Quaternion& rhs) const
    {
        return Quaternion(
            w * rhs.w - x * rhs.x - y * rhs.y - z * rhs.z,
            w * rhs.x + x * rhs.w + y * rhs.z - z * rhs.y,
            w * rhs.y + y * rhs.w + z * rhs.x - x * rhs.z,
            w * rhs.z + z * rhs.w + x * rhs.y - y * rhs.x
        );
    }

    Vector3 operator * (const Vector3& rhs) const
    {
        Vector3 qVec(x, y, z);
        Vector3 cross1(qVec.CrossProduct(rhs));
        Vector3 cross2(qVec.CrossProduct(cross1));
        
        return rhs + 2.0f * (cross1 * w + cross2);
    }
    
    /// Define from an angle in degrees and a rotation axis.
    void FromAngleAxis(float angle, const Vector3& axis);
    /// Define from Euler angles in degrees. Rotation order is Z first, then X, then Y.
    void FromEulerAngles(float x, float y, float z);
    /// Define as the shortest rotation from one direction to another.
    void FromRotationTo(const Vector3& start, const Vector3& end);
    /// Define from orthonormal axes of the rotated coordinate system.
    void FromAxes(const Vector3& xAxis, const Vector3& yAxis, const Vector3& zAxis);
    void FromRotationMatrix(const Matrix3& matrix);
    /// Define as a rotation that orients the forward (Z) axis to a direction, while keeping the Y axis as close to the up vector as possible. Return false and leave unchanged if the result would be invalid.
    bool FromLookRotation(const Vector3& direction, const Vector3& up = Vector3::UP);
    /// Parse from 3 space-separated Euler angles, or 4 space-separated components in WXYZ order. Return true on success.
    bool FromString(const std::string& str) { return FromString(str.c_str()); }
    /// Parse from 3 space-separated Euler angles, or 4 space-separated components in WXYZ order. Return true on success.
    bool FromString(const char* string);

    void Normalize()
    {
        float lenSquared = LengthSquared();
        if (!::Equals(lenSquared, 1.0f) && lenSquared > 0.0f)
        {
            float invLen = 1.0f / sqrtf(lenSquared);
            w *= invLen;
            x *= invLen;
            y *= invLen;
            z *= invLen;
        }
    }
    
    Quaternion Normalized() const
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
    
    Quaternion Inverse() const
    {
        float lenSquared = LengthSquared();
        if (lenSquared == 1.0f)
            return Conjugate();
        else if (lenSquared >= M_EPSILON)
            return Conjugate() * (1.0f / lenSquared);
        else
            return IDENTITY;
    }
    
    float LengthSquared() const { return w * w + x * x + y * y + z * z; }
    float DotProduct(const Quaternion& rhs) const { return w * rhs.w + x * rhs.x + y * rhs.y + z * rhs.z; }
    bool Equals(const Quaternion& rhs, float epsilon = M_EPSILON) const { return ::Equals(w, rhs.w, epsilon) && ::Equals(x, rhs.x, epsilon) && ::Equals(y, rhs.y, epsilon) && ::Equals(z, rhs.z, epsilon); }
    bool IsNaN() const { return ::IsNaN(w) || ::IsNaN(x) || ::IsNaN(y) || ::IsNaN(z); }
    Quaternion Conjugate() const { return Quaternion(w, -x, -y, -z); }
    
    /// Return Euler angles in degrees. Rotation order is Z first, then X, then Y.
    Vector3 EulerAngles() const;
    /// Return rotation around the Y axis in degrees.
    float YawAngle() const;
    /// Return rotation around the X axis in degrees.
    float PitchAngle() const;
    /// Return rotation around the Z axis in degrees.
    float RollAngle() const;

    Matrix3 RotationMatrix() const
    {
        return Matrix3(
            1.0f - 2.0f * y * y - 2.0f * z * z,
            2.0f * x * y - 2.0f * w * z,
            2.0f * x * z + 2.0f * w * y,
            2.0f * x * y + 2.0f * w * z,
            1.0f - 2.0f * x * x - 2.0f * z * z,
            2.0f * y * z - 2.0f * w * x,
            2.0f * x * z - 2.0f * w * y,
            2.0f * y * z + 2.0f * w * x,
            1.0f - 2.0f * x * x - 2.0f * y * y
        );
    }

    /// Spherical interpolation along the shortest path.
    Quaternion Slerp(Quaternion rhs, float t) const;
    /// Normalized linear interpolation. Faster than Slerp(), but does not have constant angular velocity.
    Quaternion Nlerp(Quaternion rhs, float t, bool shortestPath = false) const;
    const float* Data() const { return &w; }
    std::string ToString() const;

    static const Quaternion IDENTITY;
};
