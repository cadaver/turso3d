// For conditions of distribution and use, see copyright notice in License.txt

#include "Camera.h"
#include "Light.h"
#include "LightClusters.h"
#include "../Base/Tasks.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/Texture.h"
#include "../Gfx/UniformBuffer.h"
#include "../Resource/Image.h"

#include <tracy/Tracy.hpp>
#include <cstring>

/// %Task for culling lights against the Forward+ 3D grid. Culls one quarter of the XY plane on one Z slice.
struct CullLightsTask : public Task
{
    void Run(uint32_t /*threadIndex*/) override
    {
        ZoneScopedN("CullLightsTask");
        clusters->CullLights(x, y, z);
    }

    LightClusters* clusters;
    uint32_t x;
    uint32_t y;
    uint32_t z;
};

LightClusters::LightClusters() :
    lights(nullptr),
    camera(nullptr),
    numLights(0),
    lastHadLights(false),
    clusterDataDirty(true)
{
    clusterCullData = new ClusterCullData[NUM_CLUSTERS];
    clusterData = new uint8_t[MAX_LIGHTS_CLUSTER * NUM_CLUSTERS];
    lightData = new LightData[MAX_LIGHTS + 1];
    memset(clusterData, 0, MAX_LIGHTS_CLUSTER * NUM_CLUSTERS);
    memset(lightData, 0, (MAX_LIGHTS + 1) * sizeof(LightData));

    for (uint32_t z = 0; z < NUM_CLUSTER_Z; ++z)
    {
        for (uint32_t y = 0; y < NUM_CLUSTER_Y; y += NUM_CLUSTER_Y / 2)
        {
            for (uint32_t x = 0; x < NUM_CLUSTER_X; x += NUM_CLUSTER_X / 2)
            {
                CullLightsTask* task = new CullLightsTask();
                task->clusters = this;
                task->x = x;
                task->y = y;
                task->z = z;
                cullLightsTasks.push_back(task);
            }
        }
    }

    // Make sure the projection is detected as changed on first use
    lastProjection = Matrix4::ZERO;
}

LightClusters::~LightClusters()
{
}

void LightClusters::DefineFrustums(Camera* camera_)
{
    // Use camera projection without clip plane as the 3D frustum grid would otherwise be incorrect
    Matrix4 cameraProj = camera_->ProjectionMatrix(false, false);
    if (lastProjection == cameraProj)
        return;

    ZoneScoped;

    Matrix4 cameraProjInverse = cameraProj.Inverse();
    float cameraNearClip = camera_->NearClip();
    float cameraFarClip = camera_->FarClip();
    size_t idx = 0;

    float xStep = 2.0f / NUM_CLUSTER_X;
    float yStep = 2.0f / NUM_CLUSTER_Y;
    float zStep = 1.0f / NUM_CLUSTER_Z;

    for (uint32_t z = 0; z < NUM_CLUSTER_Z; ++z)
    {
        Vector4 nearVec = cameraProj * Vector4(0.0f, 0.0f, z > 0 ? powf(z * zStep, 2.0f) * cameraFarClip : cameraNearClip, 1.0f);
        Vector4 farVec = cameraProj * Vector4(0.0f, 0.0f, powf((z + 1) * zStep, 2.0f) * cameraFarClip, 1.0f);
        float near = nearVec.z / nearVec.w;
        float far = farVec.z / farVec.w;

        for (uint32_t y = 0; y < NUM_CLUSTER_Y; ++y)
        {
            for (uint32_t x = 0; x < NUM_CLUSTER_X; ++x)
            {
                Frustum& clusterFrustum = clusterCullData[idx].frustum;
                clusterFrustum.vertices[0] = cameraProjInverse * Vector3(-1.0f + xStep * (x + 1), 1.0f - yStep * y, near);
                clusterFrustum.vertices[1] = cameraProjInverse * Vector3(-1.0f + xStep * (x + 1), 1.0f - yStep * (y + 1), near);
                clusterFrustum.vertices[2] = cameraProjInverse * Vector3(-1.0f + xStep * x, 1.0f - yStep * (y + 1), near);
                clusterFrustum.vertices[3] = cameraProjInverse * Vector3(-1.0f + xStep * x, 1.0f - yStep * y, near);
                clusterFrustum.vertices[4] = cameraProjInverse * Vector3(-1.0f + xStep * (x + 1), 1.0f - yStep * y, far);
                clusterFrustum.vertices[5] = cameraProjInverse * Vector3(-1.0f + xStep * (x + 1), 1.0f - yStep * (y + 1), far);
                clusterFrustum.vertices[6] = cameraProjInverse * Vector3(-1.0f + xStep * x, 1.0f - yStep * (y + 1), far);
                clusterFrustum.vertices[7] = cameraProjInverse * Vector3(-1.0f + xStep * x, 1.0f - yStep * y, far);
                clusterFrustum.UpdatePlanes();
                ++idx;
            }
        }
    }

    lastProjection = cameraProj;
}

void LightClusters::QueueCulling(const std::vector<Light*>& lights_, Camera* camera_)
{
    lights = &lights_;
    camera = camera_;

    if (lights_.size())
    {
        // The tasks clear their clusters' previous light indices
        Tasks::Queue(cullLightsTasks.size(), reinterpret_cast<Task**>(cullLightsTasks.data()));
        clusterDataDirty = true;
        lastHadLights = true;
    }
    else if (lastHadLights)
    {
        memset(clusterData, 0, MAX_LIGHTS_CLUSTER * NUM_CLUSTERS);
        clusterDataDirty = true;
        lastHadLights = false;
    }
}

void LightClusters::FillLightData(const std::vector<Light*>& lights_, Camera* camera_)
{
    const Matrix3x4& viewMatrix = camera_->ViewMatrix();
    const Matrix3x4& cameraWorldMatrix = camera_->WorldTransform();

    numLights = (uint32_t)lights_.size();
    for (uint32_t i = 0; i < numLights; ++i)
        lights_[i]->FillData(lightData[i + 1], viewMatrix, cameraWorldMatrix);
}

void LightClusters::Upload()
{
    ZoneScoped;

    if (!lightDataBuffer)
    {
        lightDataBuffer = new UniformBuffer();
        lightDataBuffer->Define(USAGE_DYNAMIC, (MAX_LIGHTS + 1) * sizeof(LightData), lightData);
    }
    // Only the lights in use (and the "no light" at index 0) can be referenced by the clusters
    else if (numLights)
        lightDataBuffer->SetData(0, (numLights + 1) * sizeof(LightData), lightData, true);

    if (!clusterTexture)
    {
        clusterTexture = Texture::Allocate();
        clusterTexture->Define(TEX_3D, IntVector3(NUM_CLUSTER_X * MAX_LIGHTS_CLUSTER, NUM_CLUSTER_Y, NUM_CLUSTER_Z), FMT_R8U, 1);
        clusterTexture->DefineSampler(FILTER_POINT, ADDRESS_CLAMP);
        clusterDataDirty = true;
    }

    if (clusterDataDirty)
    {
        ImageLevel clusterLevel(IntVector3(NUM_CLUSTER_X * MAX_LIGHTS_CLUSTER, NUM_CLUSTER_Y, NUM_CLUSTER_Z), FMT_R8U, clusterData);
        clusterTexture->SetData(0, IntBox(0, 0, 0, NUM_CLUSTER_X * MAX_LIGHTS_CLUSTER, NUM_CLUSTER_Y, NUM_CLUSTER_Z), clusterLevel);
        clusterDataDirty = false;
    }
}

void LightClusters::Bind()
{
    Gfx::SetUniformBuffer(UB_LIGHTDATA, lightDataBuffer);
    clusterTexture->Bind(TU_LIGHTCLUSTERDATA);
}

template <class T> static void CullLightToGrid(uint32_t x, uint32_t y, uint32_t z, ClusterCullData* cullData, uint8_t* clusterData, uint8_t lightId, const T& lightVolume, const Vector3& lightViewPos)
{
    BoundingBox lightBounds;
    lightBounds.Define(lightVolume);
    const Frustum& sliceFrustum = cullData[z * NUM_CLUSTER_X * NUM_CLUSTER_Y].frustum;
    if (lightBounds.min.z > sliceFrustum.vertices[4].z || lightBounds.max.z < sliceFrustum.vertices[0].z)
        return;

    for (uint32_t yc = y; yc < y + NUM_CLUSTER_Y / 2; ++yc)
    {
        for (uint32_t xc = x; xc < x + NUM_CLUSTER_X / 2; ++xc)
        {
            uint32_t idx = xc + yc * NUM_CLUSTER_X + z * NUM_CLUSTER_X * NUM_CLUSTER_Y;
            ClusterCullData& cluster = cullData[idx];
            if (!cluster.frustum.IsInsideFast(lightVolume))
                continue;

            uint8_t* clusterLights = &clusterData[idx * MAX_LIGHTS_CLUSTER];
            float distance = cluster.frustum.Distance(lightViewPos);

            if (cluster.numLights < MAX_LIGHTS_CLUSTER)
            {
                cluster.distances[cluster.numLights] = distance;
                clusterLights[cluster.numLights++] = lightId;
            }
            else
            {
                // If maximum lights exceeded, overwrite a light that is further away
                for (size_t j = 0; j < MAX_LIGHTS_CLUSTER; ++j)
                {
                    if (cluster.distances[j] > distance)
                    {
                        cluster.distances[j] = distance;
                        clusterLights[j] = lightId;
                        break;
                    }
                }
            }
        }
    }
}

void LightClusters::CullLights(uint32_t x, uint32_t y, uint32_t z)
{
    const Matrix3x4& cameraView = camera->ViewMatrix();

    // Clear the previous lights of the clusters first
    for (uint32_t yc = y; yc < y + NUM_CLUSTER_Y / 2; ++yc)
    {
        uint32_t idx = x + yc * NUM_CLUSTER_X + z * NUM_CLUSTER_X * NUM_CLUSTER_Y;
        for (uint32_t xc = 0; xc < NUM_CLUSTER_X / 2; ++xc)
            clusterCullData[idx + xc].numLights = 0;
        memset(&clusterData[idx * MAX_LIGHTS_CLUSTER], 0, NUM_CLUSTER_X / 2 * MAX_LIGHTS_CLUSTER);
    }

    // Go through lights and add to each affected cluster. Do culling checks both ways to reduce false positives
    for (size_t i = 0; i < lights->size(); ++i)
    {
        Light* light = (*lights)[i];
        Vector3 lightViewPos = cameraView * light->WorldPosition();

        if (light->GetLightType() == LIGHT_POINT)
            CullLightToGrid(x, y, z, clusterCullData, clusterData, (uint8_t)(i + 1), Sphere(lightViewPos, light->Range()), lightViewPos);
        else
            CullLightToGrid(x, y, z, clusterCullData, clusterData, (uint8_t)(i + 1), light->WorldFrustum().Transformed(cameraView), lightViewPos);
    }
}
