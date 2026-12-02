// For conditions of distribution and use, see copyright notice in License.txt

#include "Audio/AudioFile.h"
#include "Gfx/FrameBuffer.h"
#include "Gfx/IndexBuffer.h"
#include "Gfx/RenderBuffer.h"
#include "Gfx/Shader.h"
#include "Gfx/ShaderProgram.h"
#include "Gfx/Texture.h"
#include "Gfx/UniformBuffer.h"
#include "Gfx/VertexBuffer.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/RigidBody.h"
#include "Render/AnimatedModel.h"
#include "Render/Animation.h"
#include "Render/AnimationState.h"
#include "Render/BillboardSet.h"
#include "Render/Light.h"
#include "Render/LightEnvironment.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Render/Octree.h"
#include "Render/ParticleEmitter.h"
#include "Resource/Image.h"
#include "Resource/JSONFile.h"
#include "Scene/Logic.h"
#include "Scene/Node.h"

void RegisterObjects()
{
    Image::Register();
    JSONFile::Register();
    Texture::Register();
    Shader::Register();
    Model::Register();
    Material::Register();
    Animation::Register();
    AudioFile::Register();

    Node::Register();
    Scene::Register();
    Octree::Register();
    PhysicsWorld::Register();
    LightEnvironment::Register();

    FrameBuffer::Register();
    IndexBuffer::Register();
    RenderBuffer::Register();
    ShaderProgram::Register();
    UniformBuffer::Register();
    VertexBuffer::Register();

    Drawable::Register();
    StaticModel::Register();
    AnimatedModel::Register();
    Light::Register();
    BillboardSet::Register();

    RigidBody::Register();

    Logic::Register();
    ParticleEmitter::Register();
}
