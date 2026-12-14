// For conditions of distribution and use, see copyright notice in License.txt

#include "Logic.h"
#include "Node.h"
#include "../Base/ThreadUtils.h"
#include "../IO/Log.h"
#include "../Render/Drawable.h"

Node::Node() :
    scene(nullptr),
    id(0),
    parentId(0),
    nextSiblingId(0),
    prevSiblingId(0),
    firstChildId(0),
    lastChildId(0),
    temporary(false)
{
}

Node::~Node()
{
    if (scene)
    {
        RemoveAllComponents();
        RemoveAllChildren();
        SetParent(nullptr);
        // Note: for now node arrays are never compacted until full scene clear
        scene->freeNodeIds.insert(id);

        // Clear dirty bit so that no "ghost nodes" are touched in next update
        uint64_t dirtyBit = 1ULL << (id & NODE_BIT_MASK);
        uint32_t idx = id >> NODE_BIT_SHIFT;
        scene->dirtyBits[idx] &= ~dirtyBit;
    }
}

void Node::Register()
{
    RegisterType<Node>();
    RegisterRefAttribute("name", &Node::Name, &Node::SetName);
    RegisterRefAttribute("position", &Node::Position, &Node::SetPosition, Vector3::ZERO);
    RegisterRefAttribute("rotation", &Node::Rotation, &Node::SetRotation, Quaternion::IDENTITY);
    RegisterRefAttribute("scale", &Node::Scale, &Node::SetScale, Vector3::ONE);
}

void Node::Load(Stream& source, ObjectResolver& resolver)
{
    uint32_t oldId = source.Read<uint32_t>();
    resolver[oldId] = this;

    Serializable::Load(source, resolver);

    // Load children first so we can depend on them in our own components (e.g. AnimatedModel can find bones)
    size_t numChildren = source.ReadVLE();
    for (size_t i = 0; i < numChildren; ++i)
    {
        Node* child = CreateChild();
        child->Load(source, resolver);
    }

    size_t numComponents = source.ReadVLE();
    for (size_t i = 0; i < numComponents; ++i)
    {
        uint32_t typeId = source.ReadVLE();

        Component* component = CreateComponent(typeId);
        if (component)
            component->Load(source, resolver);
        else
            Serializable::Skip(source);
    }
}

void Node::Save(Stream& dest)
{
    dest.Write<uint32_t>(id);

    Serializable::Save(dest);

    dest.WriteVLE((uint32_t)NumPersistentChildren());

    Node* child = FirstChild();
    while (child)
    {
        if (!child->IsTemporary())
            child->Save(dest);
        child = child->NextSibling();
    }
    
    std::vector<Component*> components = Components();
    dest.WriteVLE((uint32_t)components.size());

    for (auto it = components.begin(); it != components.end(); ++it)
    {
        Component* component = *it;
        dest.WriteVLE(component->TypeId());
        component->Save(dest);
    }
}

void Node::LoadJSON(const JSONValue& source, ObjectResolver& resolver)
{
    uint32_t oldId = (uint32_t)source["id"].GetNumber();
    resolver[oldId] = this;

    Serializable::LoadJSON(source, resolver);

    const JSONArray& childArray = source["children"].GetArray();

    // Load children first so we can depend on them in our own components (e.g. AnimatedModel can find bones)
    for (auto it = childArray.begin(); it != childArray.end(); ++it)
    {
        Node* child = CreateChild();
        child->LoadJSON(*it, resolver);
    }

    const JSONArray& componentArray = source["components"].GetArray();

    for (auto it = componentArray.begin(); it != componentArray.end(); ++it)
    {
        const std::string& typeName = (*it)["type"].GetString();
        uint32_t typeId = Object::FindTypeId(typeName);

        Component* component = CreateComponent(typeId);
        if (component)
            component->LoadJSON(*it, resolver);
        else
            scene->unknownComponents[id].push_back(*it); // Preserve the data to not lose it on save
    }
}

void Node::SaveJSON(JSONValue& dest)
{
    dest["id"] = id;
    Serializable::SaveJSON(dest);

    if (firstChildId)
    {
        JSONValue& childArray = dest["children"];

        Node* child = FirstChild();
        while (child)
        {
            if (!child->IsTemporary())
            {
                JSONValue childDest;
                child->SaveJSON(childDest);
                childArray.Push(childDest);
            }
            child = child->NextSibling();
        }
    }

    std::vector<Component*> components = Components();
    auto unknownIt = scene->unknownComponents.find(id);
    bool hasUnknown = unknownIt != scene->unknownComponents.end();

    if (components.size() || hasUnknown)
    {
        JSONValue& componentArray = dest["components"];

        for (auto it = components.begin(); it != components.end(); ++it)
        {
            Component* component = *it;

            JSONValue componentDest;
            componentDest["type"] = component->TypeName();
            component->SaveJSON(componentDest);
            componentArray.Push(componentDest);
        }

        if (hasUnknown)
        {
            for (auto it = unknownIt->second.begin(); it != unknownIt->second.end(); ++it)
                componentArray.Push(*it);
        }
    }
}

Node* Node::CreateChild(const std::string& name)
{
    return scene->CreateNode(name, this);
}

Node* Node::CreateChild(const char* name)
{
    return scene->CreateNode(name, this);
}

Node* Node::FindOrCreateChild(const std::string& name)
{
    Node* existing = FindChild(name, false);
    return existing ? existing : CreateChild(name);
}

Node* Node::FindOrCreateChild(const char* name)
{
    Node* existing = FindChild(name, false);
    return existing ? existing : CreateChild(name);
}

void Node::RemoveChild(Node* child)
{
    // Verify that is actually a child node. Attempt immediate remove but defer to queue during postupdate
    if (child->parentId == id)
        scene->RemoveNode(child, true);
}

void Node::RemoveAllChildren()
{
    // Deferred removal if called during PostUpdate
    if (scene->InPostUpdate())
    {
        Node* child = FirstChild();
        while (child)
        {
            scene->RemoveNode(child);
            child = child->NextSibling();
        }
        return;
    }

    Node* child = FirstChild();

    while (child)
    {
        // Forcibly reset the parent first so that the child node doesn't do unnecessary sibling management (all of them will be gone)
        Node* next = child->NextSibling();
        child->parentId = 0;
        child->nextSiblingId = 0;
        child->prevSiblingId = 0;
        scene->nodes[child->id].Reset();
        child = next;
    }

    firstChildId = lastChildId = 0;
}

void Node::RemoveSelf(bool immediate)
{
    scene->RemoveNode(this, immediate);
}

void Node::SetParent(Node* newParent)
{
    uint32_t newParentId = newParent ? newParent->id : 0;
    if (newParentId == parentId)
        return;

    // Disallow parenting to self or own descendant, which would create a cycle
    for (Node* ancestor = newParent; ancestor; ancestor = ancestor->Parent())
    {
        if (ancestor == this)
        {
            LOGWARNING("Self or cyclical parenting attempted on node " + Name());
            return;
        }
    }

    if (parentId)
    {
        // Parent and siblings may be null at scene clear time
        Node* oldParent = scene->nodes[parentId];
        if (oldParent->firstChildId == id)
            oldParent->firstChildId = nextSiblingId;
        if (oldParent->lastChildId == id)
            oldParent->lastChildId = prevSiblingId;
        if (nextSiblingId)
            scene->nodes[nextSiblingId]->prevSiblingId = prevSiblingId;
        if (prevSiblingId)
            scene->nodes[prevSiblingId]->nextSiblingId = nextSiblingId;
    }

    parentId = newParentId;
    scene->localTransforms[id].parentId = newParentId;
    nextSiblingId = prevSiblingId = 0;

    if (newParent)
    {
        if (id < newParentId)
            scene->EnsureUpdateOrder(this, newParentId);

        if (!newParent->firstChildId)
            newParent->firstChildId = newParent->lastChildId = id;
        else
        {
            prevSiblingId = newParent->lastChildId;
            newParent->lastChildId = id;
            scene->nodes[prevSiblingId]->nextSiblingId = id;
        }
    }

    MarkDirty();
}

Component* Node::CreateComponent(uint32_t typeId)
{
    if (scene->InPostUpdate())
    {
        LOGERROR("Components can not be created during threaded PostUpdate");
        return nullptr;
    }

    if (typeId >= TYPEID_LOGIC)
    {
        if (!scene->logics[id] || scene->logics[id]->TypeId() != typeId)
        {
            Component* component = static_cast<Component*>(Object::Allocate(typeId));
            if (!component)
                return nullptr;
            scene->logics[id] = component;
            component->SetScene(scene, id);
        }
        return scene->logics[id];
    }
    else if (typeId >= TYPEID_PHYSICAL)
    {
        if (!scene->physicals[id] || scene->physicals[id]->TypeId() != typeId)
        {
            Component* component = static_cast<Component*>(Object::Allocate(typeId));
            if (!component)
                return nullptr;
            scene->physicals[id] = component;
            component->SetScene(scene, id);
        }
        return scene->physicals[id];
    }
    else if (typeId >= TYPEID_DRAWABLE)
    {
        if (!scene->drawables[id] || scene->drawables[id]->TypeId() != typeId)
        {
            Component* component = static_cast<Component*>(Object::Allocate(typeId));
            if (!component)
                return nullptr;
            scene->drawables[id] = component;
            component->SetScene(scene, id);
        }
        return scene->drawables[id];
    }

    return nullptr;
}

void Node::RemoveComponent(uint32_t typeId)
{
    if (scene->InPostUpdate())
    {
        LOGERROR("Components can not be removed during threaded PostUpdate");
        return;
    }

    if (typeId >= TYPEID_LOGIC)
        scene->logics[id].Reset();
    else if (typeId >= TYPEID_PHYSICAL)
        scene->physicals[id].Reset();
    else if (typeId >= TYPEID_DRAWABLE)
        scene->drawables[id].Reset();
}

void Node::RemoveAllComponents()
{
    if (scene->InPostUpdate())
    {
        LOGERROR("Components can not be removed during threaded PostUpdate");
        return;
    }

    scene->drawables[id].Reset();
    scene->physicals[id].Reset();
    scene->logics[id].Reset();
    scene->unknownComponents.erase(id);
}

void Node::SetWorldPosition(const Vector3& newPosition)
{
    SetPosition(parentId ? Parent()->WorldTransform().Inverse() * newPosition : newPosition);
}

void Node::SetWorldRotation(const Quaternion& newRotation)
{
    SetRotation(parentId ? Parent()->WorldRotation().Inverse() * newRotation : newRotation);
}

void Node::SetWorldDirection(const Vector3& newDirection)
{
    SetDirection(parentId ? Parent()->WorldRotation().Inverse() * newDirection : newDirection);
}

void Node::SetWorldScale(const Vector3& newScale)
{
    SetScale(parentId ? newScale / Parent()->WorldScale() : newScale);
}

void Node::SetWorldScale(float newScale)
{
    SetWorldScale(Vector3(newScale, newScale, newScale));
}

void Node::SetWorldTransform(const Vector3& newPosition, const Quaternion& newRotation)
{
    if (parentId)
    {
        Node* parent = scene->nodes[parentId];
        Vector3 localPosition = parent->WorldTransform().Inverse() * newPosition;
        Quaternion localRotation = parent->WorldRotation().Inverse() * newRotation;
        SetTransform(localPosition, localRotation);
    }
    else
        SetTransform(newPosition, newRotation);
}

void Node::SetWorldTransform(const Vector3& newPosition, const Quaternion& newRotation, const Vector3& newScale)
{
    if (parentId)
    {
        Node* parent = scene->nodes[parentId];
        Vector3 localPosition = parent->WorldTransform().Inverse() * newPosition;
        Quaternion localRotation = parent->WorldRotation().Inverse() * newRotation;
        Vector3 localScale = newScale / parent->WorldScale();
        SetTransform(localPosition, localRotation, localScale);
    }
    else
        SetTransform(newPosition, newRotation, newScale);
}

void Node::SetWorldTransform(const Vector3& newPosition, const Quaternion& newRotation, float newScale)
{
    SetWorldTransform(newPosition, newRotation, Vector3(newScale, newScale, newScale));
}

void Node::Translate(const Vector3& delta, TransformSpace space)
{
    LocalTransform& local = scene->localTransforms[id];

    switch (space)
    {
    case TS_LOCAL:
        // Note: local space translation disregards local scale for scale-independent movement speed
        local.position += local.rotation * delta;
        break;

    case TS_PARENT:
        local.position += delta;
        break;

    case TS_WORLD:
        if (!parentId)
            local.position += delta;
        else
            local.position += Parent()->WorldTransform().Inverse() * Vector4(delta, 0.0f);
        break;
    }

    MarkDirty();
}

void Node::Rotate(const Quaternion& delta, TransformSpace space)
{
    LocalTransform& local = scene->localTransforms[id];

    switch (space)
    {
    case TS_LOCAL:
        local.rotation = (local.rotation * delta);
        break;

    case TS_PARENT:
        local.rotation = (delta * local.rotation);
        break;

    case TS_WORLD:
        if (!parentId)
            local.rotation = (delta * local.rotation);
        else
        {
            Quaternion worldRotation = WorldRotation();
            local.rotation = local.rotation * worldRotation.Inverse() * delta * worldRotation;
        }
        break;
    }

    local.rotation.Normalize();
    MarkDirty();
}

void Node::RotateAround(const Vector3& point, const Quaternion& delta, TransformSpace space)
{
    LocalTransform& local = scene->localTransforms[id];
    Vector3 parentSpacePoint;
    Quaternion oldRotation = local.rotation;

    switch (space)
    {
    case TS_LOCAL:
        parentSpacePoint = Transform() * point;
        local.rotation = (local.rotation * delta);
        break;

    case TS_PARENT:
        parentSpacePoint = point;
        local.rotation = (delta * local.rotation);
        break;

    case TS_WORLD:
        if (!parentId)
        {
            parentSpacePoint = point;
            local.rotation = (delta * local.rotation);
        }
        else
        {
            parentSpacePoint = Parent()->WorldTransform().Inverse() * point;
            Quaternion worldRotation = WorldRotation();
            local.rotation = local.rotation * worldRotation.Inverse() * delta * worldRotation;
        }
        break;
    }

    Vector3 oldRelativePos = oldRotation.Inverse() * (local.position - parentSpacePoint);
    local.rotation.Normalize();
    local.position = local.rotation * oldRelativePos + parentSpacePoint;
    MarkDirty();
}

void Node::Yaw(float angle, TransformSpace space)
{
    Rotate(Quaternion(angle, Vector3::UP), space);
}

void Node::Pitch(float angle, TransformSpace space)
{
    Rotate(Quaternion(angle, Vector3::RIGHT), space);
}

void Node::Roll(float angle, TransformSpace space)
{
    Rotate(Quaternion(angle, Vector3::FORWARD), space);
}

bool Node::LookAt(const Vector3& target, const Vector3& up, TransformSpace space)
{
    Vector3 worldSpaceTarget;

    switch (space)
    {
    case TS_LOCAL:
        worldSpaceTarget = WorldTransform() * target;
        break;

    case TS_PARENT:
        worldSpaceTarget = !parentId ? target : Parent()->WorldTransform() * target;
        break;

    case TS_WORLD:
        worldSpaceTarget = target;
        break;
    }

    Vector3 lookDir = worldSpaceTarget - WorldPosition();
    // Check if target is very close, in that case can not reliably calculate lookat direction
    if (lookDir.Equals(Vector3::ZERO))
        return false;
    Quaternion newRotation;
    // Do nothing if setting look rotation failed
    if (!newRotation.FromLookRotation(lookDir, up))
        return false;

    SetRotation(parentId ? Parent()->WorldRotation().Inverse() * newRotation : newRotation);
    return true;
}

void Node::ApplyScale(float delta)
{
    ApplyScale(Vector3(delta, delta, delta));
}

void Node::ApplyScale(const Vector3& delta)
{
    LocalTransform& local = scene->localTransforms[id];
    local.scale *= delta;
    MarkDirty();
}

std::vector<Node*> Node::Children() const
{
    std::vector<Node*> ret;

    Node* child = FirstChild();
    while (child)
    {
        ret.push_back(child);
        child = child->NextSibling();
    }

    return ret;
}

size_t Node::NumChildren() const
{
    size_t ret = 0;

    Node* child = FirstChild();
    while (child)
    {
        ++ret;
        child = child->NextSibling();
    }

    return ret;
}

size_t Node::NumPersistentChildren() const
{
    size_t ret = 0;

    Node* child = FirstChild();
    while (child)
    {
        if (!child->IsTemporary())
            ++ret;
        child = child->NextSibling();
    }

    return ret;
}

Node* Node::FindChild(const std::string& name, bool recursive) const
{
    return FindChild(StringHash(name), recursive);
}

Node* Node::FindChild(const char* name, bool recursive) const
{
    return FindChild(StringHash(name), recursive);
}

Node* Node::FindChild(StringHash nameHash, bool recursive) const
{
    Node* child = FirstChild();
    while (child)
    {
        if (!nameHash.Value() || scene->nameHashes[child->id] == nameHash)
            return child;
        if (recursive)
        {
            Node* childResult = child->FindChild(nameHash);
            if (childResult)
                return childResult;
        }
        child = child->NextSibling();
    }

    return nullptr;
}

Component* Node::GetComponent(uint32_t typeId) const
{
    Component* ret = nullptr;

    if (typeId >= TYPEID_LOGIC)
        ret = scene->logics[id];
    else if (typeId >= TYPEID_PHYSICAL)
        ret = scene->physicals[id];
    else if (typeId >= TYPEID_DRAWABLE)
        ret = scene->drawables[id];

    // IsDerivedType() early-outs to true if the types are same, so can do simply this.
    if (ret && Object::IsDerivedType(ret->TypeId(), typeId))
        return ret;
    else
        return nullptr;
}

Component* Node::FindComponent(uint32_t typeId, bool recursive) const
{
    Component* ret = GetComponent(typeId);
    if (ret)
        return ret;

    Node* child = FirstChild();
    while (child)
    {
        Component* childResult = recursive ? child->FindComponent(typeId) : child->GetComponent(typeId);
        if (childResult)
            return childResult;
        child = child->NextSibling();
    }

    return nullptr;
}

std::vector<Component*> Node::Components() const
{
    std::vector<Component*> ret;

    if (scene->drawables[id])
        ret.push_back(scene->drawables[id]);
    if (scene->physicals[id])
        ret.push_back(scene->physicals[id]);
    if (scene->logics[id])
        ret.push_back(scene->logics[id]);

    return ret;
}

const Matrix3x4& Node::WorldTransform() const
{
    // If scene update has not run, update now (slow but correct)
    uint64_t dirtyBit = 1ULL << (id & NODE_BIT_MASK);
    uint32_t idx = id >> NODE_BIT_SHIFT;
    if (scene->dirtyBits[idx] & dirtyBit)
        RecalculateWorldTransform();

    return scene->worldTransforms[id];
}

void Node::SetScene(Scene* scene_, uint32_t id_, uint32_t oldId)
{
    scene = scene_;
    id = id_;

    // If changed id while parented to ensure update order, fix the old id references in parent and siblings
    if (parentId && oldId)
    {
        Node* parent = scene->nodes[parentId];
        if (parent->firstChildId == oldId)
            parent->firstChildId = id;
        if (parent->lastChildId == oldId)
            parent->lastChildId = id;
        if (prevSiblingId)
            scene->nodes[prevSiblingId]->nextSiblingId = id;
        if (nextSiblingId)
            scene->nodes[nextSiblingId]->prevSiblingId = id;
    }

    MarkDirty(); // Ensure initial update
}

void Node::MarkDirty()
{
    Node* node = this;

    // TODO: when not inside a physics simulation applying step, mark physical component dirty

    while (node)
    {
        uint64_t dirtyBit = 1ULL << (node->id & NODE_BIT_MASK);
        uint32_t idx = node->id >> NODE_BIT_SHIFT;
        uint64_t* bits = &scene->dirtyBits[idx];

        // No-op if already marked
        uint64_t bitsValue = AtomicLoad(bits);
        if (bitsValue & dirtyBit)
            return;

        // Mark corresponding pagebit dirty if first bit to set
        if (!bitsValue)
        {
            uint64_t pageBit = 1ULL << (idx & NODE_BIT_MASK);
            uint64_t* pageBits = &scene->dirtyPages[idx >> NODE_BIT_SHIFT];

            AtomicOr(pageBits, pageBit);
        }

        AtomicOr(bits, dirtyBit);

        // Continue to children, process first child inline (Urho3D tail call optimization)
        node = node->FirstChild();
        if (node)
        {
            Node* child = node->NextSibling();
            while (child)
            {
                child->MarkDirty();
                child = child->NextSibling();
            }
        }
    }
}

void Node::RecalculateWorldTransform() const
{
    LocalTransform* local = &scene->localTransforms[id];
    Matrix3x4& world = scene->worldTransforms[id];
    world = Matrix3x4(local->position, local->rotation, local->scale);

    while (local->parentId)
    {
        local = &scene->localTransforms[local->parentId];
        world = Matrix3x4(local->position, local->rotation, local->scale) * world;
    }
}
