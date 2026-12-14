// For conditions of distribution and use, see copyright notice in License.txt

#include "Animation.h"
#include "Geometry.h"
#include "GeometryUtils.h"
#include "GLTFFile.h"
#include "Material.h"
#include "Model.h"
#include "../Base/ThreadSafeAllocator.h"
#include "../Gfx/IndexBuffer.h"
#include "../Gfx/Shader.h"
#include "../Gfx/Texture.h"
#include "../Gfx/VertexBuffer.h"
#include "../IO/FS.h"
#include "../IO/Log.h"
#include "../IO/MemoryBuffer.h"
#include "../IO/Stream.h"
#include "../IO/StringUtils.h"
#include "../Resource/Cache.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include <tracy/Tracy.hpp>

#ifdef TURSO3D_GLTF
#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

// GLTF is right-handed with +Y up, +Z forward and -X right (the front of an asset faces +Z).
// Turso3D is left-handed with +Y up, +Z forward and +X right. Conversion therefore mirrors the X axis, which keeps up, forward and right.
// (Mirroring Z instead would also give a valid left-handed result, but rotated 180 degrees so that assets face backward.)
// Mirroring keeps the on-screen winding of the triangles, but the front face winding is CCW in GLTF and CW in Turso3D,
// so triangle winding is reversed when reading indices.
static inline Vector3 ConvertPosition(const float* v)
{
    return Vector3(-v[0], v[1], v[2]);
}

static inline Quaternion ConvertRotation(const float* q)
{
    // GLTF stores quaternions as XYZW. A reflection keeps the component along the mirror axis and negates the others
    return Quaternion(q[3], q[0], -q[1], -q[2]).Normalized();
}

/// Convert a GLTF column-major 4x4 matrix to a Turso3D Matrix3x4 with the X axis mirrored (S * M * S, where S = diag(-1, 1, 1)).
static Matrix3x4 ConvertMatrix(const float* m)
{
    return Matrix3x4(
        m[0], -m[4], -m[8], -m[12],
        -m[1], m[5], m[9], m[13],
        -m[2], m[6], m[10], m[14]
    );
}

/// Bit flags for vertex attributes found from a GLTF mesh.
static const uint32_t GLTFATTR_NORMAL = 1;
static const uint32_t GLTFATTR_COLOR = 2;
static const uint32_t GLTFATTR_TEXCOORD0 = 4;
static const uint32_t GLTFATTR_TEXCOORD1 = 8;
static const uint32_t GLTFATTR_TANGENT = 16;
static const uint32_t GLTFATTR_SKINNING = 32;

/// CPU-side skinning data of a mesh, retained during load for bone bounding box calculation.
struct MeshSkinData
{
    RefArrayPtr<Vector3> positions;
    size_t numVertices = 0;
    /// Compacted joint indices, 4 per vertex.
    std::vector<uint8_t> joints;
    std::vector<float> weights;
    /// Original GLTF skin joint index for each compacted joint index. Only joints that have nonzero weight in some vertex are included.
    std::vector<uint32_t> jointMap;
};

/// Animation sampler with its input and output data unpacked.
struct SamplerData
{
    const cgltf_animation_sampler* sampler = nullptr;
    std::vector<float> times;
    std::vector<float> values;
    size_t numComponents = 0;

    bool Unpack(const cgltf_animation_sampler* sampler_)
    {
        sampler = sampler_;
        if (!sampler || !sampler->input || !sampler->output || !sampler->input->count)
            return false;

        times.resize(sampler->input->count);
        cgltf_accessor_unpack_floats(sampler->input, times.data(), times.size());
        numComponents = cgltf_num_components(sampler->output->type);
        values.resize(sampler->output->count * numComponents);
        cgltf_accessor_unpack_floats(sampler->output, values.data(), values.size());

        size_t valuesPerKey = sampler->interpolation == cgltf_interpolation_type_cubic_spline ? 3 : 1;
        if (sampler->output->count < times.size() * valuesPerKey)
        {
            LOGWARNING("Animation sampler has fewer output values than keyframes, skipping");
            return false;
        }

        return true;
    }

    /// Return pointer to the value (not tangent) of a keyframe.
    const float* Value(size_t key) const
    {
        if (sampler->interpolation == cgltf_interpolation_type_cubic_spline)
            return &values[(key * 3 + 1) * numComponents];
        else
            return &values[key * numComponents];
    }

    /// Sample at time into out, which must have room for numComponents floats.
    void Sample(float time, float* out) const
    {
        size_t numKeys = times.size();
        if (numKeys == 1 || time <= times[0])
        {
            memcpy(out, Value(0), numComponents * sizeof(float));
            return;
        }
        if (time >= times[numKeys - 1])
        {
            memcpy(out, Value(numKeys - 1), numComponents * sizeof(float));
            return;
        }

        size_t key = (size_t)(std::upper_bound(times.begin(), times.end(), time) - times.begin()) - 1;
        float dt = times[key + 1] - times[key];
        float t = dt > 0.0f ? (time - times[key]) / dt : 0.0f;
        const float* v0 = Value(key);
        const float* v1 = Value(key + 1);

        switch (sampler->interpolation)
        {
        case cgltf_interpolation_type_step:
            memcpy(out, v0, numComponents * sizeof(float));
            break;

        case cgltf_interpolation_type_cubic_spline:
            {
                // Hermite spline. Output layout per key is in-tangent, value, out-tangent
                const float* outTangent0 = &values[(key * 3 + 2) * numComponents];
                const float* inTangent1 = &values[((key + 1) * 3) * numComponents];
                float t2 = t * t;
                float t3 = t2 * t;
                float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
                float h10 = t3 - 2.0f * t2 + t;
                float h01 = -2.0f * t3 + 3.0f * t2;
                float h11 = t3 - t2;
                for (size_t i = 0; i < numComponents; ++i)
                    out[i] = h00 * v0[i] + h10 * dt * outTangent0[i] + h01 * v1[i] + h11 * dt * inTangent1[i];
            }
            break;

        default:
            if (numComponents == 4)
            {
                // Rotation: slerp
                Quaternion q0(v0[3], v0[0], v0[1], v0[2]);
                Quaternion q1(v1[3], v1[0], v1[1], v1[2]);
                Quaternion q = q0.Slerp(q1, t);
                out[0] = q.x;
                out[1] = q.y;
                out[2] = q.z;
                out[3] = q.w;
            }
            else
            {
                for (size_t i = 0; i < numComponents; ++i)
                    out[i] = v0[i] + (v1[i] - v0[i]) * t;
            }
            break;
        }
    }
};

static cgltf_result ReadFile(const cgltf_memory_options* /*memoryOptions*/, const cgltf_file_options* /*fileOptions*/, const char* path, cgltf_size* size, void** data)
{
    AutoPtr<Stream> file = Cache::Open(path);
    if (!file)
        return cgltf_result_file_not_found;

    size_t fileSize = file->Size();
    void* fileData = malloc(fileSize ? fileSize : 1);
    if (!fileData)
        return cgltf_result_out_of_memory;

    if (file->Read(fileData, fileSize) != fileSize)
    {
        free(fileData);
        return cgltf_result_io_error;
    }

    *size = fileSize;
    *data = fileData;
    return cgltf_result_success;
}

static void ReleaseFile(const cgltf_memory_options* /*memoryOptions*/, const cgltf_file_options* /*fileOptions*/, void* data, cgltf_size /*size*/)
{
    free(data);
}

static std::string NodeName(const cgltf_data* data, const cgltf_node* node)
{
    if (node->name && node->name[0])
        return node->name;
    else
        return FormatString("Node%d", (int)cgltf_node_index(data, node));
}

static const cgltf_attribute* FindAttribute(const cgltf_primitive& prim, cgltf_attribute_type type, int index = 0)
{
    for (size_t i = 0; i < prim.attributes_count; ++i)
    {
        if (prim.attributes[i].type == type && prim.attributes[i].index == index)
            return &prim.attributes[i];
    }

    return nullptr;
}

static void SetNodeTransform(const cgltf_node* node, NodeDesc& dest)
{
    if (node->has_matrix)
        ConvertMatrix(node->matrix).Decompose(dest.position, dest.rotation, dest.scale);
    else
    {
        dest.position = node->has_translation ? ConvertPosition(node->translation) : Vector3::ZERO;
        dest.rotation = node->has_rotation ? ConvertRotation(node->rotation) : Quaternion::IDENTITY;
        dest.scale = node->has_scale ? Vector3(node->scale[0], node->scale[1], node->scale[2]) : Vector3::ONE;
    }
}

static void BuildNode(const cgltf_data* data, const cgltf_node* node, NodeDesc& dest, std::map<const cgltf_node*, NodeDesc*>& nodeMap)
{
    nodeMap[node] = &dest;

    dest.name = NodeName(data, node);
    SetNodeTransform(node, dest);

    // Resize first so that the children don't move in memory while the map is being built
    dest.children.resize(node->children_count);
    for (size_t i = 0; i < node->children_count; ++i)
        BuildNode(data, node->children[i], dest.children[i], nodeMap);
}

static bool IsAncestorOrSelf(const cgltf_node* ancestor, const cgltf_node* node)
{
    for (; node; node = node->parent)
    {
        if (node == ancestor)
            return true;
    }

    return false;
}

/// Read and convert a skin joint's inverse bind matrix.
static Matrix3x4 InverseBindMatrix(const cgltf_skin& skin, size_t jointIndex)
{
    if (skin.inverse_bind_matrices && jointIndex < skin.inverse_bind_matrices->count)
    {
        float m[16];
        cgltf_accessor_read_float(skin.inverse_bind_matrices, jointIndex, m, 16);
        return ConvertMatrix(m);
    }
    else
        return Matrix3x4::IDENTITY;
}

/// Copy a skeleton subtree, including only the nodes in the included set (joints and the nodes between them and the skeleton root.)
static void BuildSkeletonRecursive(const cgltf_data* data, const cgltf_skin& skin, const cgltf_node* node, const std::set<const cgltf_node*>& included, NodeDesc& dest)
{
    dest.name = NodeName(data, node);
    SetNodeTransform(node, dest);

    std::vector<const cgltf_node*> includedChildren;
    for (size_t i = 0; i < node->children_count; ++i)
    {
        if (included.find(node->children[i]) != included.end())
            includedChildren.push_back(node->children[i]);
    }

    dest.children.resize(includedChildren.size());
    for (size_t i = 0; i < includedChildren.size(); ++i)
        BuildSkeletonRecursive(data, skin, includedChildren[i], included, dest.children[i]);
}

/// Build the skeleton (bone hierarchy) of a skin. The root is the lowest common ancestor of the joints, so that it can include non-joint nodes
/// between joints, but does not include unrelated nodes such as the skinned meshes themselves. The skin's own skeleton property is not relied on,
/// as it is only a hint. Since GLTF inverse bind matrices are relative to the scene root, a non-identity world transform above the skeleton root
/// is preserved by wrapping the root in a non-skinning node with that transform.
static NodeDesc BuildSkeleton(const cgltf_data* data, const cgltf_skin& skin)
{
    NodeDesc ret;
    if (!skin.joints_count)
        return ret;

    const cgltf_node* root = skin.joints[0];
    for (size_t i = 1; i < skin.joints_count && root; ++i)
    {
        while (root && !IsAncestorOrSelf(root, skin.joints[i]))
            root = root->parent;
    }

    // Include the joints and their ancestors up to the root, or up to the scene roots if the joints have no common ancestor
    std::set<const cgltf_node*> included;
    std::vector<const cgltf_node*> sceneRoots;
    for (size_t i = 0; i < skin.joints_count; ++i)
    {
        const cgltf_node* node = skin.joints[i];
        for (;;)
        {
            included.insert(node);
            if (node == root)
                break;
            if (!node->parent)
            {
                if (std::find(sceneRoots.begin(), sceneRoots.end(), node) == sceneRoots.end())
                    sceneRoots.push_back(node);
                break;
            }
            node = node->parent;
        }
    }

    if (root)
    {
        if (root->parent)
        {
            float m[16];
            cgltf_node_transform_world(root->parent, m);
            Matrix3x4 parentTransform = ConvertMatrix(m);
            if (!parentTransform.Equals(Matrix3x4::IDENTITY))
            {
                ret.name = NodeName(data, root->parent);
                parentTransform.Decompose(ret.position, ret.rotation, ret.scale);
                ret.children.resize(1);
                BuildSkeletonRecursive(data, skin, root, included, ret.children[0]);
                return ret;
            }
        }

        BuildSkeletonRecursive(data, skin, root, included, ret);
    }
    else
    {
        // Joints in separate scene root trees: use an identity root above them
        LOGWARNING("Skin joints have no common ancestor, creating a skeleton root node");
        ret.name = skin.name && skin.name[0] ? skin.name : "Skeleton";
        ret.children.resize(sceneRoots.size());
        for (size_t i = 0; i < sceneRoots.size(); ++i)
            BuildSkeletonRecursive(data, skin, sceneRoots[i], included, ret.children[i]);
    }

    return ret;
}

/// Calculate bone-space bounding boxes of a skeleton's bones from a mesh's vertices.
static void CalculateBoneBounds(std::vector<SkinBoneData>& boneData, const MeshSkinData& skinData)
{
    for (size_t v = 0; v < skinData.numVertices; ++v)
    {
        for (size_t c = 0; c < 4; ++c)
        {
            if (skinData.weights[v * 4 + c] < SKINWEIGHT_BOUNDS_THRESHOLD)
                continue;
            uint8_t joint = skinData.joints[v * 4 + c];
            if (joint < boneData.size())
                boneData[joint].bounds.Merge(boneData[joint].offsetMatrix * skinData.positions[v]);
        }
    }

    // Mark undefined or negligibly small bounds as non-contributing, same as in Urho3D model loading
    for (size_t i = 0; i < boneData.size(); ++i)
    {
        BoundingBox& bounds = boneData[i].bounds;
        if (!bounds.IsDefined() || bounds.Size().Length() < BONE_BOUNDS_THRESHOLD)
            bounds.min.x = M_MAX_FLOAT;
    }
}

/// Drop the skin joints that no vertex uses with a nonzero weight, and remap the vertices' blend indices to a contiguous range,
/// so that the model needs to upload fewer skin matrices. Fills the mesh's joint map with the original joint index of each remaining joint.
static void CompactJoints(const std::vector<VertexElement>& elements, std::vector<uint8_t>& vertexData, size_t vertexSize, MeshSkinData& skinData, const std::string& modelName)
{
    // Joint indices have been clamped to 0-255 at this point
    bool used[256] = {};
    for (size_t i = 0; i < skinData.numVertices * 4; ++i)
    {
        if (skinData.weights[i] > 0.0f)
            used[skinData.joints[i]] = true;
    }

    uint8_t remap[256] = {};
    skinData.jointMap.clear();
    for (uint32_t j = 0; j < 256; ++j)
    {
        if (used[j])
        {
            remap[j] = (uint8_t)skinData.jointMap.size();
            skinData.jointMap.push_back(j);
        }
    }

    // Keep at least one joint so that a skinned model with all weights zero still has a valid skin
    if (skinData.jointMap.empty())
        skinData.jointMap.push_back(0);

    if (skinData.jointMap.size() > MAX_BONES)
        LOGWARNINGF("Mesh %s uses %d joints, more than the supported %d", modelName.c_str(), (int)skinData.jointMap.size(), (int)MAX_BONES);

    size_t blendIndicesOffset = 0;
    for (size_t i = 0; i < elements.size(); ++i)
    {
        if (elements[i].semantic == SEM_BLENDINDICES)
            break;
        blendIndicesOffset += VertexBuffer::VertexElementSize(elements[i]);
    }

    // Indices with zero weight are not used for skinning, so they can point to any valid joint, here 0
    for (size_t v = 0; v < skinData.numVertices; ++v)
    {
        uint8_t* dest = &vertexData[v * vertexSize + blendIndicesOffset];
        for (size_t c = 0; c < 4; ++c)
        {
            uint8_t& joint = skinData.joints[v * 4 + c];
            joint = skinData.weights[v * 4 + c] > 0.0f ? remap[joint] : 0;
            dest[c] = joint;
        }
    }
}

/// Return a name not yet in the used set, and add it to the set.
static std::string UniqueName(const std::string& baseName, std::set<std::string>& usedNames)
{
    std::string name = baseName;
    for (int i = 1; usedNames.find(name) != usedNames.end(); ++i)
        name = FormatString("%s_%d", baseName.c_str(), i);

    usedNames.insert(name);
    return name;
}

static void ApplySampler(Texture* texture, const cgltf_sampler* sampler)
{
    TextureFilterMode filter = FILTER_TRILINEAR;
    TextureAddressMode address = ADDRESS_WRAP;

    if (sampler)
    {
        bool nearestMag = sampler->mag_filter == cgltf_filter_type_nearest;
        bool nearestMin = sampler->min_filter == cgltf_filter_type_nearest || sampler->min_filter == cgltf_filter_type_nearest_mipmap_nearest;
        if (nearestMag && nearestMin)
            filter = FILTER_POINT;
        else if (sampler->min_filter == cgltf_filter_type_linear || sampler->min_filter == cgltf_filter_type_nearest || sampler->min_filter == cgltf_filter_type_linear_mipmap_nearest)
            filter = FILTER_BILINEAR;

        // The texture has one address mode for both axes, so use the U axis mode
        if (sampler->wrap_s == cgltf_wrap_mode_clamp_to_edge)
            address = ADDRESS_CLAMP;
        else if (sampler->wrap_s == cgltf_wrap_mode_mirrored_repeat)
            address = ADDRESS_MIRROR;
    }

    texture->DefineSampler(filter, address);
}

static RefPtr<Texture> LoadEmbeddedTexture(const void* data, size_t size, const std::string& textureName)
{
    RefPtr<Texture> texture(Texture::Allocate());
    texture->SetName(textureName);

    MemoryBuffer buffer(data, size);
    if (!texture->Load(buffer))
    {
        LOGERRORF("Failed to load GLTF texture %s", textureName.c_str());
        return RefPtr<Texture>();
    }

    Cache::Store(texture);
    return texture;
}

/// Decode a base64 data URI. Optionally return its MIME type. Return false if not supported.
static bool DecodeDataURI(const char* uri, std::vector<uint8_t>& dest, std::string* mimeType = nullptr)
{
    const char* base64 = strstr(uri, ";base64,");
    if (!base64)
        return false;

    if (mimeType)
        *mimeType = std::string(uri + 5, base64);

    base64 += 8;
    size_t length = strlen(base64);
    size_t size = length / 4 * 3;
    if (length >= 1 && base64[length - 1] == '=')
        --size;
    if (length >= 2 && base64[length - 2] == '=')
        --size;

    cgltf_options options = {};
    void* decoded = nullptr;
    if (cgltf_load_buffer_base64(&options, size, base64, &decoded) != cgltf_result_success)
        return false;

    dest.assign((const uint8_t*)decoded, (const uint8_t*)decoded + size);
    free(decoded);
    return true;
}

/// Return a file extension for encoded image data, according to the MIME type or the data.
static std::string ImageExtension(const std::string& mimeType, const std::vector<uint8_t>& data)
{
    if (mimeType == "image/png")
        return ".png";
    if (mimeType == "image/jpeg")
        return ".jpg";
    if (mimeType == "image/ktx2")
        return ".ktx2";
    if (mimeType == "image/webp")
        return ".webp";

    if (data.size() >= 4)
    {
        if (data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G')
            return ".png";
        if (data[0] == 0xff && data[1] == 0xd8)
            return ".jpg";
        if (data[0] == 'D' && data[1] == 'D' && data[2] == 'S' && data[3] == ' ')
            return ".dds";
        if (data[0] == 0xab && data[1] == 'K' && data[2] == 'T' && data[3] == 'X')
            return data.size() >= 6 && data[5] == '2' ? ".ktx2" : ".ktx";
    }

    return ".bin";
}

/// Parse a GLTF file and load its buffers. The buffer receives the file contents and must be kept while the data is used. Return null on failure.
static cgltf_data* ParseGLTF(Stream& src, AutoArrayPtr<char>& buffer)
{
    size_t dataSize = src.Size();
    buffer = new char[dataSize];
    if (src.Read(buffer, dataSize) != dataSize)
        return nullptr;

    cgltf_data* data = nullptr;
    cgltf_options options = {};
    options.file.read = ReadFile;
    options.file.release = ReleaseFile;

    cgltf_result result = cgltf_parse(&options, buffer.Get(), dataSize, &data);
    if (result != cgltf_result_success)
    {
        LOGERRORF("Failed to parse GLTF file %s (error %d)", src.Name().c_str(), (int)result);
        return nullptr;
    }

    // Load buffers: external files relative to this file, data URIs, or the GLB binary chunk
    result = cgltf_load_buffers(&options, data, src.Name().c_str());
    if (result == cgltf_result_success)
        result = cgltf_validate(data);
    if (result != cgltf_result_success)
    {
        LOGERRORF("Failed to load buffers of GLTF file %s (error %d)", src.Name().c_str(), (int)result);
        cgltf_free(data);
        return nullptr;
    }

    return data;
}

static RefPtr<Texture> BuildTexture(const cgltf_texture& tex, const std::string& fileName, const std::string& textureName)
{
    const cgltf_image* image = tex.image;
    if (!image)
    {
        LOGWARNINGF("GLTF texture %s has no supported image (BasisU and WebP are not supported)", textureName.c_str());
        return RefPtr<Texture>();
    }

    RefPtr<Texture> texture;

    if (image->buffer_view)
        texture = LoadEmbeddedTexture(cgltf_buffer_view_data(image->buffer_view), image->buffer_view->size, textureName);
    else if (image->uri && !strncmp(image->uri, "data:", 5))
    {
        std::vector<uint8_t> decoded;
        if (!DecodeDataURI(image->uri, decoded))
        {
            LOGWARNINGF("Unsupported data URI in GLTF texture %s", textureName.c_str());
            return RefPtr<Texture>();
        }

        texture = LoadEmbeddedTexture(decoded.data(), decoded.size(), textureName);
    }
    else if (image->uri)
    {
        // External image files are regular texture resources, relative to the GLTF file
        std::string uri(image->uri);
        uri.resize(cgltf_decode_uri(&uri[0]));
        texture = Cache::Load<Texture>(FS::Path(fileName) + uri);
    }

    if (texture)
        ApplySampler(texture, tex.sampler);

    return texture;
}

static RefPtr<Material> BuildMaterial(const cgltf_data* data, const cgltf_material& mat, const std::string& materialName, const std::vector<RefPtr<Texture> >& textures)
{
    RefPtr<Material> material(Material::Allocate());
    material->SetName(materialName);

    std::string defines;

    auto useTexture = [&](const cgltf_texture_view& view, size_t unit, const char* define)
    {
        if (!view.texture)
            return;

        Texture* texture = textures[cgltf_texture_index(data, view.texture)];
        if (!texture)
            return;

        if (view.texcoord != 0)
            LOGWARNINGF("Material %s uses texture coordinate set %d, only the first set is supported", materialName.c_str(), (int)view.texcoord);
        if (view.has_transform)
            LOGWARNINGF("Material %s uses texture transform, which is not supported", materialName.c_str());

        material->SetTexture(unit, texture);
        defines += define;
        defines += " ";
    };

    // GLTF defaults
    Vector4 baseColor(1.0f, 1.0f, 1.0f, 1.0f);
    float metallic = 1.0f;
    float roughness = 1.0f;

    if (mat.has_pbr_metallic_roughness)
    {
        const cgltf_pbr_metallic_roughness& pbr = mat.pbr_metallic_roughness;
        baseColor = Vector4(pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2], pbr.base_color_factor[3]);
        metallic = pbr.metallic_factor;
        roughness = pbr.roughness_factor;
        useTexture(pbr.base_color_texture, TU_BASECOLOR, "BASECOLORMAP");
        useTexture(pbr.metallic_roughness_texture, TU_METALLIC_ROUGHNESS, "METALLICROUGHNESSMAP");
    }
    else if (mat.has_pbr_specular_glossiness)
    {
        // Approximate the legacy specular-glossiness model as a dielectric
        const cgltf_pbr_specular_glossiness& pbr = mat.pbr_specular_glossiness;
        baseColor = Vector4(pbr.diffuse_factor[0], pbr.diffuse_factor[1], pbr.diffuse_factor[2], pbr.diffuse_factor[3]);
        metallic = 0.0f;
        roughness = 1.0f - pbr.glossiness_factor;
        useTexture(pbr.diffuse_texture, TU_BASECOLOR, "BASECOLORMAP");
    }

    useTexture(mat.normal_texture, TU_NORMAL, "NORMALMAP");
    useTexture(mat.occlusion_texture, TU_OCCLUSION, "OCCLUSIONMAP");
    useTexture(mat.emissive_texture, TU_EMISSIVE, "EMISSIVEMAP");

    float emissiveStrength = mat.has_emissive_strength ? mat.emissive_strength.emissive_strength : 1.0f;
    float alphaCutoff = mat.alpha_mode == cgltf_alpha_mode_mask ? mat.alpha_cutoff : 0.0f;
    // Scale defaults to 1 for both normal and occlusion textures
    float normalScale = mat.normal_texture.texture ? mat.normal_texture.scale : 1.0f;
    float occlusionStrength = mat.occlusion_texture.texture ? mat.occlusion_texture.scale : 1.0f;

    if (mat.unlit)
        defines += "UNLIT ";
    if (mat.alpha_mode == cgltf_alpha_mode_mask)
        defines += "ALPHAMASK ";
    if (mat.double_sided)
        defines += "DOUBLESIDED ";

    std::vector<std::pair<std::string, Vector4> > uniforms;
    uniforms.push_back(std::make_pair("matBaseColor", baseColor));
    uniforms.push_back(std::make_pair("matEmissiveColor", Vector4(mat.emissive_factor[0] * emissiveStrength, mat.emissive_factor[1] * emissiveStrength, mat.emissive_factor[2] * emissiveStrength, alphaCutoff)));
    uniforms.push_back(std::make_pair("matPBRParameters", Vector4(metallic, roughness, normalScale, occlusionStrength)));
    material->DefineUniforms(uniforms);

    // Same defines are used for vertex and fragment shaders. The shader drops those it does not use
    material->SetShaderDefines(defines, defines);
    material->SetCullMode(mat.double_sided ? CULL_NONE : CULL_BACK);

    Shader* pbrShader = Cache::Load<Shader>("Shaders/PBR.glsl");

    if (mat.alpha_mode == cgltf_alpha_mode_blend)
    {
        Pass* alphaPass = material->CreatePass(PASS_ALPHA);
        alphaPass->SetShader(pbrShader);
        alphaPass->SetRenderState(BLEND_ALPHA, CMP_LESS_EQUAL, true, false);
    }
    else
    {
        Pass* shadowPass = material->CreatePass(PASS_SHADOW);
        shadowPass->SetShader(Cache::Load<Shader>("Shaders/Shadow.glsl"));
        shadowPass->SetRenderState(BLEND_REPLACE, CMP_LESS_EQUAL, false, true);

        Pass* opaquePass = material->CreatePass(PASS_OPAQUE);
        opaquePass->SetShader(pbrShader);
        opaquePass->SetRenderState(BLEND_REPLACE, CMP_LESS_EQUAL, true, true);

        // Render alpha tested after fully solid
        if (mat.alpha_mode == cgltf_alpha_mode_mask)
            material->SetSortGroup(1);
    }

    Cache::Store(material);
    return material;
}

/// Generate tangents for a primitive from positions, normals and texture coordinates in the vertex data, which are already converted to engine space.
/// The indices are absolute vertex indices with engine winding.
static void GenerateTangents(uint8_t* vertexData, size_t vertexSize, size_t positionOffset, size_t normalOffset, size_t texCoordOffset, size_t tangentOffset,
    size_t vertexStart, size_t numVertices, const uint32_t* indices, size_t numIndices)
{
    std::vector<Vector3> uDirs(numVertices, Vector3::ZERO);
    std::vector<Vector3> vDirs(numVertices, Vector3::ZERO);

    auto readVector3 = [&](size_t vertex, size_t offset) { Vector3 ret; memcpy((void*)&ret, vertexData + vertex * vertexSize + offset, sizeof(Vector3)); return ret; };
    auto readVector2 = [&](size_t vertex, size_t offset) { Vector2 ret; memcpy((void*)&ret, vertexData + vertex * vertexSize + offset, sizeof(Vector2)); return ret; };

    for (size_t i = 0; i + 2 < numIndices; i += 3)
    {
        uint32_t i0 = indices[i];
        uint32_t i1 = indices[i + 1];
        uint32_t i2 = indices[i + 2];

        Vector3 p0 = readVector3(i0, positionOffset);
        Vector3 e1 = readVector3(i1, positionOffset) - p0;
        Vector3 e2 = readVector3(i2, positionOffset) - p0;
        Vector2 uv0 = readVector2(i0, texCoordOffset);
        Vector2 d1 = readVector2(i1, texCoordOffset) - uv0;
        Vector2 d2 = readVector2(i2, texCoordOffset) - uv0;

        float det = d1.x * d2.y - d2.x * d1.y;
        if (fabsf(det) < 1e-12f)
            continue;

        // Position derivatives along U and V. They do not depend on the triangle winding
        float r = 1.0f / det;
        Vector3 uDir = (e1 * d2.y - e2 * d1.y) * r;
        Vector3 vDir = (e2 * d1.x - e1 * d2.x) * r;

        uDirs[i0 - vertexStart] += uDir;
        uDirs[i1 - vertexStart] += uDir;
        uDirs[i2 - vertexStart] += uDir;
        vDirs[i0 - vertexStart] += vDir;
        vDirs[i1 - vertexStart] += vDir;
        vDirs[i2 - vertexStart] += vDir;
    }

    for (size_t v = 0; v < numVertices; ++v)
    {
        size_t vertex = vertexStart + v;
        Vector3 normal = readVector3(vertex, normalOffset);
        Vector3 tangent = uDirs[v] - normal * normal.DotProduct(uDirs[v]);
        if (tangent.LengthSquared() < 1e-12f)
        {
            // Degenerate texture mapping: choose any direction perpendicular to the normal
            tangent = fabsf(normal.x) < 0.9f ? Vector3::RIGHT : Vector3::UP;
            tangent -= normal * normal.DotProduct(tangent);
        }
        tangent.Normalize();

        // The shader calculates the binormal as cross(tangent, normal) * w, and the normal map Y axis points toward decreasing V in GLTF
        float w = tangent.CrossProduct(normal).DotProduct(vDirs[v]) > 0.0f ? -1.0f : 1.0f;
        Vector4 tangentOut(tangent.x, tangent.y, tangent.z, w);
        memcpy(vertexData + vertex * vertexSize + tangentOffset, &tangentOut, sizeof(Vector4));
    }
}

static RefPtr<Model> BuildModel(const cgltf_mesh& mesh, const std::string& modelName, MeshSkinData& skinData, std::vector<const cgltf_material*>& geometryMaterials)
{
    ZoneScoped;

    // Determine the union of vertex attributes across all triangle primitives, so that a single vertex buffer can be used.
    // Primitives that are missing an attribute get default values
    uint32_t attributes = 0;
    size_t numVertices = 0;
    size_t numIndices = 0;
    std::vector<const cgltf_primitive*> primitives;
    bool generateTangents = false;

    for (size_t i = 0; i < mesh.primitives_count; ++i)
    {
        const cgltf_primitive& prim = mesh.primitives[i];
        if (prim.type != cgltf_primitive_type_triangles)
        {
            LOGWARNINGF("Skipping non-triangle primitive %d in mesh %s", (int)i, modelName.c_str());
            continue;
        }
        const cgltf_attribute* pos = FindAttribute(prim, cgltf_attribute_type_position);
        if (!pos || !pos->data->count)
        {
            LOGWARNINGF("Skipping primitive %d without positions in mesh %s", (int)i, modelName.c_str());
            continue;
        }
        if (prim.has_draco_mesh_compression)
        {
            LOGWARNINGF("Skipping Draco-compressed primitive %d in mesh %s", (int)i, modelName.c_str());
            continue;
        }

        if (FindAttribute(prim, cgltf_attribute_type_normal))
            attributes |= GLTFATTR_NORMAL;
        if (FindAttribute(prim, cgltf_attribute_type_color))
            attributes |= GLTFATTR_COLOR;
        if (FindAttribute(prim, cgltf_attribute_type_texcoord, 0))
            attributes |= GLTFATTR_TEXCOORD0;
        if (FindAttribute(prim, cgltf_attribute_type_texcoord, 1))
            attributes |= GLTFATTR_TEXCOORD1;
        if (FindAttribute(prim, cgltf_attribute_type_tangent))
            attributes |= GLTFATTR_TANGENT;
        if (FindAttribute(prim, cgltf_attribute_type_joints) && FindAttribute(prim, cgltf_attribute_type_weights))
            attributes |= GLTFATTR_SKINNING;
        if (prim.material && prim.material->normal_texture.texture && !FindAttribute(prim, cgltf_attribute_type_tangent))
            generateTangents = true;

        numVertices += pos->data->count;
        numIndices += prim.indices ? prim.indices->count : pos->data->count;
        primitives.push_back(&prim);
    }

    if (primitives.empty())
        return RefPtr<Model>();

    if (attributes & GLTFATTR_TEXCOORD1)
        attributes |= GLTFATTR_TEXCOORD0;

    // Normal mapped primitives without tangents get generated tangents, if possible
    if (generateTangents)
    {
        if ((attributes & GLTFATTR_NORMAL) && (attributes & GLTFATTR_TEXCOORD0))
            attributes |= GLTFATTR_TANGENT;
        else
            LOGWARNINGF("Mesh %s uses normal mapping but has no normals or texture coordinates to generate tangents from", modelName.c_str());
    }

    geometryMaterials.clear();
    for (size_t p = 0; p < primitives.size(); ++p)
        geometryMaterials.push_back(primitives[p]->material);

    std::vector<VertexElement> elements;
    elements.push_back(VertexElement(ELEM_VECTOR3, SEM_POSITION));
    if (attributes & GLTFATTR_NORMAL)
        elements.push_back(VertexElement(ELEM_VECTOR3, SEM_NORMAL));
    if (attributes & GLTFATTR_COLOR)
        elements.push_back(VertexElement(ELEM_UBYTE4, SEM_COLOR));
    if (attributes & GLTFATTR_TEXCOORD0)
        elements.push_back(VertexElement(ELEM_VECTOR2, SEM_TEXCOORD));
    if (attributes & GLTFATTR_TEXCOORD1)
        elements.push_back(VertexElement(ELEM_VECTOR2, SEM_TEXCOORD, 1));
    if (attributes & GLTFATTR_TANGENT)
        elements.push_back(VertexElement(ELEM_VECTOR4, SEM_TANGENT));
    if (attributes & GLTFATTR_SKINNING)
    {
        elements.push_back(VertexElement(ELEM_VECTOR4, SEM_BLENDWEIGHTS));
        elements.push_back(VertexElement(ELEM_UBYTE4, SEM_BLENDINDICES));
    }

    size_t vertexSize = 0;
    std::vector<size_t> offsets;
    for (size_t i = 0; i < elements.size(); ++i)
    {
        offsets.push_back(vertexSize);
        vertexSize += VertexBuffer::VertexElementSize(elements[i]);
    }

    auto elementOffset = [&](ElementSemantic semantic)
    {
        for (size_t i = 0; i < elements.size(); ++i)
        {
            if (elements[i].semantic == semantic && elements[i].index == 0)
                return offsets[i];
        }
        return (size_t)0;
    };

    std::vector<uint8_t> vertexData(numVertices * vertexSize);
    std::vector<uint32_t> indexData(numIndices);
    RefArrayPtr<Vector3> positions(new Vector3[numVertices]);
    BoundingBox bounds;

    if (attributes & GLTFATTR_SKINNING)
    {
        skinData.positions = positions;
        skinData.numVertices = numVertices;
        skinData.joints.resize(numVertices * 4);
        skinData.weights.resize(numVertices * 4);
    }

    std::vector<uint32_t> drawStarts;
    std::vector<uint32_t> drawCounts;
    std::vector<float> temp;

    size_t vertexStart = 0;
    size_t indexStart = 0;
    bool jointsClamped = false;

    for (size_t p = 0; p < primitives.size(); ++p)
    {
        const cgltf_primitive& prim = *primitives[p];
        const cgltf_accessor* posAcc = FindAttribute(prim, cgltf_attribute_type_position)->data;
        size_t primVertices = posAcc->count;

        for (size_t e = 0; e < elements.size(); ++e)
        {
            const VertexElement& element = elements[e];
            uint8_t* dest = &vertexData[vertexStart * vertexSize + offsets[e]];

            const cgltf_accessor* acc = nullptr;
            switch (element.semantic)
            {
            case SEM_POSITION:
                acc = posAcc;
                break;
            case SEM_NORMAL:
                {
                    const cgltf_attribute* attr = FindAttribute(prim, cgltf_attribute_type_normal);
                    acc = attr ? attr->data : nullptr;
                }
                break;
            case SEM_COLOR:
                {
                    const cgltf_attribute* attr = FindAttribute(prim, cgltf_attribute_type_color);
                    acc = attr ? attr->data : nullptr;
                }
                break;
            case SEM_TEXCOORD:
                {
                    const cgltf_attribute* attr = FindAttribute(prim, cgltf_attribute_type_texcoord, element.index);
                    acc = attr ? attr->data : nullptr;
                }
                break;
            case SEM_TANGENT:
                {
                    const cgltf_attribute* attr = FindAttribute(prim, cgltf_attribute_type_tangent);
                    acc = attr ? attr->data : nullptr;
                }
                break;
            case SEM_BLENDWEIGHTS:
                {
                    const cgltf_attribute* attr = FindAttribute(prim, cgltf_attribute_type_weights);
                    acc = attr ? attr->data : nullptr;
                }
                break;
            case SEM_BLENDINDICES:
                {
                    const cgltf_attribute* attr = FindAttribute(prim, cgltf_attribute_type_joints);
                    acc = attr ? attr->data : nullptr;
                }
                break;
            default:
                break;
            }

            if (acc && acc->count < primVertices)
            {
                LOGWARNINGF("Vertex attribute has too few elements in mesh %s, using defaults", modelName.c_str());
                acc = nullptr;
            }

            size_t numComponents = acc ? cgltf_num_components(acc->type) : 0;
            if (acc && element.semantic != SEM_BLENDINDICES)
            {
                temp.resize(primVertices * numComponents);
                cgltf_accessor_unpack_floats(acc, temp.data(), temp.size());
            }

            for (size_t v = 0; v < primVertices; ++v, dest += vertexSize)
            {
                const float* src = acc ? &temp[v * numComponents] : nullptr;

                switch (element.semantic)
                {
                case SEM_POSITION:
                    {
                        Vector3 position = ConvertPosition(src);
                        memcpy(dest, &position, sizeof(Vector3));
                        positions[vertexStart + v] = position;
                        bounds.Merge(position);
                    }
                    break;

                case SEM_NORMAL:
                    {
                        Vector3 normal = src ? ConvertPosition(src) : Vector3::ZERO;
                        memcpy(dest, &normal, sizeof(Vector3));
                    }
                    break;

                case SEM_COLOR:
                    for (size_t c = 0; c < 4; ++c)
                    {
                        float value = (src && c < numComponents) ? src[c] : 1.0f;
                        dest[c] = (uint8_t)(Clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
                    }
                    break;

                case SEM_TEXCOORD:
                    {
                        Vector2 uv = src ? Vector2(src[0], src[1]) : Vector2::ZERO;
                        memcpy(dest, &uv, sizeof(Vector2));
                    }
                    break;

                case SEM_TANGENT:
                    {
                        // The bitangent sign stays the same: the shader's cross(tangent, normal) with mirrored inputs
                        // equals the mirrored GLTF bitangent cross(normal, tangent)
                        Vector4 tangent = src ? Vector4(-src[0], src[1], src[2], src[3]) : Vector4(1.0f, 0.0f, 0.0f, 1.0f);
                        memcpy(dest, &tangent, sizeof(Vector4));
                    }
                    break;

                case SEM_BLENDWEIGHTS:
                    {
                        float weights[4] = { 1.0f, 0.0f, 0.0f, 0.0f };
                        if (src)
                        {
                            float sum = 0.0f;
                            for (size_t c = 0; c < 4; ++c)
                            {
                                weights[c] = src[c];
                                sum += weights[c];
                            }
                            if (sum > 0.0f)
                            {
                                for (size_t c = 0; c < 4; ++c)
                                    weights[c] /= sum;
                            }
                        }
                        memcpy(dest, weights, sizeof(weights));
                        memcpy(&skinData.weights[(vertexStart + v) * 4], weights, sizeof(weights));
                    }
                    break;

                case SEM_BLENDINDICES:
                    {
                        cgltf_uint joints[4] = { 0, 0, 0, 0 };
                        if (acc)
                            cgltf_accessor_read_uint(acc, v, joints, 4);
                        for (size_t c = 0; c < 4; ++c)
                        {
                            if (joints[c] > 255)
                            {
                                joints[c] = 0;
                                jointsClamped = true;
                            }
                            dest[c] = (uint8_t)joints[c];
                            skinData.joints[(vertexStart + v) * 4 + c] = (uint8_t)joints[c];
                        }
                    }
                    break;

                default:
                    break;
                }
            }
        }

        // Read indices, generate for non-indexed primitives. Reverse winding and offset by the primitive's vertex start
        size_t primIndices = prim.indices ? prim.indices->count : primVertices;
        if (prim.indices)
            cgltf_accessor_unpack_indices(prim.indices, &indexData[indexStart], sizeof(uint32_t), primIndices);
        else
        {
            for (size_t i = 0; i < primIndices; ++i)
                indexData[indexStart + i] = (uint32_t)i;
        }

        primIndices -= primIndices % 3;
        for (size_t i = 0; i < primIndices; i += 3)
            std::swap(indexData[indexStart + i + 1], indexData[indexStart + i + 2]);
        for (size_t i = 0; i < primIndices; ++i)
        {
            uint32_t& index = indexData[indexStart + i];
            if (index >= primVertices)
            {
                LOGWARNINGF("Out of range vertex index in mesh %s", modelName.c_str());
                index = 0;
            }
            index += (uint32_t)vertexStart;
        }

        if ((attributes & GLTFATTR_TANGENT) && !FindAttribute(prim, cgltf_attribute_type_tangent) && FindAttribute(prim, cgltf_attribute_type_normal) &&
            FindAttribute(prim, cgltf_attribute_type_texcoord, 0))
        {
            GenerateTangents(vertexData.data(), vertexSize, elementOffset(SEM_POSITION), elementOffset(SEM_NORMAL), elementOffset(SEM_TEXCOORD), elementOffset(SEM_TANGENT),
                vertexStart, primVertices, &indexData[indexStart], primIndices);
        }

        drawStarts.push_back((uint32_t)indexStart);
        drawCounts.push_back((uint32_t)primIndices);
        vertexStart += primVertices;
        indexStart += primIndices;
    }

    numIndices = indexStart;

    if (jointsClamped)
        LOGWARNINGF("Mesh %s has joint indices over 255, which are not supported", modelName.c_str());

    if (attributes & GLTFATTR_SKINNING)
        CompactJoints(elements, vertexData, vertexSize, skinData, modelName);

    // Store CPU-side indices in the smallest possible format
    uint32_t indexSize = numVertices > 0xffff ? sizeof(uint32_t) : sizeof(uint16_t);
    RefArrayPtr<uint8_t> cpuIndexData(new uint8_t[numIndices * indexSize]);
    if (indexSize == sizeof(uint32_t))
        memcpy(cpuIndexData.Get(), indexData.data(), numIndices * sizeof(uint32_t));
    else
    {
        uint16_t* dest = (uint16_t*)cpuIndexData.Get();
        for (size_t i = 0; i < numIndices; ++i)
            dest[i] = (uint16_t)indexData[i];
    }

    RefPtr<Model> model(Model::Allocate());
    model->SetName(modelName);
    model->SetBounds(bounds);
    model->SetNumGeometries(primitives.size());

    std::vector<RefPtr<Geometry> > geometries;
    for (size_t p = 0; p < primitives.size(); ++p)
    {
        RefPtr<Geometry> geom(new Geometry());
        geom->lodDistance = 0.0f;
        geom->drawStart = drawStarts[p];
        geom->drawCount = drawCounts[p];
        geom->cpuPositionData = positions;
        geom->cpuIndexData = cpuIndexData;
        geom->cpuIndexSize = indexSize;
        geom->cpuDrawStart = drawStarts[p];
        model->SetGeometry(p, 0, geom);
        geometries.push_back(geom);
    }

    // Use a combined buffer for non-skinned models that fit, same as UMDL/TMDL loading
    if (!(attributes & GLTFATTR_SKINNING) && numVertices <= COMBINEDBUFFER_VERTICES && numIndices <= COMBINEDBUFFER_INDICES)
    {
        CombinedBuffer* combinedBuffer = CombinedBuffer::Allocate(elements, (uint32_t)numVertices, (uint32_t)numIndices);
        CombinedBufferRange& usedRange = model->GetCombinedBufferRange();

        combinedBuffer->FillVertices((uint32_t)numVertices, vertexData.data(), &usedRange);
        // Combined buffers always use 32-bit indices
        AdjustIndices(indexData.data(), numIndices, sizeof(uint32_t), usedRange.firstVertex);
        combinedBuffer->FillIndices((uint32_t)numIndices, indexData.data(), &usedRange);

        for (size_t p = 0; p < geometries.size(); ++p)
        {
            Geometry* geom = geometries[p];
            geom->vertexBuffer = combinedBuffer->GetVertexBuffer();
            geom->indexBuffer = combinedBuffer->GetIndexBuffer();
            geom->drawStart += usedRange.firstIndex;
        }

        model->SetCombinedBuffer(combinedBuffer);
    }
    else
    {
        RefPtr<VertexBuffer> vb(new VertexBuffer());
        RefPtr<IndexBuffer> ib(new IndexBuffer());
        vb->Define(USAGE_DEFAULT, numVertices, elements, vertexData.data());
        ib->Define(USAGE_DEFAULT, numIndices, indexSize, cpuIndexData.Get());

        for (size_t p = 0; p < geometries.size(); ++p)
        {
            Geometry* geom = geometries[p];
            geom->vertexBuffer = vb;
            geom->indexBuffer = ib;
        }
    }

    Cache::Store(model);
    return model;
}

static RefPtr<Animation> BuildAnimation(const cgltf_data* data, const cgltf_animation& anim, const std::string& resourceName, const std::string& animName, const std::map<const cgltf_node*, NodeDesc*>& nodeMap)
{
    ZoneScoped;

    struct NodeChannels
    {
        const cgltf_animation_sampler* samplers[3] = { nullptr, nullptr, nullptr };
    };

    // Group channels by target node. Morph target weights are not supported
    std::map<const cgltf_node*, NodeChannels> nodeChannels;
    for (size_t i = 0; i < anim.channels_count; ++i)
    {
        const cgltf_animation_channel& channel = anim.channels[i];
        if (!channel.target_node || !channel.sampler)
            continue;

        switch (channel.target_path)
        {
        case cgltf_animation_path_type_translation:
            nodeChannels[channel.target_node].samplers[0] = channel.sampler;
            break;
        case cgltf_animation_path_type_rotation:
            nodeChannels[channel.target_node].samplers[1] = channel.sampler;
            break;
        case cgltf_animation_path_type_scale:
            nodeChannels[channel.target_node].samplers[2] = channel.sampler;
            break;
        default:
            break;
        }
    }

    RefPtr<Animation> animation(Animation::Allocate());
    animation->SetName(resourceName);
    animation->SetAnimationName(animName);

    float length = 0.0f;

    for (auto it = nodeChannels.begin(); it != nodeChannels.end(); ++it)
    {
        const cgltf_node* node = it->first;
        SamplerData samplers[3];
        bool hasChannel[3];
        std::vector<float> times;

        for (size_t c = 0; c < 3; ++c)
        {
            hasChannel[c] = it->second.samplers[c] && samplers[c].Unpack(it->second.samplers[c]);
            if (hasChannel[c])
                times.insert(times.end(), samplers[c].times.begin(), samplers[c].times.end());
        }

        if (times.empty())
            continue;

        // Merge the keyframe times of the channels, as the keyframes hold all channels at the same time
        std::sort(times.begin(), times.end());
        std::vector<float> mergedTimes;
        for (size_t i = 0; i < times.size(); ++i)
        {
            if (mergedTimes.empty() || times[i] - mergedTimes.back() > M_EPSILON)
                mergedTimes.push_back(times[i]);
        }

        length = Max(length, mergedTimes.back());

        // Fill non-animated channels from the node's rest pose
        Vector3 restPosition = Vector3::ZERO;
        Quaternion restRotation = Quaternion::IDENTITY;
        Vector3 restScale = Vector3::ONE;
        auto nIt = nodeMap.find(node);
        if (nIt != nodeMap.end())
        {
            restPosition = nIt->second->position;
            restRotation = nIt->second->rotation;
            restScale = nIt->second->scale;
        }

        AnimationTrack* track = animation->CreateTrack(NodeName(data, node));
        track->channelMask = (hasChannel[0] ? CHANNEL_POSITION : 0) | (hasChannel[1] ? CHANNEL_ROTATION : 0) | (hasChannel[2] ? CHANNEL_SCALE : 0);
        track->keyFrames.resize(mergedTimes.size());

        for (size_t k = 0; k < mergedTimes.size(); ++k)
        {
            AnimationKeyFrame& keyFrame = track->keyFrames[k];
            float value[4];

            keyFrame.time = mergedTimes[k];

            if (hasChannel[0])
            {
                samplers[0].Sample(keyFrame.time, value);
                keyFrame.position = ConvertPosition(value);
            }
            else
                keyFrame.position = restPosition;

            if (hasChannel[1])
            {
                samplers[1].Sample(keyFrame.time, value);
                keyFrame.rotation = ConvertRotation(value);
            }
            else
                keyFrame.rotation = restRotation;

            if (hasChannel[2])
            {
                samplers[2].Sample(keyFrame.time, value);
                keyFrame.scale = Vector3(value[0], value[1], value[2]);
            }
            else
                keyFrame.scale = restScale;
        }
    }

    animation->SetLength(length);
    Cache::Store(animation); 
    return animation;
}

#endif

GLTFFile::GLTFFile()
{
}

GLTFFile::~GLTFFile()
{
}

void GLTFFile::Register()
{
    RegisterType(TypeIdStatic(), TypeNameStatic(), new ThreadSafeAllocator<GLTFFile>());
}

bool GLTFFile::Load(Stream& src)
{
    ZoneScoped;

    models.clear();
    materials.clear();
    textures.clear();
    animations.clear();
    rootNodes.clear();

#if TURSO3D_GLTF
    AutoArrayPtr<char> buffer;
    cgltf_data* data = ParseGLTF(src, buffer);
    if (!data)
        return false;

    // Node hierarchy. Use the default scene, or the first scene, or all parentless nodes if there are no scenes
    std::map<const cgltf_node*, NodeDesc*> nodeMap;
    std::vector<const cgltf_node*> roots;
    const cgltf_scene* scene = data->scene ? data->scene : (data->scenes_count ? &data->scenes[0] : nullptr);
    if (scene)
    {
        for (size_t i = 0; i < scene->nodes_count; ++i)
            roots.push_back(scene->nodes[i]);
    }
    else
    {
        for (size_t i = 0; i < data->nodes_count; ++i)
        {
            if (!data->nodes[i].parent)
                roots.push_back(&data->nodes[i]);
        }
    }

    rootNodes.resize(roots.size());
    for (size_t i = 0; i < roots.size(); ++i)
        BuildNode(data, roots[i], rootNodes[i], nodeMap);

    // Textures, indexed by GLTF texture. Embedded images are stored by their image name, which may be shared by several textures with different samplers
    std::set<std::string> usedNames;
    textures.resize(data->textures_count);
    for (size_t i = 0; i < data->textures_count; ++i)
    {
        const cgltf_texture& tex = data->textures[i];
        const cgltf_image* image = tex.image;
        std::string imageName;
        if (image && image->name && image->name[0])
            imageName = image->name;
        else if (image)
            imageName = FormatString("Image%d", (int)cgltf_image_index(data, image));
        else
            imageName = FormatString("Texture%d", (int)i);

        textures[i] = BuildTexture(tex, src.Name(), UniqueName(src.Name() + "#" + imageName, usedNames));
    }

    // Materials
    usedNames.clear();
    materials.resize(data->materials_count);
    for (size_t i = 0; i < data->materials_count; ++i)
    {
        const cgltf_material& mat = data->materials[i];
        std::string matName = mat.name && mat.name[0] ? mat.name : FormatString("Material%d", (int)i);
        materials[i] = BuildMaterial(data, mat, UniqueName(src.Name() + "#" + matName, usedNames), textures);
    }

    // Models
    std::vector<MeshSkinData> skinDatas(data->meshes_count);
    std::vector<std::vector<const cgltf_material*> > meshMaterials(data->meshes_count);
    models.resize(data->meshes_count);
    for (size_t i = 0; i < data->meshes_count; ++i)
    {
        const cgltf_mesh& mesh = data->meshes[i];
        std::string meshName = mesh.name && mesh.name[0] ? mesh.name : FormatString("Mesh%d", (int)i);
        models[i] = BuildModel(mesh, src.Name() + "#" + meshName, skinDatas[i], meshMaterials[i]);
    }

    // Skins
    std::vector<std::vector<SkinBoneData> > boneDatas(data->skins_count);
    for (size_t i = 0; i < data->skins_count; ++i)
    {
        const cgltf_skin& skin = data->skins[i];
        std::vector<SkinBoneData>& boneData = boneDatas[i];
        boneData.resize(skin.joints_count);

        for (size_t j = 0; j < skin.joints_count; ++j)
        {
            auto nIt = nodeMap.find(skin.joints[j]);
            if (nIt == nodeMap.end())
                continue;

            NodeDesc* desc = nIt->second;
            boneData[j].nameHash = StringHash(desc->name);
            boneData[j].bounds = BoundingBox(); // Calculated later
            boneData[j].offsetMatrix = InverseBindMatrix(skin, j);
        }
    }

    // Attach models to nodes. Process in node index order so that the result is deterministic if a mesh is used with several skins
    std::vector<NodeDesc> skeletons(data->skins_count);
    std::vector<bool> skeletonsBuilt(data->skins_count, false);
    std::vector<const cgltf_skin*> modelSkins(data->meshes_count, nullptr);

    for (size_t i = 0; i < data->nodes_count; ++i)
    {
        const cgltf_node* node = &data->nodes[i];
        auto nIt = nodeMap.find(node);
        if (nIt == nodeMap.end() || !node->mesh)
            continue;

        size_t meshIndex = cgltf_mesh_index(data, node->mesh);
        Model* model = models[meshIndex];
        if (!model)
            continue;

        nIt->second->drawableTypeId = node->skin ? TYPEID_ANIMATEDMODEL : TYPEID_STATICMODEL;
        nIt->second->model = ResourceRef(TYPEID_MODEL, model->Name());

        // Materials per geometry. Primitives without a material get the default material
        const std::vector<const cgltf_material*>& geometryMaterials = meshMaterials[meshIndex];
        nIt->second->materials.clear();
        for (size_t j = 0; j < geometryMaterials.size(); ++j)
        {
            Material* material = geometryMaterials[j] ? materials[cgltf_material_index(data, geometryMaterials[j])].Get() : nullptr;
            nIt->second->materials.push_back(ResourceRef(TYPEID_MATERIAL, material ? material->Name() : std::string()));
        }
        LOGDEBUGF("Attached model %s to GLTF node %s", model->Name().c_str(), nIt->second->name.c_str());

        // A skinned mesh node's own transform is ignored in GLTF skinning, so only the skin's joints matter
        if (!node->skin || !skinDatas[meshIndex].numVertices)
            continue;

        if (modelSkins[meshIndex])
        {
            if (modelSkins[meshIndex] != node->skin)
                LOGWARNINGF("Model %s is used with several skins, using the first", model->Name().c_str());
            continue;
        }

        size_t skinIndex = cgltf_skin_index(data, node->skin);
        if (!skeletonsBuilt[skinIndex])
        {
            skeletons[skinIndex] = BuildSkeleton(data, *node->skin);
            skeletonsBuilt[skinIndex] = true;
        }

        // Build the model's own skin data from the joints it uses, in compacted joint order. Bone bounds are specific to the model's vertices
        const MeshSkinData& meshSkinData = skinDatas[meshIndex];
        const std::vector<SkinBoneData>& skinBoneData = boneDatas[skinIndex];
        std::vector<SkinBoneData> modelBoneData(meshSkinData.jointMap.size());
        for (size_t j = 0; j < meshSkinData.jointMap.size(); ++j)
        {
            uint32_t jointIndex = meshSkinData.jointMap[j];
            if (jointIndex < skinBoneData.size())
                modelBoneData[j] = skinBoneData[jointIndex];
            else
                LOGWARNINGF("Model %s refers to joint %d outside its skin", model->Name().c_str(), (int)jointIndex);
        }

        CalculateBoneBounds(modelBoneData, meshSkinData);

        model->SetSkeleton(skeletons[skinIndex]);
        model->SetSkinData(modelBoneData);
        modelSkins[meshIndex] = node->skin;
    }

    // Animations
    animations.resize(data->animations_count);
    for (size_t i = 0; i < data->animations_count; ++i)
    {
        const cgltf_animation& anim = data->animations[i];
        std::string animName = anim.name && anim.name[0] ? anim.name : FormatString("Animation%d", (int)i);
        animations[i] = BuildAnimation(data, anim, src.Name() + "#" + animName, animName, nodeMap);
    }

    cgltf_free(data);
    return true;
#else
    LOGERROR("Can not read GLTF data, support compiled out");
    return false;
#endif
}

bool GLTFFile::ReadImageData(std::vector<GLTFImageData>& dest) const
{
#ifdef TURSO3D_GLTF
    dest.clear();

    AutoPtr<Stream> file = Cache::Open(Name());
    if (!file)
        return false;

    AutoArrayPtr<char> buffer;
    cgltf_data* data = ParseGLTF(*file, buffer);
    if (!data)
        return false;

    dest.resize(data->textures_count);
    for (size_t i = 0; i < data->textures_count; ++i)
    {
        const cgltf_image* image = data->textures[i].image;
        if (!image)
            continue;

        GLTFImageData& imageData = dest[i];
        std::string mimeType = image->mime_type ? image->mime_type : "";

        if (image->buffer_view)
        {
            const uint8_t* bytes = static_cast<const uint8_t*>(cgltf_buffer_view_data(image->buffer_view));
            if (bytes)
                imageData.data.assign(bytes, bytes + image->buffer_view->size);
        }
        else if (image->uri && !strncmp(image->uri, "data:", 5))
        {
            std::string uriMimeType;
            if (DecodeDataURI(image->uri, imageData.data, &uriMimeType) && mimeType.empty())
                mimeType = uriMimeType;
        }
        else if (image->uri)
        {
            imageData.uri = image->uri;
            imageData.uri.resize(cgltf_decode_uri(&imageData.uri[0]));
        }

        if (imageData.data.empty() && imageData.uri.empty())
            continue;

        imageData.imageIndex = (uint32_t)cgltf_image_index(data, image);
        imageData.extension = imageData.uri.length() ? FS::Extension(imageData.uri, true) : ImageExtension(mimeType, imageData.data);
    }

    cgltf_free(data);
    return true;
#else
    LOGERROR("Can not read GLTF image data, support compiled out");
    return false;
#endif
}
