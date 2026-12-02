// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Serializable.h"

class Node;
class Scene;

/// Base class for components added into scene nodes.
class Component : public Serializable
{

public:
    Component();
    ~Component() override;

    /// Assign to scene. Called again during Scene::EnsureUpdateOrder() with non-zero old id for component bookkeeping (e.g. remove from Octree with old id, insert new id)
    virtual void SetScene(Scene* scene, uint32_t id, uint32_t oldId = 0);
    /// Scene post-load step. All loaded nodes and components are present and the resolver can be used to map old node id's to newly created nodes.
    virtual void PostLoad(const ObjectResolver& resolver);

    Scene* GetScene() const { return scene; }
    uint32_t Id() const { return id; }
    Node* GetNode() const;

protected:
    Scene* scene;
    uint32_t id;
};
