// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/Object.h"
#include "../IO/StringHash.h"

#include <vector>

class Animation;
class Node;
struct AnimationTrack;

/// Active track in an animation state with the specified target node.
struct AnimationStateTrack
{
    AnimationStateTrack();
    ~AnimationStateTrack();

    const AnimationTrack* track;
    Node* node;
    float weight;
    uint32_t keyFrame;
};

/// Active animation instance in a node hierarchy.
class AnimationState : public Object
{
    OBJECT(TYPEID_ANIMATIONSTATE, AnimationState);

public:
    AnimationState();
    ~AnimationState() override;

    void SetAnimation(Animation* animation);
    /// Set the root node of the hierarchy to animate. Tracks are matched to the node's descendants by name.
    void SetStartNode(Node* startNode);
    /// Set blending weight between 0 and 1. The animation is blended over the nodes' existing transforms, so states applied later take priority.
    void SetWeight(float weight);
    /// Begin a weight fade. A fade speed is calculated so that a fade from zero to full weight would take fadeTime seconds.
    void SetTargetWeight(float target, float fadeTime);
    /// Set time position, clamped to the animation length.
    void SetTime(float time);
    /// Set playback speed multiplier. Negative plays backward.
    void SetSpeed(float speed);
    /// Set per-track weight multiplier between 0 and 1, for example to animate only part of a skeleton.
    void SetNodeWeight(size_t index, float weight);
    /// Set per-track weight multiplier by node name.
    void SetNodeWeight(const std::string& name, float weight);
    /// Set per-track weight multiplier by node name hash.
    void SetNodeWeight(StringHash nameHash, float weight);
    void SetLooped(bool looped);

    Animation* GetAnimation() const { return animation; }
    Node* StartNode() const { return startNode; }
    float Weight() const { return weight; }
    float TargetWeight() const { return targetWeight; }
    float Time() const { return time; }
    float Speed() const { return speed; }
    float NodeWeight(size_t index) const;
    float NodeWeight(const std::string& name) const;
    float NodeWeight(StringHash nameHash) const;
    /// Return index of the track that targets a node, or M_MAX_UINT if not found.
    size_t FindTrackIndex(Node* node) const;
    /// Return index of the track that targets a node by name, or M_MAX_UINT if not found.
    size_t FindTrackIndex(const std::string& name) const;
    /// Return index of the track that targets a node by name hash, or M_MAX_UINT if not found.
    size_t FindTrackIndex(StringHash nameHash) const;
    bool IsEnabled() const { return weight > 0.0f; }
    bool IsLooped() const { return looped; }
    bool IsFading() const { return weightSpeed != 0.0f; }
    float Length() const;

    /// Progress animation and weight fades.
    void Update(float deltaTime);
    /// Apply current state to node hierarchy. By default marks the nodes dirty, but can also be applied silently.
    void Apply(bool markDirty = true);

private:
    void UpdateTime(float delta);
    void UpdateTargetWeight(float delta);

    std::vector<AnimationStateTrack> stateTracks;
    RefPtr<Animation> animation;
    Node* startNode;
    bool looped;
    float time;
    float speed;
    float weight;
    float weightSpeed;
    float targetWeight;
};
