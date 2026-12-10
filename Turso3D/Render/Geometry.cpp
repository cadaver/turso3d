// For conditions of distribution and use, see copyright notice in License.txt

#include "Geometry.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/VertexBuffer.h"

Geometry::Geometry() :
    drawStart(0),
    drawCount(0),
    lodDistance(0.0f),
    cpuIndexSize(0),
    cpuDrawStart(0)
{
}

Geometry::~Geometry()
{
}

float Geometry::HitDistance(const Ray& ray, Vector3* outNormal) const
{
    if (!cpuPositionData)
        return M_MAX_FLOAT;

    // Use the CPU-side draw start, as drawStart may be offset into a combined GPU buffer
    if (cpuIndexData)
        return ray.HitDistance(cpuPositionData, sizeof(Vector3), cpuIndexData, cpuIndexSize, cpuDrawStart, drawCount, outNormal);
    else
        return ray.HitDistance(cpuPositionData, sizeof(Vector3), cpuDrawStart, drawCount, outNormal);
}
