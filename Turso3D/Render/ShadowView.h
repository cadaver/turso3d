// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Batch.h"
#include "Camera.h"
#include "../Base/Tasks.h"
#include "../Math/IntRect.h"

class Drawable;
class Light;
class Texture;
struct ShadowView;

/// %Task for collecting shadowcasters and their batches for a shadow view.
struct CollectShadowCastersTask : public Task
{
    void Run(uint32_t threadIndex) override;

    ShadowView* view;
};

/// %Task for processing a range of shadowcasters into a separate batch result, to split up processing of the far directional light cascade.
struct ProcessShadowCastersTask : public Task
{
    void Run(uint32_t threadIndex) override;

    ShadowView* view;
    Drawable** start;
    Drawable** end;
    std::atomic<size_t>* pending;
    BatchResult batchResult;
};

/// One shadow map view of a light: a directional light cascade, a point light cube face or a spot light. Holds the shadow camera, the shadowcasters and their batches.
struct ShadowView
{
    ShadowView();
    ~ShadowView();

    /// Clear the previous frame's shadowcasters and batches, and mark to be rendered.
    void Reset(Light* light, Camera* mainCamera);
    /// Set up the orthographic shadow camera for a directional light cascade. If receiver bounds of the cascade are given, focus on them. Return false if there is nothing in the cascade to receive shadows.
    bool SetupDirectional(uint32_t cascade, const BoundingBox* receiverBounds, float texels);
    /// Set up a perspective shadow camera for a point light face or a spot light. For a point light face the zoom is corrected once the shadow map size is known.
    void SetupPerspective(const Vector3& position, const Quaternion& rotation, float fov, float farClip, float nearClip);
    /// Queue a task to collect shadowcasters and their batches. For a point light, the task on the first face collects all faces.
    void QueueCollectShadowCasters();
    /// Collect shadowcasters and their batches. Called from the task.
    void CollectShadowCasters(uint32_t threadIndex);
    /// Set the viewport in the shadow texture. For directional and spot lights, calculate the shadow matrix for sampling, and for directional light also the UV rect where the cascade is sampled.
    void SetViewport(const IntRect& viewport, Texture* shadowTexture);
    /// Skip rendering if neither the light, the shadowcasters, the shadow matrix nor the shadow rect have changed since the last render. If skipped, the old shadow matrix is restored.
    void CheckCached(const Matrix4& oldShadowMatrix, bool shadowRectChanged);
    /// Mark not rendered and forget the last render, so that it is rendered when needed again.
    void Invalidate();

    Light* light;
    Camera* mainCamera;
    IntRect viewport;
    Camera shadowCamera;
    Matrix4 shadowMatrix;
    /// Directional light only: rect in shadow texture UV coordinates (min xy, max xy) where the cascade can be sampled. Empty (min > max) if the cascade should not be sampled.
    Vector4 uvRect;
    uint32_t lastNumDrawables;
    uint32_t lastRenderFrame;
    std::vector<Drawable*> drawables;
    BatchResult batchResult;
    bool render;

private:
    /// Process the shadowcasters' batches in several tasks. Used for the far directional light cascade.
    void ProcessShadowCastersThreaded();

    AutoPtr<CollectShadowCastersTask> collectTask;
    std::vector<AutoPtr<ProcessShadowCastersTask> > processTasks;
};
