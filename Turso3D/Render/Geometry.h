// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/RefPtr.h"
#include "../Math/Ray.h"

class IndexBuffer;
class VertexBuffer;

/// Description of indexed or non-indexed geometry with a draw range and optional CPU-side data for raycasting and use in occlusion or physics collision meshes.
struct Geometry : public RefCounted
{
    Geometry();
    ~Geometry();

    /// Return ray hit distance in local space using the CPU-side data, or M_MAX_FLOAT if no hit or no CPU-side data.
    float HitDistance(const Ray& ray, Vector3* outNormal = nullptr) const;

    RefPtr<VertexBuffer> vertexBuffer;
    /// Index buffer, or null for non-indexed geometry.
    RefPtr<IndexBuffer> indexBuffer;
    /// First index, or first vertex for non-indexed geometry, in the GPU buffers. May be offset into a combined buffer shared by several models.
    uint32_t drawStart;
    /// Number of indices, or vertices for non-indexed geometry.
    uint32_t drawCount;
    /// Distance from which this LOD level is used.
    float lodDistance;
    /// CPU-side vertex positions, or null if not retained.
    RefArrayPtr<Vector3> cpuPositionData;
    /// CPU-side index data, or null if not retained or non-indexed.
    RefArrayPtr<uint8_t> cpuIndexData;
    /// CPU-side index size in bytes.
    uint32_t cpuIndexSize;
    /// First index or vertex in the CPU-side data.
    uint32_t cpuDrawStart;
};
