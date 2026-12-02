// For conditions of distribution and use, see copyright notice in License.txt

#include "Camera.h"
#include "DebugRenderer.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/Shader.h"
#include "../Gfx/ShaderProgram.h"
#include "../Gfx/VertexBuffer.h"
#include "../Math/Polyhedron.h"
#include "../Resource/Cache.h"

#include <tracy/Tracy.hpp>

DebugRenderer::DebugRenderer()
{
}

DebugRenderer::~DebugRenderer()
{
}

void DebugRenderer::SetView(Camera* camera)
{
    if (!camera)
        return;

    worldPosition = camera->WorldPosition();
    view = camera->ViewMatrix();
    projection = camera->ProjectionMatrix();
    frustum = camera->WorldFrustum();
}

void DebugRenderer::AddLine(const Vector3& start, const Vector3& end, const Color& color, bool depthTest)
{
    AddLine(start, end, color.ToUInt(), depthTest);
}

void DebugRenderer::AddLine(const Vector3& start, const Vector3& end, uint32_t color, bool depthTest)
{
    uint32_t startVertex = (uint32_t)vertices.size();

    vertices.resize(vertices.size() + 2);
    vertices[startVertex].position = start;
    vertices[startVertex].color = color;
    vertices[startVertex + 1].position = end;
    vertices[startVertex + 1].color = color;

    std::vector<uint32_t>& dest = depthTest ? indices : noDepthIndices;

    size_t startIndex = dest.size();
    dest.resize(startIndex + 2);
    dest[startIndex] = startVertex;
    dest[startIndex + 1] = startVertex + 1;
}

void DebugRenderer::AddTriangle(const Vector3& v0, const Vector3& v1, const Vector3& v2, const Color& color, bool depthTest)
{
    AddTriangle(v0, v1, v2, color.ToUInt(), depthTest);
}

void DebugRenderer::AddTriangle(const Vector3& v0, const Vector3& v1, const Vector3& v2, uint32_t color, bool depthTest)
{
    uint32_t startVertex = (uint32_t)vertices.size();

    vertices.resize(vertices.size() + 3);
    vertices[startVertex].position = v0;
    vertices[startVertex].color = color;
    vertices[startVertex + 1].position = v1;
    vertices[startVertex + 1].color = color;
    vertices[startVertex + 2].position = v2;
    vertices[startVertex + 2].color = color;

    std::vector<uint32_t>& dest = depthTest ? indices : noDepthIndices;

    size_t startIndex = dest.size();
    dest.resize(startIndex + 6);
    dest[startIndex++] = startVertex;
    dest[startIndex++] = startVertex + 1;
    dest[startIndex++] = startVertex + 1;
    dest[startIndex++] = startVertex + 2;
    dest[startIndex++] = startVertex + 2;
    dest[startIndex] = startVertex;
}

void DebugRenderer::AddBoundingBox(const BoundingBox& box, const Color& color, bool depthTest)
{
    uint32_t startVertex = (uint32_t)vertices.size();
    uint32_t uintColor = color.ToUInt();

    const Vector3& min = box.min;
    const Vector3& max = box.max;

    vertices.resize(vertices.size() + 8);
    vertices[startVertex].position = min;
    vertices[startVertex].color = uintColor;
    vertices[startVertex + 1].position = Vector3(max.x, min.y, min.z);
    vertices[startVertex + 1].color = uintColor;
    vertices[startVertex + 2].position = Vector3(max.x, max.y, min.z);
    vertices[startVertex + 2].color = uintColor;
    vertices[startVertex + 3].position = Vector3(min.x, max.y, min.z);
    vertices[startVertex + 3].color = uintColor;
    vertices[startVertex + 4].position = Vector3(min.x, min.y, max.z);
    vertices[startVertex + 4].color = uintColor;
    vertices[startVertex + 5].position = Vector3(max.x, min.y, max.z);
    vertices[startVertex + 5].color = uintColor;
    vertices[startVertex + 6].position = Vector3(min.x, max.y, max.z);
    vertices[startVertex + 6].color = uintColor;
    vertices[startVertex + 7].position = max;
    vertices[startVertex + 7].color = uintColor;

    std::vector<uint32_t>& dest = depthTest ? indices : noDepthIndices;

    size_t startIndex = dest.size();
    dest.resize(startIndex + 24);
    dest[startIndex++] = startVertex;
    dest[startIndex++] = startVertex + 1;
    dest[startIndex++] = startVertex + 1;
    dest[startIndex++] = startVertex + 2;
    dest[startIndex++] = startVertex + 2;
    dest[startIndex++] = startVertex + 3;
    dest[startIndex++] = startVertex + 3;
    dest[startIndex++] = startVertex;
    dest[startIndex++] = startVertex + 4;
    dest[startIndex++] = startVertex + 5;
    dest[startIndex++] = startVertex + 5;
    dest[startIndex++] = startVertex + 7;
    dest[startIndex++] = startVertex + 7;
    dest[startIndex++] = startVertex + 6;
    dest[startIndex++] = startVertex + 6;
    dest[startIndex++] = startVertex + 4;
    dest[startIndex++] = startVertex + 0;
    dest[startIndex++] = startVertex + 4;
    dest[startIndex++] = startVertex + 1;
    dest[startIndex++] = startVertex + 5;
    dest[startIndex++] = startVertex + 2;
    dest[startIndex++] = startVertex + 7;
    dest[startIndex++] = startVertex + 3;
    dest[startIndex] = startVertex + 6;
}

void DebugRenderer::AddFrustum(const Frustum& frustum_, const Color& color, bool depthTest)
{
    uint32_t startVertex = (uint32_t)vertices.size();
    uint32_t uintColor = color.ToUInt();

    vertices.resize(vertices.size() + 8);
    vertices[startVertex].position = frustum_.vertices[0];
    vertices[startVertex].color = uintColor;
    vertices[startVertex + 1].position = frustum_.vertices[1];
    vertices[startVertex + 1].color = uintColor;
    vertices[startVertex + 2].position = frustum_.vertices[2];
    vertices[startVertex + 2].color = uintColor;
    vertices[startVertex + 3].position = frustum_.vertices[3];
    vertices[startVertex + 3].color = uintColor;
    vertices[startVertex + 4].position = frustum_.vertices[4];
    vertices[startVertex + 4].color = uintColor;
    vertices[startVertex + 5].position = frustum_.vertices[5];
    vertices[startVertex + 5].color = uintColor;
    vertices[startVertex + 6].position = frustum_.vertices[6];
    vertices[startVertex + 6].color = uintColor;
    vertices[startVertex + 7].position = frustum_.vertices[7];
    vertices[startVertex + 7].color = uintColor;

    std::vector<uint32_t>& dest = depthTest ? indices : noDepthIndices;

    size_t startIndex = dest.size();
    dest.resize(startIndex + 24);
    dest[startIndex++] = startVertex;
    dest[startIndex++] = startVertex + 1;
    dest[startIndex++] = startVertex + 1;
    dest[startIndex++] = startVertex + 2;
    dest[startIndex++] = startVertex + 2;
    dest[startIndex++] = startVertex + 3;
    dest[startIndex++] = startVertex + 3;
    dest[startIndex++] = startVertex;
    dest[startIndex++] = startVertex + 4;
    dest[startIndex++] = startVertex + 5;
    dest[startIndex++] = startVertex + 5;
    dest[startIndex++] = startVertex + 6;
    dest[startIndex++] = startVertex + 6;
    dest[startIndex++] = startVertex + 7;
    dest[startIndex++] = startVertex + 7;
    dest[startIndex++] = startVertex + 4;
    dest[startIndex++] = startVertex;
    dest[startIndex++] = startVertex + 4;
    dest[startIndex++] = startVertex + 1;
    dest[startIndex++] = startVertex + 5;
    dest[startIndex++] = startVertex + 2;
    dest[startIndex++] = startVertex + 6;
    dest[startIndex++] = startVertex + 3;
    dest[startIndex] = startVertex + 7;
}

void DebugRenderer::AddPolyhedron(const Polyhedron& poly, const Color& color, bool depthTest)
{
    uint32_t uintColor = color.ToUInt();

    for (size_t i = 0; i < poly.faces.size(); ++i)
    {
        const std::vector<Vector3>& face = poly.faces[i];
        if (face.size() >= 3)
        {
            for (size_t j = 0; j < face.size(); ++j)
                AddLine(face[j], face[(j + 1) % face.size()], uintColor, depthTest);
        }
    }
}

void DebugRenderer::AddSphere(const Sphere& sphere, const Color& color, bool depthTest)
{
    uint32_t uintColor = color.ToUInt();

    for (float j = 0.0f; j < 180.0f; j += 45.0f)
    {
        for (float i = 0.0f; i < 360.0f; i += 45.0f)
        {
            uint32_t startVertex = (uint32_t)vertices.size();
            vertices.resize(startVertex + 4);
            vertices[startVertex].position = sphere.Point(i, j);
            vertices[startVertex].color = uintColor;
            vertices[startVertex + 1].position = sphere.Point(i + 45.0f, j);
            vertices[startVertex + 1].color = uintColor;
            vertices[startVertex + 2].position = sphere.Point(i, j + 45.0f);
            vertices[startVertex + 2].color = uintColor;
            vertices[startVertex + 3].position = sphere.Point(i + 45.0f, j + 45.0f);
            vertices[startVertex + 3].color = uintColor;

            std::vector<uint32_t>& dest = depthTest ? indices : noDepthIndices;

            size_t startIndex = dest.size();
            dest.resize(startIndex + 8);
            dest[startIndex++] = startVertex;
            dest[startIndex++] = startVertex + 1;
            dest[startIndex++] = startVertex + 2;
            dest[startIndex++] = startVertex + 3;
            dest[startIndex++] = startVertex;
            dest[startIndex++] = startVertex + 2;
            dest[startIndex++] = startVertex + 1;
            dest[startIndex] = startVertex + 3;
        }
    }
}

void DebugRenderer::AddCylinder(const Vector3& position, float radius, float height, const Color& color, bool depthTest)
{
    Sphere sphere(position, radius);
    Vector3 heightVec(0, height, 0);
    Vector3 offsetXVec(radius, 0, 0);
    Vector3 offsetZVec(0, 0, radius);

    for (float i = 0.0f; i < 360.0f; i += 45.0f)
    {
        Vector3 p1 = sphere.Point(i, 90.0f);
        Vector3 p2 = sphere.Point(i + 45.0f, 90.0f);
        AddLine(p1, p2, color, depthTest);
        AddLine(p1 + heightVec, p2 + heightVec, color, depthTest);
    }
    
    AddLine(position + offsetXVec, position + heightVec + offsetXVec, color, depthTest);
    AddLine(position - offsetXVec, position + heightVec - offsetXVec, color, depthTest);
    AddLine(position + offsetZVec, position + heightVec + offsetZVec, color, depthTest);
    AddLine(position - offsetZVec, position + heightVec - offsetZVec, color, depthTest);
}

void DebugRenderer::Render()
{
    ZoneScoped;

    // One-time init
    if (!vertexBuffer)
    {
        vertexBuffer = VertexBuffer::Allocate();
        vertexElements.push_back(VertexElement(ELEM_VECTOR3, SEM_POSITION));
        vertexElements.push_back(VertexElement(ELEM_UBYTE4, SEM_COLOR));

        indexBuffer = IndexBuffer::Allocate();

        Shader* shader = Cache::Load<Shader>("Shaders/DebugLines.glsl");
        if (shader)
            shaderProgram = shader->CreateProgram();
    }

    size_t numVertices = vertices.size();
    size_t numIndices = indices.size();
    size_t numNoDepthIndices = noDepthIndices.size();

    // Early-out if no geometry to render or shader failed to load
    if (!numVertices || !shaderProgram)
        return;

    if (vertexBuffer->NumVertices() < numVertices)
        vertexBuffer->Define(USAGE_DYNAMIC, numVertices, vertexElements);

    if (vertices.size())
        vertexBuffer->SetData(0, numVertices, vertices.data());

    size_t totalIndices = numIndices + numNoDepthIndices;
    
    if (indexBuffer->NumIndices() < totalIndices)
        indexBuffer->Define(USAGE_DYNAMIC, totalIndices, sizeof(uint32_t));

    if (numIndices)
        indexBuffer->SetData(0, numIndices, indices.data());
    if (numNoDepthIndices)
        indexBuffer->SetData(numIndices, numNoDepthIndices, noDepthIndices.data());

    shaderProgram->Bind();
    Gfx::SetUniform(shaderProgram, "viewProjMatrix", projection * view);
    Gfx::SetVertexBuffer(vertexBuffer, shaderProgram);
    Gfx::SetIndexBuffer(indexBuffer);

    if (numIndices)
    {
        Gfx::SetRenderState(BLEND_ALPHA, CULL_NONE, CMP_LESS, true, false);
        Gfx::DrawIndexed(PT_LINE_LIST, 0, (uint32_t)numIndices);
    }

    if (numNoDepthIndices)
    {
        Gfx::SetRenderState(BLEND_ALPHA, CULL_NONE, CMP_ALWAYS, true, false);
        Gfx::DrawIndexed(PT_LINE_LIST, numIndices, (uint32_t)numNoDepthIndices);
    }

    vertices.clear();
    indices.clear();
    noDepthIndices.clear();
}
