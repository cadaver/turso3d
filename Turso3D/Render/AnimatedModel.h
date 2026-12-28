// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "StaticModel.h"

class Animation;
class AnimationState;
class Material;
class Model;
struct NodeDesc;

/// Data for resetting AnimatedModel bone transforms when applying animations. Can include both skinning and non-skinning bone nodes.
struct BoneResetData
{
    /// Target bone node.
    Node* node;
    Vector3 position;
    Quaternion rotation;
    Vector3 scale;
};

typedef std::map<StringHash, uint32_t> SkinIndexMap;

/// Renders a GPU skinned model with animations and possible LOD transitions.
class AnimatedModel : public StaticModel
{
    OBJECT(TYPEID_ANIMATEDMODEL, AnimatedModel);

public:
    AnimatedModel();
    ~AnimatedModel() override;

    static void Register();

    void SetModel(Model* model) override;
    /// Reset bones to their initial pose, then update and apply all animation states from first to last. Is not called automatically, but needs to be driven e.g. by a logic component's update.
    void Update(float deltaTime);

    /// Add an animation state, or return the existing state for the animation. If the animation is null or there is no skinned model set, return an inactive state.
    AnimationState* AddAnimationState(Animation* animation);
    void RemoveAnimationState(size_t index);
    void RemoveAnimationState(AnimationState* state);
    void RemoveAllAnimationStates();

    const std::vector<AutoPtr<AnimationState> >& AnimationStates() const { return animationStates; }
    AnimationState* GetAnimationState(size_t index) const;
    AnimationState* FindAnimationState(const std::string& name) const;
    AnimationState* FindAnimationState(const char* name) const;
    size_t NumAnimationStates() const { return animationStates.size(); }
    size_t NumBones() const { return bones.size(); }

    void PostTransformUpdate(uint32_t threadIndex) override;
    void PrepareRender(uint32_t threadIndex, MainBatchResult& dest, Camera* camera) override;
    void PrepareShadowRender(uint32_t threadIndex, BatchResult& dest, Camera* camera, Camera* shadowCamera) override;
    void Raycast(std::vector<RaycastResult>& dest, const Ray& ray, float maxDistance) const override;
    void RenderDebug(DebugRenderer* debug) const override;

protected:
    void UpdateBounds();
    /// Queue the skin matrices for copying to the per-object data, once per frame, and update skinning if needed.
    void AllocateSkinMatrices(uint32_t threadIndex, BatchResult& result, uint16_t matrixDataSize);
    void CheckUpdateSkinning(uint32_t threadIndex);
    void CreateBones();
    void CreateBonesRecursive(const NodeDesc& boneDesc, Node* parent, const SkinIndexMap& skinIndices);
    void RemoveBones();
    void SetAnimationStatesAttr(const JSONValue& value);
    JSONValue AnimationStatesAttr() const;

    uint32_t lastBoundsUpdateFrame;
    uint32_t lastSkinningUpdateFrame;
    uint32_t skinMatrixStart;
    std::atomic<uint32_t> inSkinningAlloc;
    std::vector<Node*> bones;
    AutoArrayPtr<Matrix3x4> skinMatrices;
    std::vector<BoneResetData> boneResetData;
    std::vector<AutoPtr<AnimationState> > animationStates;
    Node* rootBone;
};
