// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/AutoPtr.h"
#include "../Base/RefPtr.h"
#include "../Gfx/GfxDefs.h"
#include "../Math/Color.h"
#include "../Math/Frustum.h"

#include <vector>

class Camera;
class IndexBuffer;
class ShaderProgram;
class VertexBuffer;
struct BoundingBox;
struct Polyhedron;
struct Matrix3x4;
struct Sphere;

/// Debug rendering vertex with position and color.
struct DebugVertex
{
    Vector3 position;
    uint32_t color;
};

/// Debug geometry renderer that allows wireframe geometric primitives to be drawn.
class DebugRenderer
{
public:
    DebugRenderer();
    ~DebugRenderer();

    /// Set up camera frustum. Call before adding geometry to allow frustum culling.
    void SetView(Camera* camera);
    void AddLine(const Vector3& start, const Vector3& end, const Color& color, bool depthTest = true);
    /// Add a line with color packed as in Color::ToUInt().
    void AddLine(const Vector3& start, const Vector3& end, uint32_t color, bool depthTest = true);
    /// Add a triangle outline.
    void AddTriangle(const Vector3& v0, const Vector3& v1, const Vector3& v2, const Color& color, bool depthTest = true);
    /// Add a triangle outline with color packed as in Color::ToUInt().
    void AddTriangle(const Vector3& v0, const Vector3& v1, const Vector3& v2, uint32_t color, bool depthTest = true);
    void AddBoundingBox(const BoundingBox& box, const Color& color, bool depthTest = true);
    void AddFrustum(const Frustum& frustum, const Color& color, bool depthTest = true);
    void AddPolyhedron(const Polyhedron& poly, const Color& color, bool depthTest = true);
    void AddSphere(const Sphere& sphere, const Color& color, bool depthTest = true);
    /// Add a Y-axis aligned cylinder, with position at the center of the bottom cap.
    void AddCylinder(const Vector3& position, float radius, float height, const Color& color, bool depthTest = true);
    /// Render geometry with the camera set in SetView(), and clear for next frame.
    void Render();

    /// Return camera world position from SetView().
    const Vector3& WorldPosition() const { return worldPosition; }
    /// Return camera frustum from SetView().
    const Frustum& WorldFrustum() const { return frustum; }
    /// Return whether a box is inside or intersects the camera frustum.
    bool IsInside(const BoundingBox& box) const { return frustum.IsInsideFast(box) == INSIDE; }

private:
    std::vector<DebugVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<uint32_t> noDepthIndices;
    Vector3 worldPosition;
    Matrix3x4 view;
    Matrix4 projection;
    Frustum frustum;
    std::vector<VertexElement> vertexElements;
    AutoPtr<VertexBuffer> vertexBuffer;
    AutoPtr<IndexBuffer> indexBuffer;
    RefPtr<ShaderProgram> shaderProgram;
};
