// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Serializable.h"
#include "../Base/SpinLock.h"
#include "../IO/JSONValue.h"
#include "../IO/StringHash.h"
#include "../Math/BoundingBox.h"
#include "../Math/Matrix3x4.h"

#include <map>
#include <set>

static const size_t NODE_BIT_SIZE = 64;
static const size_t NODE_BIT_MASK = 63;
static const size_t NODE_BIT_SHIFT = 6;
static const size_t NODE_PAGE_SHIFT = 12;

static const float DEFAULT_MAX_DELTATIME = 0.1f; // 10 fps

class Component;
class LightEnvironment;
class Logic;
class Node;
class Octree;
class PhysicsWorld;
struct UpdateDrawablesTask;
struct UpdateNodesTask;
struct PostUpdateLogicTask;
struct UpdatePhysicsTask;

/// %Scene node's current local transform and parent node id.
struct LocalTransform
{
    LocalTransform() :
        position(Vector3::ZERO),
        rotation(Quaternion::IDENTITY),
        scale(Vector3::ONE),
        parentId(0),
        lastUpdateFrame(0)
    {
    }

    Vector3 position;
    Quaternion rotation;
    Vector3 scale;
    uint32_t parentId;
    /// Frame number on which the world transform was last recalculated.
    uint32_t lastUpdateFrame;
};

/// %Scene graph with node and component storage. Always includes an Octree and a PhysicsWorld for rendering and physics simulation.
class Scene : public Object
{
    friend struct PostUpdateLogicTask;
    friend struct UpdatePhysicsTask;

    OBJECT(TYPEID_SCENE, Scene);

public:
    Scene();
    ~Scene() override;

    static void Register();

    /// Clear and load from the binary format. Components of unregistered types are dropped. Optionally return the mapping from saved node ids to the loaded nodes. Return true on success.
    bool Load(Stream& src, ObjectResolver* idMapping = nullptr);
    /// Save in the binary format. Temporary nodes and preserved unknown components are skipped. If extra data is set, it is also saved.
    bool Save(Stream& dest);
    /// Clear and load from JSON. Components of unregistered types are preserved for saving back to JSON. Optionally return the mapping from saved node ids to the loaded nodes. Return true on success.
    bool LoadJSON(Stream& src, ObjectResolver* idMapping = nullptr);
    /// Clear and load from already parsed JSON. Otherwise same as loading from a stream.
    bool LoadJSON(const JSONValue& src, ObjectResolver* idMapping = nullptr);
    /// Save as JSON. Temporary nodes are skipped. If extra data is set, it is also saved.
    bool SaveJSON(Stream& dest);
    /// Load a node hierarchy from the binary format as a new node, without clearing the scene. Null parent creates it on the root level. Optionally return the mapping from saved node ids to the new nodes.
    Node* Instantiate(Stream& src, Node* parent = nullptr, ObjectResolver* idMapping = nullptr);
    /// Load a node hierarchy from JSON as a new node, without clearing the scene. Null parent creates it on the root level. Optionally return the mapping from saved node ids to the new nodes.
    Node* InstantiateJSON(const JSONValue& src, Node* parent = nullptr, ObjectResolver* idMapping = nullptr);
    /// Load a node hierarchy from JSON as a new node, without clearing the scene. Null parent creates it on the root level. Optionally return the mapping from saved node ids to the new nodes.
    Node* InstantiateJSON(Stream& src, Node* parent = nullptr, ObjectResolver* idMapping = nullptr);

    /// Process queued removals from last frame, call logic components' update with deltatime, update changed node transforms, and finally notify drawables of changed transforms. Deltatime is clamped to the max deltatime.
    void Update(float deltaTime);
    /// Begin logic components' post-updates and physics simulation simultaneously in worker threads and return immediately. Gfx::Present() ensures that threaded work is finished for the frame.
    void PostUpdate(float deltaTime);
    /// Update changed node transforms and notify drawables without running any logic or physics. Called by Update(). Call directly instead of Update() to show a scene that is being edited.
    void UpdateTransforms();
    /// Set max deltatime to avoid large simulation steps after a frame hitch. Default 0.1 seconds.
    void SetMaxDeltaTime(float maxTime);
    /// Manually remove all nodes in the remove queue. Normally does not need to be called.
    void ProcessRemoveQueue();

    /// Create a node, optionally as a child of a parent. Not allowed during threaded PostUpdate.
    Node* CreateNode(const std::string& name = JSONValue::emptyString, Node* parent = nullptr);
    Node* CreateNode(const char* name, Node* parent = nullptr);
    /// Create a root level node with a specific id, for example to restore a removed node. Return null if the id is in use.
    Node* CreateNodeWithId(uint32_t id, const std::string& name = JSONValue::emptyString);
    /// Remove a node and its children. Non-immediate removal, or removal during threaded PostUpdate, is queued for the next Update().
    void RemoveNode(Node* node, bool immediate = false);
    /// Remove all nodes. Return false if not allowed due to threaded PostUpdate.
    bool Clear();
    /// Set extra data to serialize.
    void SetData(const JSONValue& data_) { data = data_; }

    /// Return node by id, or null if not found.
    Node* GetNode(uint32_t id) const;
    /// Return a free node id that is higher than the parent's, for parent-before-child transform update order.
    uint32_t GetFreeNodeId(uint32_t parentId);
    /// Find a node by name, or null if not found.
    Node* FindNode(const std::string& name) const;
    Node* FindNode(const char* name) const;
    /// Find all components of type or derived type in the scene.
    std::vector<Component*> FindComponents(uint32_t typeId);
    Octree* GetOctree() { return octree; }
    PhysicsWorld* GetPhysicsWorld() { return physicsWorld; }
    LightEnvironment* GetLightEnvironment() { return lightEnvironment; }
    float MaxDeltaTime() const { return maxDeltaTime; }
    /// Return whether threaded PostUpdate is in progress, during which nodes and components can not be created or removed.
    bool InPostUpdate() const { return pendingPostUpdateTasks.load() > 0; }
    /// Return extra deserialized data.
    const JSONValue& Data() const { return data; }
    /// Return whether nodes have components of unregistered types, preserved from a JSON load. Node ids stored in their attributes are not updated, and may refer to wrong nodes when saved.
    bool HasUnknownComponents() const { return unknownComponents.size() > 0; }

    /// Ensure that a child node has higher id than its parent for correct transform updates. Called internally by Node.
    void EnsureUpdateOrder(Node* node, uint32_t parentId);
    /// Resolve cross-node references in the loaded node(s).
    void PostLoad(const ObjectResolver& resolver);

    // Node data in structure-of-arrays form, indexed by node id. Id 0 is unused and means "no node".
    std::vector<AutoPtr<Node> > nodes;
    std::vector<std::string> names;
    std::vector<StringHash> nameHashes;
    std::vector<LocalTransform> localTransforms;
    std::vector<Matrix3x4> worldTransforms;
    std::vector<BoundingBox> worldBounds;
    std::vector<AutoPtr<Component> > drawables;
    std::vector<AutoPtr<Component> > physicals;
    std::vector<AutoPtr<Component> > logics;
    std::vector<uint32_t> lastVisible;
    
    // Bit storage for nodes with dirty transform
    std::vector<uint64_t> dirtyBits;
    std::vector<uint64_t> dirtyPages;

    // Bit storage for logic component main thread updates, and list of threaded post-updated logic components
    std::vector<uint64_t> logicUpdateBits;
    std::vector<uint64_t> logicUpdatePages;
    std::vector<Logic*> logicPostUpdates;
    std::vector<Logic*> logicPostViewUpdates;
    
    // Node id's that can be reused
    std::set<uint32_t> freeNodeIds;

    // JSON data of components whose type was not registered on load, by node id
    std::map<uint32_t, std::vector<JSONValue> > unknownComponents;

    template <class T> std::vector<T*> FindComponents() { std::vector<T*> ret; auto components = FindComponents(T::TypeIdStatic()); for (auto component : components) ret.push_back(static_cast<T*>(component)); return ret; }

private:
    void StoreNodeData(uint32_t id, Node* node, const std::string& name = JSONValue::emptyString, const LocalTransform& localTransform = LocalTransform(), const Matrix3x4& worldTransform = Matrix3x4::IDENTITY, 
        Component* drawable = nullptr, Component* physical = nullptr, Component* logic = nullptr, uint32_t lastVisible = 0);
    void ResetArrays();
    void UpdateLogicComponents(float deltaTime);

    AutoPtr<Octree> octree;
    AutoPtr<PhysicsWorld> physicsWorld;
    AutoPtr<LightEnvironment> lightEnvironment;
    std::vector<AutoPtr<UpdateNodesTask> > updateNodesTasks;
    std::vector<AutoPtr<UpdateDrawablesTask> > updateDrawablesTasks;
    std::vector<AutoPtr<PostUpdateLogicTask> > postUpdateLogicTasks;
    AutoPtr<UpdatePhysicsTask> updatePhysicsTask;
    std::atomic<size_t> pendingPostUpdateTasks;
    std::vector<uint32_t> removeQueue;
    SpinLock removeQueueLock;
    float maxDeltaTime;
    JSONValue data;
};
