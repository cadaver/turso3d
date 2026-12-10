// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/AutoPtr.h"
#include "../Gfx/GfxDefs.h"
#include "../IO/StringHash.h"
#include "../Math/Vector4.h"
#include "../Resource/Resource.h"

class JSONFile;
class JSONValue;
class Material;
class Shader;
class ShaderProgram;
class Texture;
class UniformBuffer;

enum PassType
{
    PASS_SHADOW = 0,
    PASS_OPAQUE,
    PASS_ALPHA,
    MAX_PASS_TYPES
};

/// Render pass within a material, using a specific shader and renderstate.
class Pass : public Object
{
    OBJECT(TYPEID_PASS, Pass);

public:
    Pass();
    ~Pass();

    void SetParent(Material* material);
    void LoadJSON(const JSONValue& source);
    void SaveJSON(JSONValue& dest) const;
    /// Set shader and pass-specific defines. These are combined with the global and material defines when creating shader programs.
    void SetShader(Shader* shader, const std::string& vsDefines = JSONValue::emptyString, const std::string& fsDefines = JSONValue::emptyString);
    /// Set cached shaders to be recreated.
    void ResetShaderPrograms() { shadersDirty = true; }
    void SetRenderState(BlendMode blendMode, CompareMode depthTest = CMP_LESS, bool colorWrite = true, bool depthWrite = true);
    /// Apply renderstate. Culling mode is taken from the parent material.
    void Bind();

    /// Return shader program for a geometry type (SP_* constant), creating it on first use. Not threadsafe; called from view rendering.
    ShaderProgram* GetShaderProgram(uint8_t programBits)
    {
        if (shaderPrograms[programBits] && !shadersDirty)
            return shaderPrograms[programBits];
        else
            return CreateShaderProgram(programBits);
    }

    Material* Parent() const { return parent; }
    Shader* GetShader() const { return shader; }
    const std::string& VSDefines() const { return vsDefines; }
    const std::string& FSDefines() const { return fsDefines; }
    BlendMode GetBlendMode() const { return blendMode; }
    CompareMode GetDepthTest() const { return depthTest; }
    bool GetColorWrite() const { return colorWrite; }
    bool GetDepthWrite() const { return depthWrite; }

private:
    ShaderProgram* CreateShaderProgram(uint8_t programBits);

    Material* parent;
    BlendMode blendMode;
    CompareMode depthTest;
    bool colorWrite;
    bool depthWrite;
    bool shadersDirty;
    RefPtr<ShaderProgram> shaderPrograms[MAX_SHADER_VARIATIONS];
    RefPtr<Shader> shader;
    std::string vsDefines;
    std::string fsDefines;
};

static const uint8_t MAX_MATERIAL_SORT_GROUP = 15;

/// %Material resource for rendering. Specifies passes (shader and renderstate), textures, uniforms and culling mode.
class Material : public Resource
{
    OBJECT(TYPEID_MATERIAL, Material);

public:
    Material();
    ~Material();

    static void Register();

    bool Load(Stream& source) override;
    bool Save(Stream& dest) override;

    /// Return an unnamed copy for per-object modification. Textures and shaders are shared; the uniform buffer is shared until a uniform is changed on either material.
    RefPtr<Material> Clone();
    /// Create a pass, or return existing.
    Pass* CreatePass(PassType type);
    void RemovePass(PassType type);
    /// Set texture to a texture unit, which corresponds to the shader sampler with the same number suffix.
    void SetTexture(size_t index, Texture* texture);
    void ResetTextures();
    /// Set material-specific shader defines for all passes. Clears cached shader programs.
    void SetShaderDefines(const std::string& vsDefines, const std::string& fsDefines);
    /// Define the uniforms of the material's uniform buffer by names. Values are initialized to zero.
    void DefineUniforms(size_t numUniforms, const char** names);
    /// Define the uniforms of the material's uniform buffer by names. Values are initialized to zero.
    void DefineUniforms(const std::vector<std::string>& names);
    /// Define the uniforms of the material's uniform buffer by names and values.
    void DefineUniforms(const std::vector<std::pair<std::string, Vector4> >& uniforms);
    /// Set a uniform value by index. Uniforms must be defined first.
    void SetUniform(size_t index, const Vector4& value);
    /// Set a uniform value by name. No-op if not defined.
    void SetUniform(const std::string& name, const Vector4& value);
    /// Set a uniform value by name. No-op if not defined.
    void SetUniform(const char* name, const Vector4& value);
    /// Set a uniform value by name hash. No-op if not defined.
    void SetUniform(StringHash nameHash, const Vector4& value);
    void SetCullMode(CullMode mode);
    /// Set coarse opaque sort group, 0-15. Opaque batches of higher groups are rendered after lower, for example alpha tested after fully solid. Default 0.
    void SetSortGroup(uint8_t group);
    /// Bind textures and uniform buffer. Update uniforms if were changed. Safe to call only from the main thread.
    void Bind();

    Pass* GetPass(PassType type) const { return passes[type]; }
    Texture* GetTexture(size_t index) const { return textures[index]; }
    UniformBuffer* GetUniformBuffer() const { return uniformBuffer; }
    size_t NumUniforms() const { return uniformValues.size(); }
    const Vector4& Uniform(size_t index) const { return uniformValues[index]; }
    const std::string& UniformName(size_t index) const { return uniformNames[index]; }
    /// Return uniform value by name, or zero if not defined.
    const Vector4& Uniform(const std::string& name) const;
    /// Return uniform value by name, or zero if not defined.
    const Vector4& Uniform(const char* name) const;
    /// Return uniform value by name hash, or zero if not defined.
    const Vector4& Uniform(StringHash nameHash) const;
    CullMode GetCullMode() const { return cullMode; }
    uint8_t SortGroup() const { return sortGroup; }
    const std::string& VSDefines() const { return vsDefines; }
    const std::string& FSDefines() const { return fsDefines; }

    /// Set shader defines applied to all materials. Clears cached shader programs of all materials in the resource cache.
    static void SetGlobalShaderDefines(const std::string& vsDefines, const std::string& fsDefines);
    /// Clear cached shader programs of a material's passes.
    static void ResetShaderPrograms(Material* material);
    /// Return the default untextured material used for drawables with no material assigned, creating it on first use.
    static Material* DefaultMaterial();
    static void FreeDefaultMaterial();
    static const std::string& GlobalVSDefines() { return globalVSDefines; }
    static const std::string& GlobalFSDefines() { return globalFSDefines; }

private:
    void CreateOrUpdateUniformBuffer();

    CullMode cullMode;
    uint8_t sortGroup;
    AutoPtr<Pass> passes[MAX_PASS_TYPES];
    RefPtr<Texture> textures[MAX_MATERIAL_TEXTURE_UNITS];
    RefPtr<UniformBuffer> uniformBuffer;
    std::vector<StringHash> uniformNameHashes;
    std::vector<std::string> uniformNames; // Kept for saving
    std::vector<Vector4> uniformValues;
    std::string vsDefines;
    std::string fsDefines;
    bool uniformsDirty;

    static RefPtr<Material> defaultMaterial;
    static std::string globalVSDefines;
    static std::string globalFSDefines;
};

/// Vertex shader defines for each SP_* geometry type.
extern const char* geometryDefines[];
