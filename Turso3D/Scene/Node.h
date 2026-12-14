// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Scene.h"
#include "Serializable.h"

class Component;
class Scene;

enum TransformSpace
{
    TS_LOCAL = 0,
    TS_PARENT,
    TS_WORLD
};

/// %Scene node. Nodes can hold one of each kind of Component - drawable, physical and logic. Create child nodes or use composition within a logic component when more components are needed.
class Node : public Serializable
{
    OBJECT(TYPEID_NODE, Node);

public:
    Node();
    ~Node() override;

    static void Register();

    void Load(Stream& source, ObjectResolver& resolver) override;
    void Save(Stream& dest) override;
    void LoadJSON(const JSONValue& source, ObjectResolver& resolver) override;
    void SaveJSON(JSONValue& dest) override;
    uint32_t Id() const { return id; }

    void SetName(const std::string& name) { scene->names[id] = name; scene->nameHashes[id] = StringHash(name); }
    void SetName(const char* name) { scene->names[id] = name; scene->nameHashes[id] = StringHash(name); }
    /// Temporary nodes will not be serialized.
    void SetTemporary(bool enable) { temporary = enable; } 

    Node* CreateChild(const std::string& name = JSONValue::emptyString);
    Node* CreateChild(const char* name);
    /// Return an immediate child with the name, or create it if not found.
    Node* FindOrCreateChild(const std::string& name = JSONValue::emptyString);
    /// Return an immediate child with the name, or create it if not found.
    Node* FindOrCreateChild(const char* name);
    /// Remove a child node immediately, or on the next scene update if called during threaded PostUpdate.
    void RemoveChild(Node* child);
    void RemoveAllChildren();
    /// Remove self and children. Immediate = true is only effective on the main thread and should be used with care. Non-immediate remove runs on the next scene update.
    void RemoveSelf(bool immediate = false);
    /// Change parent, keeping the local transform. Null parents to the scene root. Cyclical parenting is refused.
    void SetParent(Node* newParent);

    /// Create a component by typeid. A node holds one drawable, one physical and one logic component; an existing component of the same category is replaced, unless already of the same type, in which case it is returned. Return null if the type is not registered. Not allowed during threaded PostUpdate.
    Component* CreateComponent(uint32_t typeId);
    void RemoveComponent(uint32_t typeId);
    void RemoveAllComponents();

    void SetPosition(const Vector3& newPosition) { scene->localTransforms[id].position = newPosition; MarkDirty(); }
    void SetRotation(const Quaternion& newRotation) { scene->localTransforms[id].rotation = newRotation; MarkDirty(); }
    /// Set rotation so that the forward (Z) axis points to the direction in parent space.
    void SetDirection(const Vector3& newDirection) { scene->localTransforms[id].rotation = Quaternion(Vector3::FORWARD, newDirection); MarkDirty(); }
    void SetScale(const Vector3& newScale) { scene->localTransforms[id].scale = newScale; MarkDirty(); }
    void SetScale(float newScale) { scene->localTransforms[id].scale = Vector3::ONE * newScale; MarkDirty(); }
    void SetTransform(const Vector3& newPosition, const Quaternion& newRotation) { LocalTransform& local = scene->localTransforms[id]; local.position = newPosition; local.rotation = newRotation; MarkDirty(); }
    void SetTransform(const Vector3& newPosition, const Quaternion& newRotation, const Vector3& newScale) { LocalTransform& local = scene->localTransforms[id]; local.position = newPosition; local.rotation = newRotation; local.scale = newScale; MarkDirty(); }
    void SetTransform(const Vector3& newPosition, const Quaternion& newRotation, float newScale) { LocalTransform& local = scene->localTransforms[id]; local.position = newPosition; local.rotation = newRotation; local.scale = Vector3::ONE * newScale; MarkDirty(); }
    void SetWorldPosition(const Vector3& newPosition);
    void SetWorldRotation(const Quaternion& newRotation);
    void SetWorldDirection(const Vector3& newDirection);
    void SetWorldScale(const Vector3& newScale);
    void SetWorldScale(float newScale);
    void SetWorldTransform(const Vector3& newPosition, const Quaternion& newRotation);
    void SetWorldTransform(const Vector3& newPosition, const Quaternion& newRotation, const Vector3& newScale);
    void SetWorldTransform(const Vector3& newPosition, const Quaternion& newRotation, float newScale);
    /// Move by a delta, which is interpreted in the given space.
    void Translate(const Vector3& delta, TransformSpace space = TS_LOCAL);
    /// Rotate by a delta, which is interpreted in the given space.
    void Rotate(const Quaternion& delta, TransformSpace space = TS_LOCAL);
    /// Rotate around a point, which is interpreted in the given space.
    void RotateAround(const Vector3& point, const Quaternion& delta, TransformSpace space = TS_LOCAL);
    /// Rotate around the X axis by degrees.
    void Pitch(float angle, TransformSpace space = TS_LOCAL);
    /// Rotate around the Y axis by degrees.
    void Yaw(float angle, TransformSpace space = TS_LOCAL);
    /// Rotate around the Z axis by degrees.
    void Roll(float angle, TransformSpace space = TS_LOCAL);
    /// Rotate so that the forward (Z) axis points to a target position, which is interpreted in the given space. Return false if the rotation could not be calculated.
    bool LookAt(const Vector3& target, const Vector3& up = Vector3::UP, TransformSpace space = TS_WORLD);
    /// Multiply the local scale.
    void ApplyScale(const Vector3& delta);
    /// Multiply the local scale uniformly.
    void ApplyScale(float delta);

    const std::string& Name() const { return scene->names[id]; }
    StringHash NameHash() const { return scene->nameHashes[id]; }
    Scene* GetScene() const { return scene; }
    Node* Parent() const { return parentId ? scene->nodes[parentId].Get() : nullptr; }
    Node* NextSibling() const { return nextSiblingId ? scene->nodes[nextSiblingId].Get() : nullptr; }
    Node* PrevSibling() const { return prevSiblingId ? scene->nodes[prevSiblingId].Get() : nullptr; }
    Node* FirstChild() const { return firstChildId ? scene->nodes[firstChildId].Get() : nullptr; }
    Node* LastChild() const { return lastChildId ? scene->nodes[lastChildId].Get() : nullptr; }
    bool IsTemporary() const { return temporary; }

    /// Children(), NumChildren() and FindChild() are potentially slow due to the intrusive hierarchy. Consider caching results.
    std::vector<Node*> Children() const;
    size_t NumChildren() const;
    /// Return number of non-temporary children, which are serialized.
    size_t NumPersistentChildren() const;
    /// Find a child by name, depth first when recursive. Empty name matches the first child. Return null if not found.
    Node* FindChild(const std::string& name = JSONValue::emptyString, bool recursive = true) const;
    Node* FindChild(const char* name, bool recursive = true) const;
    Node* FindChild(StringHash nameHash, bool recursive = true) const;
    /// Return a node's component by typeId or null if not found. If type has been registered as a derived type, querying for the base class works too.
    Component* GetComponent(uint32_t typeId) const;
    /// Find first occurrence of a component in self or in child nodes. Optionally recurse into the child hierarchy if not found.
    Component* FindComponent(uint32_t typeId, bool recursive = true) const;
    /// Return all components: drawable, physical and logic, if present.
    std::vector<Component*> Components() const;

    const Vector3& Position() const { return scene->localTransforms[id].position; }
    const Quaternion& Rotation() const { return scene->localTransforms[id].rotation; }
    Vector3 Direction() const { return scene->localTransforms[id].rotation * Vector3::FORWARD; }
    const Vector3& Scale() const { return scene->localTransforms[id].scale; }
    Matrix3x4 Transform() const { const LocalTransform& local = scene->localTransforms[id]; return Matrix3x4(local.position, local.rotation, local.scale); }
    /// Return world transform. If dirty and the scene update has not processed it yet, recalculates the transform chain.
    const Matrix3x4& WorldTransform() const;
    /// Return the local transform for direct modification. Call MarkDirty() afterward.
    LocalTransform& GetLocalTransform() { return scene->localTransforms[id]; }
    Vector3 WorldPosition() const { return WorldTransform().Translation(); }
    Quaternion WorldRotation() const { return WorldTransform().Rotation(); }
    Vector3 WorldDirection() const { return WorldRotation() * Vector3::FORWARD; }
    Vector3 WorldScale() const { return WorldTransform().Scale(); }
    /// Transform a point from local to world space.
    Vector3 LocalToWorld(const Vector3& point) const { return WorldTransform() * point; }
    /// Transform a vector from local to world space. W 0 transforms a direction, W 1 a point.
    Vector3 LocalToWorld(const Vector4& vector) const { return WorldTransform() * vector; }
    /// Transform a point from world to local space.
    Vector3 WorldToLocal(const Vector3& point) const { return WorldTransform().Inverse() * point; }
    /// Transform a vector from world to local space. W 0 transforms a direction, W 1 a point.
    Vector3 WorldToLocal(const Vector4& vector) const { return WorldTransform().Inverse() * vector; }
    /// Return the frame number on which the world transform was last updated.
    uint32_t LastUpdateFrame() const { return scene->localTransforms[id].lastUpdateFrame; }

    /// Assign to scene. Called again with non-zero old id when the scene changes the id.
    void SetScene(Scene* scene, uint32_t id, uint32_t oldId = 0);
    /// Called by Scene during EnsureUpdateOrder.
    void SetParentId(uint32_t newId) { parentId = newId; }
    /// Mark self and children for world transform update on the next scene update. Threadsafe.
    void MarkDirty();
    /// Calculates the whole transform chain, which is slow. Used when scene update has not run and transform is still dirty.
    void RecalculateWorldTransform() const;

    template <class T> T* CreateComponent() { return static_cast<T*>(CreateComponent(T::TypeIdStatic())); }
    template <class T> void RemoveComponent() { RemoveComponent(T::TypeIdStatic()); }
    template <class T> T* GetComponent() const { return static_cast<T*>(GetComponent(T::TypeIdStatic())); }
    template <class T> T* FindComponent(bool recursive = true) const { return static_cast<T*>(FindComponent(T::TypeIdStatic(), recursive)); }

private:
    Scene* scene;
    uint32_t id;
    uint32_t parentId;
    uint32_t nextSiblingId;
    uint32_t prevSiblingId;
    uint32_t firstChildId;
    uint32_t lastChildId;
    bool temporary;
    // TODO: room for more variables to keep 64byte alignment
};
