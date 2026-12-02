// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "BoundingBox.h"

struct Frustum;

/// Bounding sphere in 3-dimensional space.
struct Sphere
{
    Vector3 center;
    float radius;

    Sphere() :
        center(Vector3::ZERO),
        radius(-M_MAX_FLOAT)
    {
    }
    
    Sphere(const Vector3& center_, float radius_) :
        center(center_),
        radius(radius_)
    {
    }
    
    Sphere(const Vector3* vertices, size_t count)
    {
        Define(vertices, count);
    }
    
    Sphere(const BoundingBox& box)
    {
        Define(box);
    }
    
    Sphere(const Frustum& frustum)
    {
        Define(frustum);
    }
    
    bool operator == (const Sphere& rhs) const { return center == rhs.center && radius == rhs.radius; }
    bool operator != (const Sphere& rhs) const { return !(*this == rhs); }

    void Define(const Sphere& sphere)
    {
        center = sphere.center;
        radius = sphere.radius;
    }
    
    void Define(const Vector3& center_, float radius_)
    {
        center = center_;
        radius = radius_;
    }
    
    void Define(const Vector3* vertices, size_t count);
    void Define(const BoundingBox& box);
    void Define(const Frustum& frustum);

    void Merge(const Vector3& point)
    {
        // If undefined, set initial dimensions
        if (!IsDefined())
        {
            center = point;
            radius = 0.0f;
            return;
        }
        
        Vector3 offset = point - center;
        float dist = offset.Length();
        
        if (dist > radius)
        {
            float half = (dist - radius) * 0.5f;
            radius += half;
            center += (half / dist) * offset;
        }
    }
    
    /// Set to an undefined state, so that the next merge defines the sphere.
    void Undefine() { radius = -M_MAX_FLOAT; }

    void Merge(const Vector3* vertices, size_t count);
    void Merge(const BoundingBox& box);
    void Merge(const Frustum& frustum);
    void Merge(const Sphere& sphere);
    
    bool IsDefined() const { return radius >= 0.0f; }

    /// Return a point on the surface relative to the center, from spherical angles in degrees. Theta is the angle around the Y axis and phi the angle from the positive Y axis.
    Vector3 LocalPoint(float theta, float phi) const;
    /// Return a point on the surface in world space, from spherical angles in degrees.
    Vector3 Point(float theta, float phi) const { return center + LocalPoint(theta, phi); }

    Intersection IsInside(const Vector3& point) const
    {
        float distSquared = (point - center).LengthSquared();

        return distSquared >= radius * radius ? OUTSIDE : INSIDE;
    }
    
    Intersection IsInside(const Sphere& sphere) const
    {
        float dist = (sphere.center - center).Length();
        if (dist >= sphere.radius + radius)
            return OUTSIDE;
        else if (dist + sphere.radius < radius)
            return INSIDE;
        else
            return INTERSECTS;
    }
    
    /// Test if another sphere is inside or outside. Does not distinguish intersection from being inside, which is faster to compute. The other IsInsideFast functions are similar.
    Intersection IsInsideFast(const Sphere& sphere) const
    {
        float distSquared = (sphere.center - center).LengthSquared();
        float combined = sphere.radius + radius;
        
        return distSquared >= combined * combined ? OUTSIDE : INSIDE;
    }
    
    Intersection IsInside(const BoundingBox& box) const
    {
        float radiusSquared = radius * radius;
        
        Vector3 closest(
            Clamp(center.x, box.min.x, box.max.x),
            Clamp(center.y, box.min.y, box.max.y),
            Clamp(center.z, box.min.z, box.max.z)
        );

        if ((closest - center).LengthSquared() >= radiusSquared)
            return OUTSIDE;

        Vector3 min = (box.min - center).Abs();
        Vector3 max = (box.max - center).Abs();

        Vector3 furthest(
            Max(min.x, max.x),
            Max(min.y, max.y),
            Max(min.z, max.z)
        );

        return furthest.LengthSquared() >= radiusSquared ? INTERSECTS : INSIDE;
    }

    Intersection IsInsideFast(const BoundingBox& box) const
    {
        float radiusSquared = radius * radius;

        Vector3 closest(
            Clamp(center.x, box.min.x, box.max.x),
            Clamp(center.y, box.min.y, box.max.y),
            Clamp(center.z, box.min.z, box.max.z)
        );

        return ((closest - center).LengthSquared() >= radiusSquared) ? OUTSIDE : INSIDE;
    }

    /// Return distance from the surface to a point, or 0 if the point is inside.
    float Distance(const Vector3& point) const { return Max((point - center).Length() - radius, 0.0f); }
};
