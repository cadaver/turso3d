// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "GfxDefs.h"
#include "../Base/RefPtr.h"
#include "../IO/JSONValue.h"
#include "../IO/StringHash.h"

/// GPU vertex and fragment shader combination.
class ShaderProgram : public RefCounted
{
public:
    ShaderProgram();
    ~ShaderProgram();

    /// Compile and link from combined shader source code. Defines are space-separated, optionally with values as NAME=VALUE. Shader name is used in log messages.
    bool Define(const std::string& sourceCode, const std::string& shaderName = JSONValue::emptyString, const std::string& vsDefines = JSONValue::emptyString, const std::string& fsDefines = JSONValue::emptyString);
    /// Bind for rendering. Return false if not successfully linked.
    bool Bind();

    const std::string& ShaderName() const { return shaderName; }
    std::string VSDefines() const;
    std::string FSDefines() const;
    /// Return bitmask of vertex attributes used by the program.
    uint32_t Attributes() const { return attributes; }
    /// Return uniform locations by name hash.
    const std::map<StringHash, int>& Uniforms() const { return uniforms; }
    /// Return uniform location, or -1 if not found.
    int Uniform(const std::string& name) const;
    int Uniform(const char* name) const;
    int Uniform(StringHash name) const;
    int Uniform(PresetUniform uniform) const { return presetUniforms[uniform]; }

    uint32_t GLProgram() const { return program; }

private:
    bool Create(const std::string& sourceCode, const std::vector<std::string>& vsDefines, const std::vector<std::string>& fsDefines);
    void FreeGPU();

    uint32_t program;
    uint32_t attributes;
    std::map<StringHash, int> uniforms;
    int presetUniforms[MAX_PRESET_UNIFORMS];
    std::string shaderName;
    uint16_t vsDefinesStart;
    uint16_t vsDefinesLength;
    uint16_t fsDefinesStart;
    uint16_t fsDefinesLength;
};
