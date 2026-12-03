// For conditions of distribution and use, see copyright notice in License.txt

#include "Frustum.h"

inline Vector3 ClipEdgeZ(const Vector3& v0, const Vector3& v1, float clipZ)
{
    return Vector3(
        v1.x + (v0.x - v1.x) * ((clipZ - v1.z) / (v0.z - v1.z)),
        v1.y + (v0.y - v1.y) * ((clipZ - v1.z) / (v0.z - v1.z)),
        clipZ
    );
}

void Frustum::Define(float fov, float aspectRatio, float zoom, float nearZ, float farZ, const Matrix3x4& transform)
{
    nearZ = Max(nearZ, 0.0f);
    farZ = Max(farZ, nearZ);
    float halfViewSize = tanf(fov * M_DEGTORAD_2) / zoom;
    Vector3 near, far;
    
    near.z = nearZ;
    near.y = near.z * halfViewSize;
    near.x = near.y * aspectRatio;
    far.z = farZ;
    far.y = far.z * halfViewSize;
    far.x = far.y * aspectRatio;
    
    Define(near, far, transform);
}

void Frustum::Define(const Vector3& near, const Vector3& far, const Matrix3x4& transform)
{
    vertices[0] = transform * near;
    vertices[1] = transform * Vector3(near.x, -near.y, near.z);
    vertices[2] = transform * Vector3(-near.x, -near.y, near.z);
    vertices[3] = transform * Vector3(-near.x, near.y, near.z);
    vertices[4] = transform * far;
    vertices[5] = transform * Vector3(far.x, -far.y, far.z);
    vertices[6] = transform * Vector3(-far.x, -far.y, far.z);
    vertices[7] = transform * Vector3(-far.x, far.y, far.z);
    
    UpdatePlanes();
}

void Frustum::Define(const BoundingBox& box, const Matrix3x4& transform)
{
    vertices[0] = transform * Vector3(box.max.x, box.max.y, box.min.z);
    vertices[1] = transform * Vector3(box.max.x, box.min.y, box.min.z);
    vertices[2] = transform * Vector3(box.min.x, box.min.y, box.min.z);
    vertices[3] = transform * Vector3(box.min.x, box.max.y, box.min.z);
    vertices[4] = transform * Vector3(box.max.x, box.max.y, box.max.z);
    vertices[5] = transform * Vector3(box.max.x, box.min.y, box.max.z);
    vertices[6] = transform * Vector3(box.min.x, box.min.y, box.max.z);
    vertices[7] = transform * Vector3(box.min.x, box.max.y, box.max.z);
    
    UpdatePlanes();
}

void Frustum::DefineOrtho(float orthoSize, float aspectRatio, float zoom, float nearZ, float farZ, const Matrix3x4& transform)
{
    nearZ = Max(nearZ, 0.0f);
    farZ = Max(farZ, nearZ);
    float halfViewSize = orthoSize * 0.5f / zoom;
    Vector3 near, far;
    
    near.z = nearZ;
    far.z = farZ;
    far.y = near.y = halfViewSize;
    far.x = near.x = near.y * aspectRatio;
    
    Define(near, far, transform);
}

void Frustum::Transform(const Matrix3& transform)
{
    for (size_t i = 0; i < NUM_FRUSTUM_VERTICES; ++i)
        vertices[i] = transform * vertices[i];
    
    UpdatePlanes();
}

void Frustum::Transform(const Matrix3x4& transform)
{
    for (size_t i = 0; i < NUM_FRUSTUM_VERTICES; ++i)
        vertices[i] = transform * vertices[i];
    
    UpdatePlanes();
}

Frustum Frustum::Transformed(const Matrix3& transform) const
{
    Frustum transformed;
    for (size_t i = 0; i < NUM_FRUSTUM_VERTICES; ++i)
        transformed.vertices[i] = transform * vertices[i];
    
    transformed.UpdatePlanes();
    return transformed;
}

Frustum Frustum::Transformed(const Matrix3x4& transform) const
{
    Frustum transformed;
    for (size_t i = 0; i < NUM_FRUSTUM_VERTICES; ++i)
        transformed.vertices[i] = transform * vertices[i];
    
    transformed.UpdatePlanes();
    return transformed;
}

/// Return the six unique edge directions of a frustum: the four side edges, and the far plane's two edge directions, which are parallel to the near plane's.
static void FrustumEdgeDirections(const Vector3* vertices, Vector3* directions)
{
    for (size_t i = 0; i < 4; ++i)
        directions[i] = vertices[i + 4] - vertices[i];

    // Use the far plane, as the near plane may be degenerate to a point
    directions[4] = vertices[5] - vertices[4];
    directions[5] = vertices[6] - vertices[5];
}

/// Return whether all vertices are on the negative side of a plane.
static bool AllOutside(const Plane& plane, const Vector3* vertices)
{
    for (size_t i = 0; i < NUM_FRUSTUM_VERTICES; ++i)
    {
        if (plane.Distance(vertices[i]) >= 0.0f)
            return false;
    }

    return true;
}

Intersection Frustum::IsInsideFast(const Frustum& frustum) const
{
    // Separating axis test. First the face normals of both frustums: as each frustum is fully on the inner side of its own planes,
    // a plane is a separating axis if all of the other frustum's vertices are outside it
    for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
    {
        if (AllOutside(planes[i], frustum.vertices))
            return OUTSIDE;
    }

    for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
    {
        if (AllOutside(frustum.planes[i], vertices))
            return OUTSIDE;
    }

    // Then the cross products of the edge directions. Without these, frustums that are near each other's edges or corners,
    // but not intersecting, would be reported as intersecting
    Vector3 ownEdges[6];
    Vector3 otherEdges[6];
    FrustumEdgeDirections(vertices, ownEdges);
    FrustumEdgeDirections(frustum.vertices, otherEdges);

    for (size_t i = 0; i < 6; ++i)
    {
        float ownLengthSquared = ownEdges[i].LengthSquared();

        for (size_t j = 0; j < 6; ++j)
        {
            Vector3 axis = ownEdges[i].CrossProduct(otherEdges[j]);

            // Skip near-parallel edges, as the axis would be unreliable. Skipping an axis can only cause a false positive
            if (axis.LengthSquared() <= 1e-10f * ownLengthSquared * otherEdges[j].LengthSquared())
                continue;

            std::pair<float, float> ownRange = Projected(axis);
            std::pair<float, float> otherRange = frustum.Projected(axis);
            if (ownRange.second < otherRange.first || otherRange.second < ownRange.first)
                return OUTSIDE;
        }
    }

    return INSIDE;
}

std::pair<float, float> Frustum::Projected(const Vector3& axis) const
{
    std::pair<float, float> ret;
    ret.first = ret.second = axis.DotProduct(vertices[0]);

    for (size_t i = 1; i < NUM_FRUSTUM_VERTICES; ++i)
    {
        float proj = axis.DotProduct(vertices[i]);
        ret.first = Min(proj, ret.first);
        ret.second = Max(proj, ret.second);
    }

    return ret;
}

void Frustum::UpdatePlanes()
{
    planes[PLANE_NEAR].Define(vertices[2], vertices[1], vertices[0]);
    planes[PLANE_LEFT].Define(vertices[3], vertices[7], vertices[6]);
    planes[PLANE_RIGHT].Define(vertices[1], vertices[5], vertices[4]);
    planes[PLANE_UP].Define(vertices[0], vertices[4], vertices[7]);
    planes[PLANE_DOWN].Define(vertices[6], vertices[5], vertices[1]);
    planes[PLANE_FAR].Define(vertices[5], vertices[6], vertices[7]);

    // Check if we ended up with inverted planes (reflected transform) and flip in that case
    if (planes[PLANE_NEAR].Distance(vertices[5]) < 0.0f)
    {
        for (size_t i = 0; i < NUM_FRUSTUM_PLANES; ++i)
        {
            planes[i].normal = -planes[i].normal;
            planes[i].d = -planes[i].d;
        }
    }
}
