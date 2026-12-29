// For conditions of distribution and use, see copyright notice in License.txt

#include "AssetPreview.h"
#include "SceneDocument.h"
#include "Gfx/Gfx.h"
#include "Gfx/IndexBuffer.h"
#include "Gfx/VertexBuffer.h"
#include "Render/Geometry.h"
#include "Render/GLTFFile.h"
#include "Render/Light.h"
#include "Render/LightEnvironment.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Render/StaticModel.h"
#include "Resource/Cache.h"

#include <cmath>

static const int IMAGE_SIZE = 128;
static const uint8_t IMAGE_MULTISAMPLE = 4;
static const size_t MAX_IMAGES = 1000;
static const int SPHERE_ROWS = 24;
static const int SPHERE_COLUMNS = 48;
static const Quaternion CAMERA_ROTATION(20.0f, -30.0f, 0.0f);
static const float CAMERA_FOV = 30.0f;
static const Color BACKGROUND_COLOR(0.18f, 0.18f, 0.2f);

AssetPreview::AssetPreview() :
    frame(0)
{
}

AssetPreview::~AssetPreview()
{
}

void AssetPreview::Init()
{
    IntVector2 size(IMAGE_SIZE, IMAGE_SIZE);
    colorTexture = Texture::Allocate();
    depthTexture = Texture::Allocate();
    colorTexture->Define(TEX_2D, size, FMT_RGBA8, IMAGE_MULTISAMPLE);
    depthTexture->Define(TEX_2D, size, FMT_D32, IMAGE_MULTISAMPLE);
    viewFbo.Define(colorTexture, depthTexture);

    scene = Scene::Allocate();
    LightEnvironment* environment = scene->GetLightEnvironment();
    environment->SetAmbientColor(Color(0.35f, 0.35f, 0.4f));
    environment->SetFogColor(BACKGROUND_COLOR);
    environment->SetFogStart(1000000.0f);
    environment->SetFogEnd(2000000.0f);

    Node* lightNode = scene->CreateNode("Light");
    lightNode->SetRotation(Quaternion(45.0f, 15.0f, 0.0f));
    Light* light = lightNode->CreateComponent<Light>();
    light->SetLightType(LIGHT_DIRECTIONAL);

    camera.SetPerspective(CAMERA_FOV);
    CreateSphere();
}

void AssetPreview::Close()
{
    previews.clear();
    sphere.Reset();
    scene.Reset();
}

void AssetPreview::Clear()
{
    previews.clear();
}

Texture* AssetPreview::Image(const ResourceRef& asset)
{
    auto it = previews.find(PreviewKey(asset.typeId, asset.name));
    if (it != previews.end())
    {
        it->second.lastUsed = frame;
        return it->second.texture;
    }

    if (!requested.typeId)
        requested = asset;
    return nullptr;
}

void AssetPreview::Render()
{
    ++frame;

    if (!requested.typeId)
        return;

    // Release images which are no longer being shown
    if (previews.size() >= MAX_IMAGES)
    {
        for (auto it = previews.begin(); it != previews.end();)
        {
            if (it->second.lastUsed + 1 < frame)
                it = previews.erase(it);
            else
                ++it;
        }
    }

    Preview& preview = previews[PreviewKey(requested.typeId, requested.name)];
    preview.lastUsed = frame;

    Node* node = CreateContent(requested);
    requested = ResourceRef();
    if (!node)
        return;

    BoundingBox bounds = SceneDocument::HierarchyBounds(node);
    float radius = Max(bounds.HalfSize().Length(), 0.001f);
    float distance = radius / sinf(CAMERA_FOV * 0.5f * M_DEGTORAD);
    camera.SetNearClip(Max(distance - radius * 1.1f, distance * 0.01f));
    camera.SetFarClip(distance + radius * 1.1f);
    camera.SetWorldTransform(bounds.Center() - CAMERA_ROTATION * Vector3::FORWARD * distance, CAMERA_ROTATION);

    view.Update(scene, &camera);

    IntRect rect(0, 0, IMAGE_SIZE, IMAGE_SIZE);
    Gfx::SetFrameBuffer(&viewFbo);
    Gfx::SetViewport(rect);
    view.Render();

    preview.texture = Texture::Allocate();
    preview.texture->Define(TEX_2D, IntVector2(IMAGE_SIZE, IMAGE_SIZE), FMT_RGBA8);
    preview.texture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
    imageFbo.Define(preview.texture, (Texture*)nullptr);
    Gfx::Blit(&imageFbo, rect, &viewFbo, rect, true, false, FILTER_POINT);

    scene->RemoveNode(node, true);
}

bool AssetPreview::IsSupported(const ResourceRef& asset)
{
    // Opening a GLTF file can take long, so do not do that only to show an image
    return asset.typeId == TYPEID_MODEL || asset.typeId == TYPEID_MATERIAL || (asset.typeId == TYPEID_GLTFFILE && Cache::Get(asset.typeId, asset.name));
}

Node* AssetPreview::CreateContent(const ResourceRef& asset)
{
    if (asset.typeId == TYPEID_GLTFFILE)
    {
        GLTFFile* gltf = Cache::Load<GLTFFile>(asset.name);
        if (!gltf || gltf->RootNodes().empty())
            return nullptr;

        Node* root = scene->CreateNode();
        for (const NodeDesc& desc : gltf->RootNodes())
        {
            Node* child = desc.Instantiate(scene);
            if (child)
                child->SetParent(root);
        }
        return root;
    }

    Model* model = sphere;
    std::vector<ResourceRef> materials;

    if (asset.typeId == TYPEID_MODEL)
    {
        model = Cache::Load<Model>(asset.name);
        materials = SceneDocument::DefaultMaterials(asset.name);
    }
    else
        materials.push_back(asset);

    if (!model || !model->NumGeometries())
        return nullptr;

    // Show also skinned models without animation
    Node* node = scene->CreateNode();
    StaticModel* staticModel = node->CreateComponent<StaticModel>();
    staticModel->SetModel(model);
    for (size_t i = 0; i < materials.size(); ++i)
        staticModel->SetMaterial(i, Cache::Load<Material>(materials[i].name));
    return node;
}

void AssetPreview::CreateSphere()
{
    struct Vertex
    {
        Vector3 position;
        Vector3 normal;
        Vector4 tangent;
        Vector2 texCoord;
    };

    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;

    for (int y = 0; y <= SPHERE_ROWS; ++y)
    {
        for (int x = 0; x <= SPHERE_COLUMNS; ++x)
        {
            float u = (float)x / SPHERE_COLUMNS;
            float v = (float)y / SPHERE_ROWS;
            float yaw = u * 2.0f * M_PI;
            float pitch = v * M_PI;

            Vertex vertex;
            vertex.normal = Vector3(sinf(pitch) * cosf(yaw), cosf(pitch), sinf(pitch) * sinf(yaw));
            vertex.position = vertex.normal;
            vertex.tangent = Vector4(-sinf(yaw), 0.0f, cosf(yaw), 1.0f);
            vertex.texCoord = Vector2(u * 2.0f, v);
            vertices.push_back(vertex);

            if (x < SPHERE_COLUMNS && y < SPHERE_ROWS)
            {
                uint16_t index = (uint16_t)(y * (SPHERE_COLUMNS + 1) + x);
                uint16_t below = (uint16_t)(index + SPHERE_COLUMNS + 1);
                uint16_t quad[] = { index, (uint16_t)(index + 1), below, (uint16_t)(index + 1), (uint16_t)(below + 1), below };
                indices.insert(indices.end(), quad, quad + 6);
            }
        }
    }

    std::vector<VertexElement> elements
    {
        VertexElement(ELEM_VECTOR3, SEM_POSITION),
        VertexElement(ELEM_VECTOR3, SEM_NORMAL),
        VertexElement(ELEM_VECTOR4, SEM_TANGENT),
        VertexElement(ELEM_VECTOR2, SEM_TEXCOORD)
    };

    RefPtr<Geometry> geometry(new Geometry());
    geometry->vertexBuffer = new VertexBuffer();
    geometry->vertexBuffer->Define(USAGE_DEFAULT, vertices.size(), elements, vertices.data());
    geometry->indexBuffer = new IndexBuffer();
    geometry->indexBuffer->Define(USAGE_DEFAULT, indices.size(), sizeof(uint16_t), indices.data());
    geometry->drawStart = 0;
    geometry->drawCount = (uint32_t)indices.size();

    sphere = Model::Allocate();
    sphere->SetNumGeometries(1);
    sphere->SetGeometry(0, 0, geometry);
    sphere->SetBounds(BoundingBox(-1.0f, 1.0f));
}
