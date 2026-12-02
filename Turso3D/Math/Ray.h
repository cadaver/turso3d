// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Matrix3x4.h"

struct BoundingBox;
struct Frustum;
struct Plane;
struct Sphere;

/// A ray in 3-dimensional space.
struct Ray
{
    Vector3 origin;
    Vector3 direction;

    Ray()
    {
    }

    Ray(const Vector3& origin, const Vector3& direction)
    {
        Define(origin, direction);
    }
    
    Ray& operator = (const Ray& rhs)
    {
        origin = rhs.origin;
        direction = rhs.direction;
        return *this;
    }
    
    bool operator == (const Ray& rhs) const { return origin == rhs.origin && direction == rhs.direction; }
    bool operator != (const Ray& rhs) const { return !(*this == rhs); }

    void Define(const Vector3& origin_, const Vector3& direction_)
    {
        origin = origin_;
        direction = direction_.Normalized();
    }
    
    Vector3 Project(const Vector3& point) const
    {
        Vector3 offset = point - origin;
        return origin + offset.DotProduct(direction) * direction;
    }

    float Distance(const Vector3& point) const
    {
        Vector3 projected = Project(point);
        return (point - projected).Length();
    }

    bool Equals(const Ray& ray) const { return origin.Equals(ray.origin) && direction.Equals(ray.direction); }

    /// Return the point on this ray closest to another ray.
    Vector3 ClosestPoint(const Ray& ray) const;
    /// Return hit distance to a plane, or M_MAX_FLOAT if no hit. The HitDistance functions return M_MAX_FLOAT on no hit.
    float HitDistance(const Plane& plane) const;
    /// Return hit distance to a bounding box, or 0 if the origin is inside.
    float HitDistance(const BoundingBox& box) const;
    /// Return hit distance to a frustum. If solidInside is true, an origin inside the frustum returns 0, otherwise the distance to the exit point.
    float HitDistance(const Frustum& frustum, bool solidInside = true) const;
    /// Return hit distance to a sphere, or 0 if the origin is inside.
    float HitDistance(const Sphere& sphere) const;
    /// Return hit distance to a triangle, and optionally its normal. Backfacing triangles are not hit.
    float HitDistance(const Vector3& v0, const Vector3& v1, const Vector3& v2, Vector3* outNormal = nullptr) const;
    /// Return hit distance to non-indexed triangle list geometry. Vertex position is assumed to be at the start of each vertex.
    float HitDistance(const void* vertexData, uint32_t vertexSize, size_t vertexStart, size_t vertexCount, Vector3* outNormal = nullptr) const;
    /// Return hit distance to indexed triangle list geometry. Vertex position is assumed to be at the start of each vertex. Index size is 2 or 4 bytes.
    float HitDistance(const void* vertexData, uint32_t vertexSize, const void* indexData, size_t indexSize, size_t indexStart, size_t indexCount, Vector3* outNormal = nullptr) const;
    /// Return whether the ray origin is inside closed non-indexed triangle list geometry.
    bool InsideGeometry(const void* vertexData, uint32_t vertexSize, size_t vertexStart, size_t vertexCount) const;
    /// Return whether the ray origin is inside closed indexed triangle list geometry.
    bool InsideGeometry(const void* vertexData, uint32_t vertexSize, const void* indexData, size_t indexSize, size_t indexStart, size_t indexCount) const;
    Ray Transformed(const Matrix3x4& transform) const;
};
