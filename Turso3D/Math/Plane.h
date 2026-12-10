// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Matrix3x4.h"

/// Three-dimensional plane represented with normal and intercept parameter.
struct Plane
{
    Vector3 normal;
    /// Absolute value of the normal, cached for fast bounding box tests.
    Vector3 absNormal;
    /// Negative of the plane's distance from the origin along the normal.
    float d;

    /// Construct intentionally undefined for performance.
    Plane()
    {
    }
    
    Plane(const Vector3& v0, const Vector3& v1, const Vector3& v2)
    {
        Define(v0, v1, v2);
    }
    
    Plane(const Vector3& normal, const Vector3& point)
    {
        Define(normal, point);
    }
    
    Plane(const Vector4& plane)
    {
        Define(plane);
    }
    
    /// Define from three points. The normal is (v1 - v0) x (v2 - v0), normalized.
    void Define(const Vector3& v0, const Vector3& v1, const Vector3& v2)
    {
        Vector3 dist1 = v1 - v0;
        Vector3 dist2 = v2 - v0;
        
        Define(dist1.CrossProduct(dist2), v0);
    }

    void Define(const Vector3& normal_, const Vector3& point)
    {
        normal = normal_.Normalized();
        absNormal = normal.Abs();
        d = -normal.DotProduct(point);
    }
    
    /// Define from a normal (xyz) and d (w) packed in a vector. The normal is not normalized.
    void Define(const Vector4& plane)
    {
        normal = Vector3(plane.x, plane.y, plane.z);
        absNormal = normal.Abs();
        d = plane.w;
    }
    
    void Transform(const Matrix3& transform);
    void Transform(const Matrix3x4& transform);
    void Transform(const Matrix4& transform);

    /// Project a point onto the plane.
    Vector3 Project(const Vector3& point) const { return point - normal * (normal.DotProduct(point) + d); }
    /// Return signed distance to a point, positive on the side the normal points to.
    float Distance(const Vector3& point) const { return normal.DotProduct(point) + d; }
    /// Reflect a direction vector by the plane.
    Vector3 Reflect(const Vector3& direction) const { return direction - (2.0f * normal.DotProduct(direction) * normal); }
    /// Return a transform matrix that mirrors points by the plane.
    Matrix3x4 ReflectionMatrix() const;
    Plane Transformed(const Matrix3& transform) const;
    Plane Transformed(const Matrix3x4& transform) const;
    Plane Transformed(const Matrix4& transform) const;
    /// Return normal (xyz) and d (w) packed in a vector, for example for use as a shader clip plane.
    Vector4 ToVector4() const { return Vector4(normal, d); }
};
