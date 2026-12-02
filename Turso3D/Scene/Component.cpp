// For conditions of distribution and use, see copyright notice in License.txt

#include "Component.h"
#include "Node.h"

Component::Component() :
    scene(nullptr),
    id(0)
{
}

Component::~Component()
{
}

void Component::SetScene(Scene* scene_, uint32_t id_, uint32_t /*oldId*/)
{
    // Assignment to null scene should never happen. When deleting, the component is still assigned to its scene
    assert(scene_);
    scene = scene_;
    id = id_;
}

void Component::PostLoad(const ObjectResolver& /*resolver*/)
{
}

Node* Component::GetNode() const
{
    return scene->nodes[id];
}
