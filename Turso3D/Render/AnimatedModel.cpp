// For conditions of distribution and use, see copyright notice in License.txt

#include "AnimatedModel.h"
#include "Animation.h"
#include "AnimationState.h"
#include "Batch.h"
#include "Camera.h"
#include "DebugRenderer.h"
#include "Material.h"
#include "Model.h"
#include "Octree.h"
#include "../Base/ThreadUtils.h"
#include "../Gfx/Gfx.h"
#include "../Resource/Cache.h"
#include "../Scene/Node.h"

#include <tracy/Tracy.hpp>

AnimatedModel::AnimatedModel() :
    lastBoundsUpdateFrame(0),
    lastSkinningUpdateFrame(0),
    skinMatrixStart(0),
    inSkinningAlloc(0),
    rootBone(nullptr)
{
}

AnimatedModel::~AnimatedModel()
{
}

void AnimatedModel::Register()
{
    RegisterType<AnimatedModel>();
    RegisterType<AnimationState>();
    CopyBaseAttributes<AnimatedModel, StaticModel>();
    RegisterMixedRefAttribute("animationStates", &AnimatedModel::AnimationStatesAttr, &AnimatedModel::SetAnimationStatesAttr);
}

void AnimatedModel::SetModel(Model* model_)
{
    if (model_ == model)
        return;

    RemoveAllAnimationStates();
    StaticModel::SetModel(model_);
    CreateBones();
}

void AnimatedModel::Update(float deltaTime)
{
    if (!model)
        return;

    const std::vector<ModelBone>& modelBones = model->Bones();

    for (size_t i = 0; i < bones.size(); ++i)
    {
        Node* bone = bones[i];
        const ModelBone& modelBone = modelBones[i];
        bone->SetTransform(modelBone.initialPosition, modelBone.initialRotation, modelBone.initialScale);
    }

    for (auto it = animationStates.begin(); it != animationStates.end(); ++it)
    {
        // All bone nodes already marked for update above, so update local transforms directly
        (*it)->Update(deltaTime);
        (*it)->Apply(false);
    }
}

AnimationState* AnimatedModel::AddAnimationState(Animation* animation)
{
    if (!rootBone)
        animation = nullptr;

    // If the animation is null or there are no bones, create one inactive state and return it to reduce possibility of game logic crashes on missing resources
    for (auto it = animationStates.begin(); it != animationStates.end(); ++it)
    {
        if ((*it)->GetAnimation() == animation)
            return *it;
    }

    AnimationState* newAnimationState = AnimationState::Allocate();
    newAnimationState->SetAnimation(animation);
    newAnimationState->SetStartNode(rootBone);
    animationStates.push_back(newAnimationState);

    return newAnimationState;
}

void AnimatedModel::RemoveAnimationState(size_t index)
{
    if (index < animationStates.size())
        animationStates.erase(animationStates.begin() + index);
}

void AnimatedModel::RemoveAnimationState(AnimationState* state)
{
    for (auto it = animationStates.begin(); it != animationStates.end(); ++it)
    {
        if (*it == state)
        {
            animationStates.erase(it);
            return;
        }
    }
}

void AnimatedModel::RemoveAllAnimationStates()
{
    animationStates.clear();
}

AnimationState* AnimatedModel::GetAnimationState(size_t index) const
{
    return index < animationStates.size() ? animationStates[index].Get() : nullptr;
}

AnimationState* AnimatedModel::FindAnimationState(const std::string& name) const
{
    for (auto it = animationStates.begin(); it != animationStates.end(); ++it)
    {
        AnimationState* state = *it;
        Animation* anim = state->GetAnimation();
        if (anim->AnimationName() == name || anim->Name() == name)
            return state;
    }

    return nullptr;
}

AnimationState* AnimatedModel::FindAnimationState(const char* name) const
{
    for (auto it = animationStates.begin(); it != animationStates.end(); ++it)
    {
        AnimationState* state = *it;
        Animation* anim = state->GetAnimation();
        if (anim->AnimationName() == name || anim->Name() == name)
            return state;
    }

    return nullptr;
}

void AnimatedModel::PostTransformUpdate(uint32_t threadIndex)
{
    UpdateBounds();

    // Reinsert if no longer fits the octant, otherwise update the octant content bounds
    scene->GetOctree()->QueueUpdate(threadIndex, this);
}

void AnimatedModel::PrepareRender(uint32_t threadIndex, MainBatchResult& result, Camera* camera)
{
    const Matrix3x4& worldTransform = scene->worldTransforms[id];
    const BoundingBox& worldBounds = scene->worldBounds[id];

    float distance = (worldBounds.Center() - camera->WorldPosition()).Length();
    if (maxDistance > 0.0f && distance > maxDistance)
        return;

    result.combinedBounds.Merge(worldBounds);

    if (drawableBits & DB_HASLODLEVELS)
        UpdateLod(camera->LodDistance(distance, worldTransform.ScaleFactor()));

    uint32_t currentFrame = Gfx::CurrentFrame();
    uint32_t allocInProgress = currentFrame << 1;
    uint32_t allocComplete = (currentFrame << 1) | 1;
    uint32_t state = inSkinningAlloc.load(std::memory_order_acquire);
    uint16_t matrixDataSize = (uint16_t)bones.size() * sizeof(Matrix3x4);

    if (state != allocComplete)
    {
        // Set up matrix copy only once per frame. Either main view or a shadow map wins the allocation race
        if (state != allocInProgress && inSkinningAlloc.compare_exchange_strong(state, allocInProgress, std::memory_order_relaxed))
        {
            skinMatrixStart = result.AddSkinMatrices(skinMatrices.Get(), matrixDataSize);
            inSkinningAlloc.store(allocComplete, std::memory_order_release);
            CheckUpdateSkinning(threadIndex);
        }
        else
        {
            while (inSkinningAlloc.load(std::memory_order_acquire) != allocComplete)
                YieldThread();
        }
    }

    scene->lastVisible[id] = currentFrame;

    Batch batch;
    batch.programBits = SP_SKINNED;
    batch.skinMatrixSize = matrixDataSize;
    batch.skinMatrixStart = skinMatrixStart;

    for (uint32_t i = 0; i < batches.Size(); ++i)
    {
        Material* material = batches[i].material;
        Pass* opaquePass = material->GetPass(PASS_OPAQUE);

        if (opaquePass)
        {
            batch.pass = opaquePass;
            batch.geometry = batches[i].geometry;
            batch.distance = distance;
            result.AddOpaqueBatch(batch);
        }
        else
        {
            Pass* alphaPass = material->GetPass(PASS_ALPHA);
            if (alphaPass)
            {
                batch.pass = alphaPass;
                batch.geometry = batches[i].geometry;
                batch.distance = distance;
                result.AddAlphaBatch(batch);
            }
        }
    }
}

void AnimatedModel::PrepareShadowRender(uint32_t threadIndex, BatchResult& result, Camera* camera)
{
    // Max. distance is not checked. Instead small caster culling is done separately by the light
    Vector3 center = scene->worldBounds[id].Center();

    // Note: camera passed in is the main view camera. Main view and shadow maps need to agree on the LOD level to prevent rendering artifacts
    if (drawableBits & DB_HASLODLEVELS)
        UpdateLod(camera->LodDistance((center - camera->WorldPosition()).Length(), WorldTransform().ScaleFactor()));

    uint32_t currentFrame = Gfx::CurrentFrame();
    uint32_t allocInProgress = currentFrame << 1;
    uint32_t allocComplete = (currentFrame << 1) | 1;
    uint32_t state = inSkinningAlloc.load(std::memory_order_acquire);
    uint16_t matrixDataSize = (uint16_t)bones.size() * sizeof(Matrix3x4);

    if (state != allocComplete)
    {
        // Set up matrix copy only once per frame. Either main view or a shadow map wins the allocation race
        if (state != allocInProgress && inSkinningAlloc.compare_exchange_strong(state, allocInProgress, std::memory_order_relaxed))
        {
            skinMatrixStart = result.AddSkinMatrices(skinMatrices.Get(), matrixDataSize);
            inSkinningAlloc.store(allocComplete, std::memory_order_release);
            CheckUpdateSkinning(threadIndex);
        }
        else
        {
            while (inSkinningAlloc.load(std::memory_order_acquire) != allocComplete)
                YieldThread();
        }
    }

    Batch batch;
    batch.programBits = SP_SKINNED;
    batch.skinMatrixSize = matrixDataSize;
    batch.skinMatrixStart = skinMatrixStart;

    // Sort by distance to the light instead
    float sortDistance = result.SortDistance(center);

    for (uint32_t i = 0; i < batches.Size(); ++i)
    {
        Material* material = batches[i].material;
        Pass* opaquePass = material->GetPass(PASS_SHADOW);

        if (opaquePass)
        {
            batch.pass = opaquePass;
            batch.geometry = batches[i].geometry;
            batch.distance = sortDistance;
            result.AddOpaqueBatch(batch);
        }
    }
}

void AnimatedModel::Raycast(std::vector<RaycastResult>& dest, const Ray& ray, float maxDistance_) const
{
    if (ray.HitDistance(scene->worldBounds[id]) < maxDistance_ && model)
    {
        RaycastResult res;
        res.distance = M_MAX_FLOAT;

        // Perform raycast against each bone in its local space
        const std::vector<ModelBone>& modelBones = model->Bones();

        for (size_t i = 0; i < bones.size(); ++i)
        {
            if (!modelBones[i].useBounds)
                continue;

            const Matrix3x4& transform = bones[i]->WorldTransform();
            Ray localRay = ray.Transformed(transform.Inverse());
            float localDistance = localRay.HitDistance(modelBones[i].bounds);

            if (localDistance < M_MAX_FLOAT)
            {
                // If has a hit, transform it back to world space
                Vector3 hitPosition = transform * (localRay.origin + localDistance * localRay.direction);
                float hitDistance = (hitPosition - ray.origin).Length();

                if (hitDistance < maxDistance_ && hitDistance < res.distance)
                {
                    res.position = hitPosition;
                    // TODO: hit normal not calculated correctly
                    res.normal = -ray.direction;
                    res.distance = hitDistance;
                    res.drawable = const_cast<AnimatedModel*>(this);
                    res.subObject = (uint32_t)i;
                }
            }
        }

        if (res.distance < maxDistance_)
            dest.push_back(res);
    }
}

void AnimatedModel::RenderDebug(DebugRenderer* debug) const
{
    debug->AddBoundingBox(scene->worldBounds[id], Color::GREEN, false);

    for (size_t i = 0; i < bones.size(); ++i)
    {
        // Skip the root bone, as it has no sensible connection point
        Node* bone = bones[i];
        if (bone != rootBone)
            debug->AddLine(bone->WorldPosition(), bone->Parent()->WorldPosition(), Color::WHITE, false);
    }
}

void AnimatedModel::UpdateBounds()
{
    // If no model, just define as a point
    if (bones.empty())
    {
        scene->worldBounds[id].Define(WorldTransform().Translation());
        return;
    }

    // Use a temp box to make sure other threads don't see a work-in-progress
    BoundingBox tempBounds;

    const std::vector<ModelBone>& modelBones = model->Bones();
    for (size_t i = 0; i < bones.size(); ++i)
    {
        const ModelBone& modelBone = modelBones[i];
        if (modelBone.useBounds)
            tempBounds.Merge(modelBone.bounds.Transformed(bones[i]->WorldTransform()));
    }

    scene->worldBounds[id] = tempBounds;
    lastBoundsUpdateFrame = Gfx::CurrentFrame();
}

void AnimatedModel::CheckUpdateSkinning(uint32_t threadIndex)
{
    if (bones.empty())
        return;

    uint32_t currentFrame = Gfx::CurrentFrame();
    bool skinningUpdated = false;

    const std::vector<ModelBone>& modelBones = model->Bones();

    // Check if bones have moved, update skinning as necessary
    for (size_t i = 0; i < bones.size(); ++i)
    {
        Node* bone = bones[i];

        if (IsFrameNewer(bone->LastUpdateFrame(), lastSkinningUpdateFrame))
        {
            const Matrix3x4& worldTransform = bone->WorldTransform();
            const ModelBone& modelBone = modelBones[i];
            skinMatrices[i] = worldTransform * modelBone.offsetMatrix;
            skinningUpdated = true;
        }
    }

    // If skinning changes, mark node changed for shadow map caching. Also update bounds if not updated yet
    // (we lack mechanism to properly the dirty the root node as a result of any bone node moving, but tracking them
    // and ensuring there aren't redundant updates of this component as a result would be more complex)
    if (skinningUpdated)
    {
        lastSkinningUpdateFrame = scene->localTransforms[id].lastUpdateFrame = currentFrame;
        if (lastBoundsUpdateFrame != currentFrame)
        {
            UpdateBounds();
            // Reinsert if no longer fits the octant, otherwise update the octant content bounds
            scene->GetOctree()->QueueUpdate(threadIndex, this);
        }
    }
}

void AnimatedModel::CreateBones()
{
    ZoneScoped;

    if (!model)
    {
        RemoveBones();
        return;
    }

    const std::vector<ModelBone>& modelBones = model->Bones();
    if (bones.size() != modelBones.size())
        RemoveBones();

    size_t numBones = modelBones.size();
    if (numBones > MAX_BONES)
        numBones = MAX_BONES;

    skinMatrices = new Matrix3x4[numBones];
    bones.resize(numBones);

    Node* node = GetNode();

    // Try to find each existing bone from scene hierarchy, if not found create new
    for (size_t i = 0; i < numBones; ++i)
    {
        const ModelBone& modelBone = modelBones[i];
        bones[i] = node->FindChild(modelBone.nameHash);

        if (!bones[i])
        {
            bones[i] = node->CreateChild(modelBone.name);
            bones[i]->SetTransform(modelBone.initialPosition, modelBone.initialRotation, modelBone.initialScale);
        }
    }

    // Loop through bones again to set the correct parents
    for (size_t i = 0; i < numBones; ++i)
    {
        const ModelBone& modelBone = modelBones[i];
        // Parent index may be out of range if bone count was clamped to the maximum
        if (modelBone.parentIndex == i)
            rootBone = bones[i];
        else if (modelBone.parentIndex < numBones)
            bones[i]->SetParent(bones[modelBone.parentIndex]);
    }
}

void AnimatedModel::RemoveBones()
{
    if (rootBone)
    {
        rootBone->RemoveSelf();
        rootBone = nullptr;
    }

    bones.clear();
    skinMatrices.Reset();
}

void AnimatedModel::SetAnimationStatesAttr(const JSONValue& value)
{
    RemoveAllAnimationStates();

    for (size_t i = 0; i < value.Size(); ++i)
    {
        const JSONValue& state = value[i];
        if (state.Size() < 6)
            continue;

        Animation* animation = Cache::Load<Animation>(state[0].GetString());
        AnimationState* animState = AddAnimationState(animation);
        if (!animState)
            continue;

        animState->SetStartNode(GetNode()->FindChild(state[1].GetString()));
        animState->SetLooped(state[2].GetBool());
        animState->SetWeight((float)state[3].GetNumber());
        animState->SetTime((float)state[4].GetNumber());
        animState->SetSpeed((float)state[5].GetNumber());
    }
}

JSONValue AnimatedModel::AnimationStatesAttr() const
{
    JSONValue states;

    for (auto it = animationStates.begin(); it != animationStates.end(); ++it)
    {
        AnimationState* animState = *it;
        JSONValue state;
        state.Push(animState->GetAnimation() ? animState->GetAnimation()->Name() : "");
        state.Push(animState->StartNode() ? animState->StartNode()->Name() : "");
        state.Push(animState->IsLooped());
        // TODO could serialize weight fade accurately
        state.Push(animState->IsFading() ? animState->TargetWeight() : animState->Weight());
        state.Push(animState->Time());
        state.Push(animState->Speed());
        states.Push(state);
    }

    return states;
}
