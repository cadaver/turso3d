// For conditions of distribution and use, see copyright notice in License.txt

#include "GLHeaders.h"
#include "Shader.h"
#include "ShaderProgram.h"
#include "../Base/ThreadSafeAllocator.h"
#include "../Base/ThreadUtils.h"
#include "../IO/FS.h"
#include "../IO/Log.h"
#include "../Resource/Cache.h"

#include <algorithm>
#include <set>

Shader::Shader()
{
}

Shader::~Shader()
{
}

void Shader::Register()
{
    RegisterType(TypeIdStatic(), TypeNameStatic(), new ThreadSafeAllocator<Shader>());
}

bool Shader::Load(Stream& src)
{
    sourceCode.clear();
    ProcessIncludes(sourceCode, src);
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
    assert(IsMainThread());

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

    ShaderProgram* newVariation = new ShaderProgram();
    newVariation->Define(sourceCode, Name(), vsDefines, fsDefines);
    programs[hashPair] = newVariation;
    programs[normalizedHashPair] = newVariation;
    return newVariation;
}

void Shader::ListPrograms(JSONValue& dest)
{
    std::vector<Resource*> allShaders = Cache::ResourcesByType<Shader>();
    
    for (auto it = allShaders.begin(); it != allShaders.end(); ++it)
    {
        Shader* shader = static_cast<Shader*>(*it);

        // The programs are stored with both normalized & non-normalized defines. Store only the unique programs
        std::set<ShaderProgram*> programs;
        for (auto pIt = shader->programs.begin(); pIt != shader->programs.end(); ++pIt)
            programs.insert(pIt->second);

        for (auto pIt = programs.begin(); pIt != programs.end(); ++pIt)
        {
            JSONValue entry;
            entry["shader"] = shader->Name();
            entry["vsDefines"] = (*pIt)->VSDefines();
            entry["fsDefines"] = (*pIt)->FSDefines();
            dest.Push(entry);
        }
    }
}

bool Shader::PreloadProgram(const JSONValue& programList, size_t& idx)
{
    if (idx < programList.Size())
    {
        const JSONValue& entry = programList[idx++];
        Shader* shader = Cache::Load<Shader>(entry["shader"].GetString());
        if (shader)
        {
#ifndef GL_ES_VERSION_3_0
            const std::string& vsDefines = entry["vsDefines"].GetString();
#else
            std::string vsDefines = entry["vsDefines"].GetString();
            ReplaceInPlace(vsDefines, "SKINNED_INSTANCED", "SKINNED");
#endif
            const std::string& fsDefines = entry["fsDefines"].GetString();
            LOGINFOF("Preloading shader %s %s %s", shader->Name().c_str(), vsDefines.c_str(), fsDefines.c_str());
            shader->CreateProgram(vsDefines, fsDefines);
        }
    }

    return idx >= programList.Size();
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

bool Shader::ProcessIncludes(std::string& code, Stream& src)
{
    while (!src.IsEof())
    {
        std::string line = src.ReadLine();

        if (StartsWith(line, "#include"))
        {
            std::string includeFileName = Trim(FS::Path(src.Name()) + Replace(line.substr(9), "\"", ""));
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
