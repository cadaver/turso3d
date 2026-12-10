// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Math/BoundingBox.h"
#include "../Math/Matrix3x4.h"
#include "../Math/Quaternion.h"
#include "../Resource/Resource.h"

class Animation;
class Material;
class Model;
class Texture;
struct NodeDesc;

/// Container for render resources and node hierarchy descriptions loaded from .gltf or .glb files. Stores the sub-resources into the Cache. Materials use the PBR shader (Shaders/PBR.glsl) with defines for the textures in use.
class GLTFFile : public Resource
{
    OBJECT(TYPEID_GLTFFILE, GLTFFile);

public:
    GLTFFile();
    ~GLTFFile() override;

    static void Register();

    /// Load from a stream. Return true on success.
    bool Load(Stream& src) override;

    /// Return model resources in the GLTF, indexed by GLTF mesh index. Null for meshes that had no triangle primitives.
    const std::vector<RefPtr<Model> >& Models() const { return models; }
    /// Return material resources in the GLTF, indexed by GLTF material index.
    const std::vector<RefPtr<Material> >& Materials() const { return materials; }
    /// Return texture resources in the GLTF. Textures in external files are loaded and stored in the Cache by their own name.
    const std::vector<RefPtr<Texture> >& Textures() const { return textures; }
    /// Return animation resources in the GLTF.
    const std::vector<RefPtr<Animation> >& Animations() const { return animations; }
    /// Return scene root nodes in the GLTF.
    const std::vector<NodeDesc>& RootNodes() const { return rootNodes;}
    /// Return the first root node or null if none.
    const NodeDesc* FirstRootNode() const { return rootNodes.size() ? &rootNodes[0] : nullptr; }

private:
    std::vector<RefPtr<Model> > models;
    /// Material resources found from the GLTF.
    std::vector<RefPtr<Material> > materials;
    /// Texture resources used by the materials.
    std::vector<RefPtr<Texture> > textures;
    /// Animation resources found from the GLTF.
    std::vector<RefPtr<Animation> > animations;
    /// Scene root nodes found from the GLTF.
    std::vector<NodeDesc> rootNodes;
};
