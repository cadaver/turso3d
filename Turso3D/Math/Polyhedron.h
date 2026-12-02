// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Vector3.h"

#include <vector>

struct BoundingBox;
struct Frustum;
struct Matrix3;
struct Matrix3x4;
struct Plane;

/// %Polyhedron volume for clipping operations.
struct Polyhedron
{
    std::vector<std::vector<Vector3> > faces;

    Polyhedron();
    Polyhedron(const std::vector<std::vector<Vector3> >& faces);
    Polyhedron(const BoundingBox& box);
    Polyhedron(const Frustum& frustum);

    void Define(const BoundingBox& box);
    void Define(const Frustum& frustum);
    void AddFace(const Vector3& v0, const Vector3& v1, const Vector3& v2);
    void AddFace(const Vector3& v0, const Vector3& v1, const Vector3& v2, const Vector3& v3);
    void AddFace(const std::vector<Vector3>& face);
    /// Clip with a plane, keeping the part on the positive side and closing the hole with a new face. The vectors are work buffers supplied to avoid allocation.
    void Clip(const Plane& plane, std::vector<Vector3>& clippedVertices, std::vector<Vector3>& outFace);
    /// Clip with a plane, keeping the part on the positive side and closing the hole with a new face.
    void Clip(const Plane& plane);
    /// Clip to the inside of a bounding box.
    void Clip(const BoundingBox& box);
    /// Clip to the inside of a frustum.
    void Clip(const Frustum& frustum);
    void Clear();
    void Transform(const Matrix3& transform);
    void Transform(const Matrix3x4& transform);

    Polyhedron Transformed(const Matrix3& transform) const;
    Polyhedron Transformed(const Matrix3x4& transform) const;
    bool IsEmpty() const { return faces.empty(); }
    
    void SetFace(size_t index, const Vector3& v0, const Vector3& v1, const Vector3& v2);
    void SetFace(size_t index, const Vector3& v0, const Vector3& v1, const Vector3& v2, const Vector3& v3);
};
