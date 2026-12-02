// For conditions of distribution and use, see copyright notice in License.txt

#include "Shader.h"
#include "ShaderProgram.h"
#include "../IO/FS.h"
#include "../IO/Log.h"
#include "../Resource/Cache.h"

#include <algorithm>

Shader::Shader()
{
}

Shader::~Shader()
{
}

void Shader::Register()
{
    RegisterType<Shader>();
}

bool Shader::Load(Stream& source)
{
    sourceCode.clear();
    ProcessIncludes(sourceCode, source);
    programs.clear();
    return true;
}

void Shader::Define(const std::string& code)
{
    sourceCode = code;
    programs.clear();
}

ShaderProgram* Shader::CreateProgram(const std::string& vsDefinesIn, const std::string& fsDefinesIn)
{
    auto hashPair = std::make_pair(StringHash(vsDefinesIn), StringHash(fsDefinesIn));

    auto it = programs.find(hashPair);
    if (it != programs.end())
        return it->second;
    
    // If initially not found, normalize the defines and try again. Remove unused defines
    std::string vsDefines = NormalizeDefines(vsDefinesIn);
    std::string fsDefines = NormalizeDefines(fsDefinesIn);
    auto normalizedHashPair = std::make_pair(StringHash(vsDefines), StringHash(fsDefines));
    it = programs.find(normalizedHashPair);
    if (it != programs.end())
        return it->second;

    ShaderProgram* newVariation = ShaderProgram::Allocate();
    newVariation->Define(sourceCode, Name(), vsDefines, fsDefines);
    programs[hashPair] = newVariation;
    programs[normalizedHashPair] = newVariation;
    return newVariation;
}

std::string Shader::NormalizeDefines(const std::string& defines)
{
    std::string ret;
    std::vector<std::string> definesVec = Split(defines, ' ');
    std::sort(definesVec.begin(), definesVec.end());

    for (auto it = definesVec.begin(); it != definesVec.end();)
    {
        bool used = false;

        std::string& str = *it;
        size_t equalsPos = str.find('=');
        if (equalsPos == std::string::npos)
        {
            if (sourceCode.find(str) != std::string::npos)
                used = true;
        }
        else
        {
            std::string beginPart = str.substr(0, equalsPos);
            if (sourceCode.find(beginPart) != std::string::npos)
                used = true;
        }

        if (!used)
            it = definesVec.erase(it);
        else
            ++it;
    }

    for (auto it = definesVec.begin(); it != definesVec.end(); ++it)
    {
        if (it != definesVec.begin())
            ret += " ";
        ret += *it;
    }

    return ret;
}

bool Shader::ProcessIncludes(std::string& code, Stream& source)
{
    while (!source.IsEof())
    {
        std::string line = source.ReadLine();

        if (StartsWith(line, "#include"))
        {
            std::string includeFileName = Trim(FS::Path(source.Name()) + Replace(line.substr(9), "\"", ""));
            AutoPtr<Stream> includeStream = Cache::Open(includeFileName);
            if (!includeStream)
                return false;

            // Add the include file into the current code recursively
            if (!ProcessIncludes(code, *includeStream))
                return false;
        }
        else
        {
            code += line;
            code += "\n";
        }
    }

    // Finally insert an empty line to mark space between files
    code += "\n";

    return true;
}
