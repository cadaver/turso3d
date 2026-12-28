// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/AutoPtr.h"
#include "../Math/Frustum.h"
#include "../Math/Matrix4.h"

#include <vector>

class Camera;
class Light;
class Texture;
class UniformBuffer;
struct CullLightsTask;
struct LightData;

static const uint32_t NUM_CLUSTER_X = 16;
static const uint32_t NUM_CLUSTER_Y = 8;
static const uint32_t NUM_CLUSTER_Z = 8;
static const uint32_t NUM_CLUSTERS = NUM_CLUSTER_X * NUM_CLUSTER_Y * NUM_CLUSTER_Z;
static const uint32_t MAX_LIGHTS = 255;
static const uint32_t MAX_LIGHTS_CLUSTER = 16;

static const uint32_t TU_LIGHTCLUSTERDATA = 12;

/// Forward+ light 3D grid element with frustum and number of lights / light distances collected so far.
struct ClusterCullData
{
    Frustum frustum;
    uint32_t numLights;
    float distances[MAX_LIGHTS_CLUSTER];
};

/// Forward+ light clustering for a View: culls the point and spot lights to a 3D grid in the camera's view frustum, and holds the light data and per-cluster light indices for the lighting shaders.
class LightClusters
{
    friend struct CullLightsTask;

public:
    LightClusters();
    ~LightClusters();

    /// Recalculate the cluster frustums if the camera projection has changed.
    void DefineFrustums(Camera* camera);
    /// Queue tasks to cull lights to the clusters. The lights vector must stay unmodified until the tasks are complete.
    void QueueCulling(const std::vector<Light*>& lights, Camera* camera);
    /// Fill shader light data. Light index i is at shader index i + 1, as 0 means "no light". Call after the lights' shadow views have been finalized.
    void FillLightData(const std::vector<Light*>& lights, Camera* camera);
    /// Upload the light data and cluster light indices to the GPU.
    void Upload();
    /// Bind the light data and cluster texture for rendering.
    void Bind();

private:
    /// Cull lights to the clusters of one quarter of the XY plane on one Z slice. Called by the light culling tasks.
    void CullLights(uint32_t x, uint32_t y, uint32_t z);

    const std::vector<Light*>* lights;
    Camera* camera;
    Matrix4 lastProjection;
    uint32_t numLights;
    bool lastHadLights;
    bool clusterDataDirty;

    AutoArrayPtr<LightData> lightData;
    AutoArrayPtr<ClusterCullData> clusterCullData;
    AutoArrayPtr<uint8_t> clusterData;
    std::vector<AutoPtr<CullLightsTask> > cullLightsTasks;

    AutoPtr<UniformBuffer> lightDataBuffer;
    AutoPtr<Texture> clusterTexture;
};
