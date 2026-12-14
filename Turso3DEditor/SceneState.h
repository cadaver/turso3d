// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "IO/JSONValue.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

class Component;
class Node;
class Scene;
class Serializable;

/// Recorded type and attributes of an object, in the binary serialization format to be exact.
struct ObjectState
{
    ObjectState() :
        typeId(0)
    {
    }

    bool operator == (const ObjectState& rhs) const { return typeId == rhs.typeId && attributes == rhs.attributes; }
    bool operator != (const ObjectState& rhs) const { return !(*this == rhs); }

    /// Object type, or 0 if does not exist.
    uint32_t typeId;
    std::vector<uint8_t> attributes;
};

/// Recorded scene node with its components.
struct NodeState
{
    static const size_t NUM_COMPONENTS = 3;

    bool operator == (const NodeState& rhs) const;
    bool operator != (const NodeState& rhs) const { return !(*this == rhs); }

    uint32_t parentId;
    ObjectState node;
    /// Drawable, physical and logic component.
    ObjectState components[NUM_COMPONENTS];
    std::vector<JSONValue> unknownComponents;
    /// Child node ids in order.
    std::vector<uint32_t> children;
};

/// Recorded scene node before and after an edit. Null if did not exist.
struct NodeChange
{
    uint32_t id;
    std::shared_ptr<const NodeState> before;
    std::shared_ptr<const NodeState> after;
};

/// Recorded object belonging to the scene itself before and after an edit.
struct SceneObjectChange
{
    size_t index;
    ObjectState before;
    ObjectState after;
};

/// Difference between two recorded scene states.
struct SceneChange
{
    bool Empty() const { return nodes.empty() && objects.empty(); }

    std::vector<NodeChange> nodes;
    std::vector<SceneObjectChange> objects;
};

/// Recorded contents of a scene, for finding out what was edited and for restoring it. Nodes keep their ids when restored, so that references between them stay valid. Temporary nodes are not recorded.
class SceneState
{
public:
    /// Octree, physics world and light environment.
    static const size_t NUM_OBJECTS = 3;

    /// Record the scene's current contents. Return the difference to the previously recorded.
    SceneChange Capture(Scene* scene);
    /// Change the recorded contents by applying a difference, or reverting it. The scene itself is not modified.
    void Patch(const SceneChange& change, bool revert);
    /// Modify the scene to equal the recorded contents. Unchanged nodes and components are left as is. Return true on success.
    bool Restore(Scene* scene) const;

private:
    typedef std::map<uint32_t, std::shared_ptr<const NodeState> > NodeStateMap;

    void RestoreChanges(Scene* scene, const SceneChange& change) const;
    /// Return id of the topmost parent in the recorded contents.
    uint32_t RootId(uint32_t id) const;
    const NodeState* FindNode(uint32_t id) const;

    static Serializable* SceneObject(Scene* scene, size_t index);

    NodeStateMap nodes;
    ObjectState objects[NUM_OBJECTS];
};

/// Call a function that may move, rename or remove bones in the hierarchy that the node belongs to. Animated models in the hierarchy are recreated to not be left with outdated pointers to the bones. Bones that they no longer find are created again, like when loading the scene.
void ModifyBoneHierarchy(Scene* scene, Node* node, const std::function<void()>& function, Component* excludeModel = nullptr);
