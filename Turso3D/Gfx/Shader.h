// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../IO/StringHash.h"
#include "../Resource/Resource.h"
#include "GfxDefs.h"

class ShaderProgram;

/// %Shader resource, from which GPU shader programs can be compiled with optional defines. The source contains both vertex and fragment shader, with entry points vert() and frag(), and COMPILEVS / COMPILEFS defined respectively during compilation. Supports #include relative to the shader file.
class Shader : public Resource
{
    OBJECT(TYPEID_SHADER, Shader);

public:
    Shader();
    ~Shader();

    static void Register();

    bool Load(Stream& src) override;

    /// Set source code directly. Clears cached programs.
    void Define(const std::string& code);
    /// Create program or return cached one, if already created with same defines. Defines are space-separated, optionally with values as NAME=VALUE. Defines not referenced in the source are ignored to avoid redundant programs. Not threadsafe.
    ShaderProgram* CreateProgram(const std::string& vsDefines = JSONValue::emptyString, const std::string& fsDefines = JSONValue::emptyString);

    const std::string& SourceCode() const { return sourceCode; }

    /// List all created programs from shader resources for preloading as a JSON array.
    static void ListPrograms(JSONValue& dest);
    /// Preload one program from the list created by ListPrograms(). On a web build unsupported skinned-instanced programs are loaded as skinned instead. Return true when has reached the end.
    static bool PreloadProgram(const JSONValue& programList, size_t& idx);

private:
    std::string NormalizeDefines(const std::string& defines);
    bool ProcessIncludes(std::string& code, Stream& source);

    std::map<std::pair<StringHash, StringHash>, RefPtr<ShaderProgram> > programs;
    std::string sourceCode;
};
