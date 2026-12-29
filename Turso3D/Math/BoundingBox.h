// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Vector3.h"

struct Frustum;
struct Matrix3;
struct Matrix4;
struct Matrix3x4;
struct Polyhedron;
struct Sphere;

/// 3-dimensional axis aligned bounding box.
struct BoundingBox
{
    Vector3 min;
    Vector3 max;

    BoundingBox() :
        min(Vector3(M_MAX_FLOAT, M_MAX_FLOAT, M_MAX_FLOAT)),
        max(Vector3(-M_MAX_FLOAT, -M_MAX_FLOAT, -M_MAX_FLOAT))
    {
    }

    BoundingBox(const Vector3& min_, const Vector3& max_) :
        min(min_),
        max(max_)
    {
    }
    
    BoundingBox(float min_, float max_) :
        min(Vector3(min_, min_, min_)),
        max(Vector3(max_, max_, max_))
    {
    }
    
    BoundingBox(const Vector3* vertices, size_t count)
    {
        Define(vertices, count);
    }

    explicit BoundingBox(const Frustum& frustum)
    {
        Define(frustum);
    }

    BoundingBox(const Polyhedron& poly)
    {
        Define(poly);
    }

    explicit BoundingBox(const Sphere& sphere)
    {
        Define(sphere);
    }
    
    BoundingBox(const std::string& str)
    {
        FromString(str.c_str());
    }
    
    BoundingBox(const char* str)
    {
        FromString(str);
    }

    bool operator == (const BoundingBox& rhs) const { return min == rhs.min && max == rhs.max; }
    bool operator != (const BoundingBox& rhs) const { return !(*this == rhs); }

    void Define(const BoundingBox& box)
    {
        min = box.min;
        max = box.max;
    }

    void Define(const Vector3& min_, const Vector3& max_)
    {
        min = min_;
        max = max_;
    }
    
    void Define(float min_, float max_)
    {
        min = Vector3(min_, min_, min_);
        max = Vector3(max_, max_, max_);
    }
    
    void Define(const Vector3& point)
    {
        min = max = point;
    }
    
    void Merge(const Vector3& point)
    {
        // If undefined, set initial dimensions
        if (!IsDefined())
        {
            min = max = point;
            return;
        }
        
        if (point.x < min.x)
            min.x = point.x;
        if (point.y < min.y)
            min.y = point.y;
        if (point.z < min.z)
            min.z = point.z;
        if (point.x > max.x)
            max.x = point.x;
        if (point.y > max.y)
            max.y = point.y;
        if (point.z > max.z)
            max.z = point.z;
    }

    void Merge(const BoundingBox& box)
    {
        if (min.x > max.x)
        {
            min = box.min;
            max = box.max;
            return;
        }
    
        if (box.min.x < min.x)
            min.x = box.min.x;
        if (box.min.y < min.y)
            min.y = box.min.y;
        if (box.min.z < min.z)
            min.z = box.min.z;
        if (box.max.x > max.x)
            max.x = box.max.x;
        if (box.max.y > max.y)
            max.y = box.max.y;
        if (box.max.z > max.z)
            max.z = box.max.z;
    }
    
    /// Set to an undefined state, so that the next merge defines the box.
    void Undefine()
    {
        min = Vector3(M_MAX_FLOAT, M_MAX_FLOAT, M_MAX_FLOAT);
        max = -min;
    }
    
    void Define(const Vector3* vertices, size_t count);
    void Define(const Frustum& frustum);
    void Define(const Polyhedron& poly);
    void Define(const Sphere& sphere);
    void Merge(const Vector3* vertices, size_t count);
    void Merge(const Frustum& frustum);
    void Merge(const Polyhedron& poly);
    void Merge(const Sphere& sphere);
    /// Clip to the intersection with another box. The boxes should intersect, otherwise the result is not meaningful.
    void Clip(const BoundingBox& box);
    /// Transform and recalculate as an axis-aligned box enclosing the transformed box.
    void Transform(const Matrix3& transform);
    /// Transform and recalculate as an axis-aligned box enclosing the transformed box.
    void Transform(const Matrix3x4& transform);
    /// Parse from 6 space-separated values (min xyz, max xyz). Return true on success.
    bool FromString(const std::string& str) { return FromString(str.c_str()); }
    /// Parse from 6 space-separated values (min xyz, max xyz). Return true on success.
    bool FromString(const char* string);

    bool IsDefined() const { return (min.x <= max.x); }
    Vector3 Center() const { return (max + min) * 0.5f; }
    Vector3 Size() const { return max - min; }
    Vector3 HalfSize() const { return (max - min) * 0.5f; }
    bool Equals(const BoundingBox& box, float epsilon = M_EPSILON) const { return min.Equals(box.min, epsilon) && max.Equals(box.max, epsilon); }

    Intersection IsInside(const Vector3& point) const
    {
        if (point.x < min.x || point.x > max.x || point.y < min.y || point.y > max.y ||
            point.z < min.z || point.z > max.z)
            return OUTSIDE;
        else
            return INSIDE;
    }
    
    Intersection IsInside(const BoundingBox& box) const
    {
        if (box.max.x < min.x || box.min.x > max.x || box.max.y < min.y || box.min.y > max.y ||
            box.max.z < min.z || box.min.z > max.z)
            return OUTSIDE;
        else if (box.min.x < min.x || box.max.x > max.x || box.min.y < min.y || box.max.y > max.y ||
            box.min.z < min.z || box.max.z > max.z)
            return INTERSECTS;
        else
            return INSIDE;
    }
    
    Intersection IsInsideFast(const BoundingBox& box) const
    {
        if (box.max.x < min.x || box.min.x > max.x || box.max.y < min.y || box.min.y > max.y ||
            box.max.z < min.z || box.min.z > max.z)
            return OUTSIDE;
        else
            return INSIDE;
    }
    
    Intersection IsInside(const Sphere& sphere) const;
    Intersection IsInsideFast(const Sphere& sphere) const;

    /// Return distance from the box to a point, or 0 if the point is inside.
    float Distance(const Vector3 & point) const
    {
        Vector3 closest(
            Max(Min(point.x, max.x), min.x),
            Max(Min(point.y, max.y), min.y),
            Max(Min(point.z, max.z), min.z)
        );
        
        return sqrtf((point.x - closest.x) * (point.x - closest.x) + (point.y - closest.y) * (point.y - closest.y) + (point.z - closest.z) * (point.z - closest.z));
    }
    
    BoundingBox Transformed(const Matrix3& transform) const;
    BoundingBox Transformed(const Matrix3x4& transform) const;

    /// Return min and max of the box projected onto an axis.
    std::pair<float, float> Projected(const Vector3& axis) const
    {
        Vector3 center = Center();
        Vector3 edge = max - center;

        float centerProj = axis.DotProduct(center);
        float edgeProj = Abs(axis.Abs().DotProduct(edge));

        return std::make_pair(centerProj - edgeProj, centerProj + edgeProj);
    }
    
    /// Return min and max 2D coordinates after projection transform.
    std::pair<Vector2, Vector2> Projected(const Matrix4& projection) const;

    std::string ToString() const;
};
