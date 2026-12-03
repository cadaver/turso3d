// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Plane.h"
#include "Sphere.h"

enum FrustumPlane
{
    PLANE_NEAR = 0,
    PLANE_LEFT,
    PLANE_RIGHT,
    PLANE_UP,
    PLANE_DOWN,
    PLANE_FAR,
};

static const size_t NUM_FRUSTUM_PLANES = 6;
static const size_t NUM_FRUSTUM_VERTICES = 8;

/// %Camera view bounding volume with six planes.
struct Frustum
{
    /// Planes with normals pointing inward.
    Plane planes[NUM_FRUSTUM_PLANES];
    /// Corner vertices; near plane first, then far plane.
    Vector3 vertices[NUM_FRUSTUM_VERTICES];

    Frustum();

    /// Define a perspective frustum. Vertical field of view is in degrees.
    void Define(float fov, float aspectRatio, float zoom, float nearZ, float farZ, const Matrix3x4& transform = Matrix3x4::IDENTITY);
    /// Define from the top-right corners of the near and far planes in view space. The frustum is symmetric around the Z axis.
    void Define(const Vector3& near, const Vector3& far, const Matrix3x4& transform = Matrix3x4::IDENTITY);
    /// Define to match a box, with the box's min Z as the near plane.
    void Define(const BoundingBox& box, const Matrix3x4& transform = Matrix3x4::IDENTITY);
    /// Define an orthographic frustum. Ortho size is the full vertical view size.
    void DefineOrtho(float orthoSize, float aspectRatio, float zoom, float nearZ, float farZ, const Matrix3x4& transform = Matrix3x4::IDENTITY);
    void Transform(const Matrix3& transform);
    void Transform(const Matrix3x4& transform);

    Intersection IsInside(const Vector3& point) const
    {
        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
        {
            if (planes[i].Distance(point) < 0.0f)
                return OUTSIDE;
        }
        
        return INSIDE;
    }
    
    Intersection IsInside(const Sphere& sphere) const
    {
        bool allInside = true;

        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
        {
            float dist = planes[i].Distance(sphere.center);
            if (dist < -sphere.radius)
                return OUTSIDE;
            else if (dist < sphere.radius)
                allInside = false;
        }
        
        return allInside ? INSIDE : INTERSECTS;
    }
    
    Intersection IsInsideFast(const Sphere& sphere) const
    {
        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
        {
            if (planes[i].Distance(sphere.center) < -sphere.radius)
                return OUTSIDE;
        }
        
        return INSIDE;
    }
    
    Intersection IsInsideFast(const Frustum& frustum) const
    {
        // Test the other frustum's corners against own planes first
        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
        {
            bool allOutside = true;

            for (size_t j = 0; j < NUM_FRUSTUM_VERTICES; ++j)
            {
                if (planes[i].Distance(frustum.vertices[j]) >= 0.0f)
                {
                    allOutside = false;
                    break;
                }
            }
            
            if (allOutside)
                return OUTSIDE;
        }

        // Then own vertices against the other frustum
        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
        {
            bool allOutside = true;

            for (size_t j = 0; j < NUM_FRUSTUM_VERTICES; ++j)
            {
                if (frustum.planes[i].Distance(vertices[j]) >= 0.0f)
                {
                    allOutside = false;
                    break;
                }
            }
            
            if (allOutside)
                return OUTSIDE;
        }

        return INSIDE;
    }

    Intersection IsInside(const BoundingBox& box) const
    {
        Vector3 center = box.Center();
        Vector3 edge = center - box.min;
        bool allInside = true;
        
        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
        {
            const Plane& plane = planes[i];
            float dist = plane.normal.DotProduct(center) + plane.d;
            float absDist = plane.absNormal.DotProduct(edge);
            
            if (dist < -absDist)
                return OUTSIDE;
            else if (dist < absDist)
                allInside = false;
        }
        
        return allInside ? INSIDE : INTERSECTS;
    }

    /// Test a box against the planes in the mask. Return 0xff if outside, otherwise the mask with the bits cleared for planes the box is fully inside of. Used for hierarchical culling, where child volumes need only be tested against the remaining planes.
    uint8_t IsInsideMasked(const BoundingBox& box, uint8_t planeMask = 0x3f) const
    {
        Vector3 center = box.Center();
        Vector3 edge = center - box.min;

        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
        {
            uint8_t bit = 1 << i;

            if (planeMask & bit)
            {
                const Plane& plane = planes[i];
                float dist = plane.normal.DotProduct(center) + plane.d;
                float absDist = plane.absNormal.DotProduct(edge);

                if (dist < -absDist)
                    return 0xff;
                else if (dist >= absDist)
                    planeMask &= ~bit;
            }
        }

        return planeMask;
    }

    /// Test a box against the planes in the mask. Does not distinguish intersection from being inside.
    Intersection IsInsideMaskedFast(const BoundingBox& box, uint8_t planeMask = 0x3f) const
    {
        Vector3 center = box.Center();
        Vector3 edge = center - box.min;

        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
        {
            uint8_t bit = 1 << i;

            if (planeMask & bit)
            {
                const Plane& plane = planes[i];
                float dist = plane.normal.DotProduct(center) + plane.d;
                float absDist = plane.absNormal.DotProduct(edge);
    
                if (dist < -absDist)
                    return OUTSIDE;
            }
        }

        return INSIDE;
    }
    
    Intersection IsInsideFast(const BoundingBox& box) const
    {
        Vector3 center = box.Center();
        Vector3 edge = center - box.min;
        
        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
        {
            const Plane& plane = planes[i];
            float dist = plane.normal.DotProduct(center) + plane.d;
            float absDist = plane.absNormal.DotProduct(edge);
            
            if (dist < -absDist)
                return OUTSIDE;
        }
        
        return INSIDE;
    }
    
    /// Return approximate distance from the frustum to a point, as the largest distance outside any plane. Return 0 if inside.
    float Distance(const Vector3& point) const
    {
        float distance = 0.0f;

        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
            distance = Max(-planes[i].Distance(point), distance);
        
        return distance;
    }
    
    Frustum Transformed(const Matrix3& transform) const;
    Frustum Transformed(const Matrix3x4& transform) const;
    /// Return min and max of the vertices projected onto an axis.
    std::pair<float, float> Projected(const Vector3& axis) const;

    /// Recalculate planes from the vertices.
    void UpdatePlanes();
};
