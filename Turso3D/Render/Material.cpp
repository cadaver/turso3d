// For conditions of distribution and use, see copyright notice in License.txt

#include "Material.h"
#include "../Base/ThreadSafeAllocator.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/Shader.h"
#include "../Gfx/ShaderProgram.h"
#include "../Gfx/Texture.h"
#include "../Gfx/UniformBuffer.h"
#include "../IO/Log.h"
#include "../Resource/JSONFile.h"
#include "../Resource/Cache.h"

#include <tracy/Tracy.hpp>

const char* passNames[] = 
{
    "shadow",
    "opaque",
    "alpha",
    nullptr
};

const char* geometryDefines[] = 
{
    "",
    "INSTANCED ",
    "SKINNED ",
    "SKINNED_INSTANCED ",
    "BILLBOARD ",
    nullptr
};

static RefPtr<Material> defaultMaterial;
static std::string globalVSDefines;
static std::string globalFSDefines;

Pass::Pass() :
    parent(nullptr),
    blendMode(BLEND_REPLACE),
    depthTest(CMP_LESS_EQUAL),
    colorWrite(true),
    depthWrite(true),
    shadersDirty(false)
{
}

Pass::~Pass()
{
}

void Pass::SetParent(Material* material)
{
    parent = material;
}

void Pass::LoadJSON(const JSONValue& source)
{
    ZoneScoped;

    SetShader(Cache::Load<Shader>(source["shader"].GetString()), source["vsDefines"].GetString(), source["fsDefines"].GetString());

    SetRenderState(
        (BlendMode)ListIndex(source["blendMode"].GetString(), blendModeNames, BLEND_REPLACE), 
        (CompareMode)ListIndex(source["depthTest"].GetString(), compareModeNames, CMP_LESS_EQUAL),
        source.Contains("colorWrite") ? source["colorWrite"].GetBool() : true, 
        source.Contains("depthWrite") ? source["depthWrite"].GetBool() : true
    );
}

void Pass::SaveJSON(JSONValue& dest) const
{
    dest.SetEmptyObject();

    // Values that equal the load defaults are omitted
    if (shader)
        dest["shader"] = shader->Name();
    std::string trimmedVSDefines = Trim(vsDefines);
    std::string trimmedFSDefines = Trim(fsDefines);
    if (trimmedVSDefines.length())
        dest["vsDefines"] = trimmedVSDefines;
    if (trimmedFSDefines.length())
        dest["fsDefines"] = trimmedFSDefines;
    if (blendMode != BLEND_REPLACE)
        dest["blendMode"] = blendModeNames[blendMode];
    if (depthTest != CMP_LESS_EQUAL)
        dest["depthTest"] = compareModeNames[depthTest];
    if (!colorWrite)
        dest["colorWrite"] = false;
    if (!depthWrite)
        dest["depthWrite"] = false;
}

void Pass::SetShader(Shader* shader_)
{
    shader = shader_;
    ResetShaderPrograms();
}

void Pass::SetShader(Shader* shader_, const std::string& vsDefines_, const std::string& fsDefines_)
{
    SetShader(shader_);

    vsDefines = vsDefines_;
    fsDefines = fsDefines_;
    // Add space to allow concatenation of further defines
    if (vsDefines.length())
        vsDefines += " ";
    if (fsDefines.length())
        fsDefines += " ";
}

void Pass::SetRenderState(BlendMode blendMode_, CompareMode depthTest_, bool colorWrite_, bool depthWrite_)
{
    blendMode = blendMode_;
    depthTest = depthTest_;
    colorWrite = colorWrite_;
    depthWrite = depthWrite_;
}

ShaderProgram* Pass::CreateShaderProgram(uint8_t programBits)
{
    if (!shader)
        return nullptr;

    if (shadersDirty)
    {
        for (size_t i = 0; i < MAX_SHADER_VARIATIONS; ++i)
            shaderPrograms[i].Reset();
        shadersDirty = false;
    }

    ShaderProgram* newShaderProgram = shader->CreateProgram(
        Material::GlobalVSDefines() + parent->VSDefines() + vsDefines + geometryDefines[programBits],
        Material::GlobalFSDefines() + parent->FSDefines() + fsDefines
    );

    shaderPrograms[programBits] = newShaderProgram;
    return newShaderProgram;
}

void Pass::Bind(bool flipCullMode)
{
    CullMode cullMode = parent->GetCullMode();
    if (flipCullMode)
    {
        if (cullMode == CULL_FRONT)
            cullMode = CULL_BACK;
        else if (cullMode == CULL_BACK)
            cullMode = CULL_FRONT;
    }

    Gfx::SetRenderState(blendMode, cullMode, depthTest, colorWrite, depthWrite);
}

Material::Material() :
    cullMode(CULL_BACK),
    sortGroup(0),
    uniformsDirty(false)
{
}

Material::~Material()
{
}

void Material::Register()
{
    RegisterType(TypeIdStatic(), TypeNameStatic(), new ThreadSafeAllocator<Material>());
    RegisterType(Pass::TypeIdStatic(), Pass::TypeNameStatic(), new ThreadSafeAllocator<Pass>());
}

bool Material::Load(Stream& source)
{
    ZoneScoped;

    JSONFile loadJSON;
    if (!loadJSON.Load(source))
        return false;

    const JSONValue& root = loadJSON.Root();

    if (root.Contains("uniforms"))
    {
        std::vector<std::pair<std::string, Vector4> > newUniforms;

        const JSONArray& jsonUniforms = root["uniforms"].GetArray();
        for (auto it = jsonUniforms.begin(); it != jsonUniforms.end(); ++it)
        {
            const JSONObject& jsonUniform = it->GetObject();
            if (jsonUniform.size() == 1)
            {
                auto uIt = jsonUniform.begin();
                newUniforms.push_back(std::make_pair(uIt->first, Vector4(uIt->second.GetString())));
            }
        }

        DefineUniforms(newUniforms);
    }

    if (root.Contains("cullMode"))
        cullMode = (CullMode)ListIndex(root["cullMode"].GetString(), cullModeNames, CULL_BACK);
    else
        cullMode = CULL_BACK;

    SetSortGroup(root.Contains("sortGroup") ? (uint8_t)Clamp((int)root["sortGroup"].GetNumber(), 0, (int)MAX_MATERIAL_SORT_GROUP) : 0);

    for (size_t i = 0; i < MAX_PASS_TYPES; ++i)
        passes[i].Reset();

    SetShaderDefines(root["vsDefines"].GetString(), root["fsDefines"].GetString());

    if (root.Contains("passes"))
    {
        const JSONObject& jsonPasses = root["passes"].GetObject();
        for (auto it = jsonPasses.begin(); it != jsonPasses.end(); ++it)
        {
            PassType type = (PassType)ListIndex(it->first.c_str(), passNames, MAX_PASS_TYPES);
            if (type != MAX_PASS_TYPES)
            {
                Pass* newPass = CreatePass(type);
                newPass->LoadJSON(it->second);
            }
        }
    }
    
    ResetTextures();
    if (root.Contains("textures"))
    {
        const JSONObject& jsonTextures = root["textures"].GetObject();
        for (auto it = jsonTextures.begin(); it != jsonTextures.end(); ++it)
            SetTexture(ParseInt(it->first), Cache::Load<Texture>(it->second.GetString()));
    }

    return true;
}

bool Material::Save(Stream& dest)
{
    ZoneScoped;

    JSONFile json;
    JSONValue& root = json.Root();
    root.SetEmptyObject();

    // Values that equal the load defaults are omitted
    if (cullMode != CULL_BACK)
        root["cullMode"] = cullModeNames[cullMode];
    if (sortGroup)
        root["sortGroup"] = (int)sortGroup;

    std::string trimmedVSDefines = Trim(vsDefines);
    std::string trimmedFSDefines = Trim(fsDefines);
    if (trimmedVSDefines.length())
        root["vsDefines"] = trimmedVSDefines;
    if (trimmedFSDefines.length())
        root["fsDefines"] = trimmedFSDefines;

    JSONValue jsonPasses;
    jsonPasses.SetEmptyObject();
    for (size_t i = 0; i < MAX_PASS_TYPES; ++i)
    {
        if (passes[i])
            passes[i]->SaveJSON(jsonPasses[passNames[i]]);
    }
    if (!jsonPasses.Empty())
        root["passes"] = jsonPasses;

    JSONValue jsonTextures;
    jsonTextures.SetEmptyObject();
    for (size_t i = 0; i < MAX_MATERIAL_TEXTURE_UNITS; ++i)
    {
        if (!textures[i])
            continue;

        // Textures are referred to by resource name, so textures created in code can not be saved
        if (textures[i]->Name().empty())
            LOGWARNINGF("Can not save unnamed texture in unit %d of material %s", (int)i, name.c_str());
        else
            jsonTextures[ToString((int)i)] = textures[i]->Name();
    }
    if (!jsonTextures.Empty())
        root["textures"] = jsonTextures;

    // Uniforms are an array of single-value objects to preserve their order
    if (uniformValues.size())
    {
        JSONValue jsonUniforms;
        jsonUniforms.SetEmptyArray();
        for (size_t i = 0; i < uniformValues.size(); ++i)
        {
            JSONValue jsonUniform;
            jsonUniform.SetEmptyObject();
            jsonUniform[uniformNames[i]] = uniformValues[i].ToString();
            jsonUniforms.Push(jsonUniform);
        }
        root["uniforms"] = jsonUniforms;
    }

    return json.Save(dest);
}

RefPtr<Material> Material::Clone()
{
    RefPtr<Material> ret(Material::Allocate());
    
    ret->cullMode = cullMode;
    ret->sortGroup = sortGroup;

    for (size_t i = 0; i < MAX_PASS_TYPES; ++i)
    {
        Pass* pass = passes[i];

        if (pass)
        {
            Pass* clonePass = ret->CreatePass((PassType)i);
            clonePass->SetShader(pass->GetShader(), pass->VSDefines(), pass->FSDefines());
            clonePass->SetRenderState(pass->GetBlendMode(), pass->GetDepthTest(), pass->GetColorWrite(), pass->GetDepthWrite());
        }
    }

    for (size_t i = 0; i < MAX_MATERIAL_TEXTURE_UNITS; ++i)
        ret->textures[i] = textures[i];

    ret->uniformBuffer = uniformBuffer;
    ret->uniformValues = uniformValues;
    ret->uniformNameHashes = uniformNameHashes;
    ret->uniformNames = uniformNames;
    ret->vsDefines = vsDefines;
    ret->fsDefines = fsDefines;

    // If the original material was never bound, its uniform buffer was never created. In that case ensure the clone material to create & update its buffer
    ret->uniformsDirty = !ret->uniformBuffer;

    return ret;
}

Pass* Material::CreatePass(PassType type)
{
    if (!passes[type])
    {
        passes[type] = Pass::Allocate();
        passes[type]->SetParent(this);
    }
    
    return passes[type];
}

void Material::RemovePass(PassType type)
{
    passes[type].Reset();
}

void Material::SetTexture(size_t index, Texture* texture)
{
    if (index < MAX_MATERIAL_TEXTURE_UNITS)
        textures[index] = texture;
}

void Material::ResetTextures()
{
    for (size_t i = 0; i < MAX_MATERIAL_TEXTURE_UNITS; ++i)
        textures[i].Reset();
}

void Material::SetShaderDefines(const std::string& vsDefines_, const std::string& fsDefines_)
{
    vsDefines = vsDefines_;
    fsDefines = fsDefines_;
    if (vsDefines.length())
        vsDefines += " ";
    if (fsDefines.length())
        fsDefines += " ";
    
    for (size_t i = 0; i < MAX_PASS_TYPES; ++i)
    {
        if (passes[i])
            passes[i]->ResetShaderPrograms();
    }
}

void Material::DefineUniforms(size_t numUniforms, const char** names)
{
    uniformNameHashes.resize(numUniforms);
    uniformNames.resize(numUniforms);
    // Vector4 is not initialized by default, so initialize new values explicitly
    uniformValues.resize(numUniforms, Vector4::ZERO);

    for (size_t i = 0; i < numUniforms; ++i)
    {
        uniformNameHashes[i] = StringHash(names[i]);
        uniformNames[i] = names[i];
    }

    uniformsDirty = true;
}

void Material::DefineUniforms(const std::vector<std::string>& names)
{
    uniformNameHashes.resize(names.size());
    // Vector4 is not initialized by default, so initialize new values explicitly
    uniformValues.resize(names.size(), Vector4::ZERO);
    uniformNames = names;

    for (size_t i = 0; i < names.size(); ++i)
        uniformNameHashes[i] = StringHash(names[i]);

    uniformsDirty = true;
}

void Material::DefineUniforms(const std::vector<std::pair<std::string, Vector4> >& uniforms)
{
    uniformValues.resize(uniforms.size());
    uniformNameHashes.resize(uniforms.size());
    uniformNames.resize(uniforms.size());

    for (size_t i = 0; i < uniforms.size(); ++i)
    {
        uniformNameHashes[i] = StringHash(uniforms[i].first);
        uniformNames[i] = uniforms[i].first;
        uniformValues[i] = uniforms[i].second;
    }

    uniformsDirty = true;
}

void Material::SetUniform(size_t index, const Vector4& value)
{
    if (index >= uniformValues.size())
        return;

    uniformValues[index] = value;
    uniformsDirty = true;
}

void Material::SetUniform(const std::string& name_, const Vector4& value)
{
    SetUniform(StringHash(name_), value);
}

void Material::SetUniform(const char* name_, const Vector4& value)
{
    SetUniform(StringHash(name_), value);
}

void Material::SetUniform(StringHash nameHash_, const Vector4& value)
{
    for (size_t i = 0; i < uniformNameHashes.size(); ++i)
    {
        if (uniformNameHashes[i] == nameHash_)
        {
            uniformValues[i] = value;
            uniformsDirty = true;
            return;
        }
    }
}

void Material::SetGlobalShaderDefines(const std::string& vsDefines_, const std::string& fsDefines_)
{
    globalVSDefines = vsDefines_;
    globalFSDefines = fsDefines_;
    if (globalVSDefines.length())
        globalVSDefines += " ";
    if (globalFSDefines.length())
        globalFSDefines += " ";

    std::vector<Resource*> allMaterials = Cache::ResourcesByType<Material>();

    for (auto it = allMaterials.begin(); it != allMaterials.end(); ++it)
        ResetShaderPrograms(static_cast<Material*>(*it));

    ResetShaderPrograms(defaultMaterial);
}

void Material::ResetShaderPrograms(Material* material)
{
    if (!material)
        return;

    for (size_t i = 0; i < MAX_PASS_TYPES; ++i)
    {
        if (material->passes[i])
            material->passes[i]->ResetShaderPrograms();
    }
}

void Material::SetCullMode(CullMode mode)
{
    cullMode = mode;
}

void Material::SetSortGroup(uint8_t group)
{
    sortGroup = Min(group, MAX_MATERIAL_SORT_GROUP);
}

void Material::Bind()
{
    for (uint8_t i = 0; i < MAX_MATERIAL_TEXTURE_UNITS; ++i)
    {
        if (textures[i])
            textures[i]->Bind(i);
    }

    if (uniformsDirty)
        CreateOrUpdateUniformBuffer();

    if (uniformBuffer)
        uniformBuffer->Bind(UB_MATERIALDATA);
}

void Material::CreateOrUpdateUniformBuffer()
{
    // If is a shared uniform buffer from clone operation, make unique now
    if (!uniformBuffer || uniformBuffer->Refs() > 1)
        uniformBuffer = new UniformBuffer();

    uint32_t dataSize = (uint32_t)uniformValues.size() * sizeof(Vector4);
    if (dataSize != uniformBuffer->Size())
        uniformBuffer->Define(USAGE_DEFAULT, dataSize, uniformValues.data());
    else
        uniformBuffer->SetData(0, dataSize, uniformValues.data());

    uniformsDirty = false;
}

const Vector4& Material::Uniform(const std::string& name_) const
{
    return Uniform(StringHash(name_));
}

const Vector4& Material::Uniform(const char* name_) const
{
    return Uniform(StringHash(name_));
}

const Vector4& Material::Uniform(StringHash nameHash_) const
{
    for (size_t i = 0; i < uniformNameHashes.size(); ++i)
    {
        if (uniformNameHashes[i] == nameHash_)
            return uniformValues[i];
    }

    return Vector4::ZERO;
}

Material* Material::DefaultMaterial()
{
    // Create on demand
    if (!defaultMaterial)
    {
        defaultMaterial = Material::Allocate();

        std::vector<std::pair<std::string, Vector4> > defaultUniforms;
        defaultUniforms.push_back(std::make_pair("matDiffColor", Vector4::ONE));
        defaultUniforms.push_back(std::make_pair("matSpecColor", Vector4(0.25f, 0.25f, 0.25f, 1.0f)));
        defaultMaterial->DefineUniforms(defaultUniforms);

        Pass* pass = defaultMaterial->CreatePass(PASS_SHADOW);
        pass->SetShader(Cache::Load<Shader>("Shaders/Shadow.glsl"));
        pass->SetRenderState(BLEND_REPLACE, CMP_LESS_EQUAL, false, true);

        pass = defaultMaterial->CreatePass(PASS_OPAQUE);
        pass->SetShader(Cache::Load<Shader>("Shaders/NoTexture.glsl"));
        pass->SetRenderState(BLEND_REPLACE, CMP_LESS_EQUAL, true, true);
    }

    return defaultMaterial;
}

void Material::FreeDefaultMaterial()
{
    defaultMaterial.Reset();
}

const std::string& Material::GlobalVSDefines()
{
    return globalVSDefines;
}

const std::string& Material::GlobalFSDefines()
{
    return globalFSDefines;
}