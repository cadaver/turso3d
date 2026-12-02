// For conditions of distribution and use, see copyright notice in License.txt

#include "Cache.h"
#include "Resource.h"
#include "../IO/File.h"
#include "../IO/FS.h"
#include "../IO/Log.h"

namespace Cache
{

static std::vector<std::string> searchDirs;
static std::vector<std::map<std::string, RefPtr<Resource> > > resources;

bool AddSearchDir(const std::string& pathName, bool addFirst)
{
    if (!FS::DirExists(pathName))
    {
        LOGERROR("Could not open directory " + pathName);
        return false;
    }

    std::string fixedPath = SanitateDirName(pathName);

    // Check that the same path does not already exist
    for (size_t i = 0; i < searchDirs.size(); ++i)
    {
        if (searchDirs[i] == fixedPath)
            return true;
    }

    if (addFirst)
        searchDirs.insert(searchDirs.begin(), fixedPath);
    else
        searchDirs.push_back(fixedPath);
    
    LOGINFO("Added resource directory " + fixedPath);
    return true;
}

void RemoveSearchDir(const std::string& pathName)
{
    // Convert path to absolute
    std::string fixedPath = SanitateDirName(pathName);

    for (size_t i = 0; i < searchDirs.size(); ++i)
    {
        if (searchDirs[i] == fixedPath)
        {
            searchDirs.erase(searchDirs.begin() + i);
            LOGINFO("Removed resource directory " + fixedPath);
            return;
        }
    }
}

const std::vector<std::string>& SearchDirs()
{
    return searchDirs;
}


static Resource* GetInternal(uint32_t typeId, const std::string& name, bool& found)
{
    found = false;

    if (typeId >= resources.size())
        return nullptr;

    auto it = resources[typeId].find(name);
    if (it != resources[typeId].end())
    {
        found = true;
        return it->second;
    }

    std::string sanitatedName = SanitateFileName(name);

    it = resources[typeId].find(sanitatedName);
    if (it != resources[typeId].end())
    {
        found = true;
        return it->second;
    }

    return nullptr;
}

Resource* Load(uint32_t typeId, const std::string& name)
{
    bool found;
    Resource* existing = GetInternal(typeId, name, found);
    if (found)
        return existing;

    if (typeId >= resources.size())
        resources.resize(typeId + 1);

    std::string sanitatedName = SanitateFileName(name);
    if (sanitatedName.empty())
        return nullptr; // Nothing to search or open

    AutoPtr<Stream> file = Open(sanitatedName);
    if (file)
    {
        Resource* newResource = static_cast<Resource*>(Object::Allocate(typeId));
        if (!newResource)
            return nullptr;
        newResource->SetName(sanitatedName);

        LOGDEBUGF("Loading resource %s", newResource->Name().c_str());
        if (!newResource->Load(file))
            LOGERRORF("Failed to load resource %s", newResource->Name().c_str());
        
        resources[typeId][sanitatedName] = newResource;
        return newResource;
    }
    else
    {
        // Store null resource to fail faster next time and not repeat error messages
        resources[typeId][sanitatedName] = nullptr;
    }

    return nullptr;
}

Resource* Get(uint32_t typeId, const std::string& name)
{
    bool found;
    return GetInternal(typeId, name, found);
}

std::vector<Resource*> ResourcesByType(uint32_t typeId)
{
    std::vector<Resource*> ret;

    if (resources.size() > typeId)
    {
        for (auto it = resources[typeId].begin(); it != resources[typeId].end(); ++it)
        {
            if (it->second)
                ret.push_back(it->second);
        }
    }

    return ret;
}

bool Store(Resource* resource)
{
    if (!resource || resource->Name().empty())
        return false;

    if (resource->TypeId() >= resources.size())
        resources.resize(resource->TypeId() + 1);

    auto& resMap = resources[resource->TypeId()];
    resMap[resource->Name()] = resource;

    return true;
}

bool Free(Resource* resource)
{
    if (!resource || resource->TypeId() >= resources.size())
        return false;

    auto& resMap = resources[resource->TypeId()];
    auto it = resMap.find(resource->Name());
    if (it != resMap.end())
    {
        resMap.erase(it);
        return true;
    }
    else
        return false;
}

bool Free(uint32_t typeId, const std::string& partialName)
{
    if (typeId >= resources.size())
        return false;

    auto& resMap = resources[typeId];
    bool unloaded = false;

    for (auto it = resMap.begin(); it != resMap.end();)
    {
        auto current = it++;
        Resource* resource = current->second;

        if (partialName.empty() || resource->Name().find(partialName) != std::string::npos)
        {
            resMap.erase(current);
            unloaded = true;
        }
    }

    return unloaded;
}

void Uninit()
{
    resources.clear();
}

AutoPtr<Stream> Open(const std::string& nameIn)
{
    std::string name = SanitateFileName(nameIn);
    AutoPtr<Stream> ret;

    if (name.empty())
        return ret; // Nothing to search or open

    for (size_t i = 0; i < searchDirs.size(); ++i)
    {
        if (FS::FileExists(searchDirs[i] + name))
        {
            // Construct the file first with full path, then rename it to not contain the resource path,
            // so that the file's name can be used in further Open() calls
            ret = new File(searchDirs[i] + name);
            ret->SetName(name);
            break;
        }
    }

    // Fallback using absolute path
    if (!ret)
        ret = new File(name);

    if (!ret->IsReadable())
    {
        LOGERROR("Could not open file " + name);
        ret.Reset();
    }

    return ret;
}

bool Exists(const std::string& nameIn)
{
    std::string name = SanitateFileName(nameIn);

    for (size_t i = 0; i < searchDirs.size(); ++i)
    {
        if (FS::FileExists(searchDirs[i] + name))
            return true;
    }

    // Fallback using absolute path
    return FS::FileExists(name);
}

uint32_t LastModifiedTime(const std::string& nameIn)
{
    std::string name = SanitateFileName(nameIn);

    for (size_t i = 0; i < searchDirs.size(); ++i)
    {
        if (FS::FileExists(searchDirs[i] + name))
            return FS::LastModifiedTime(searchDirs[i] + name);
    }

    // Fallback using absolute path
    return FS::LastModifiedTime(name);
}

std::string SanitateFileName(const std::string& nameIn)
{
    // Sanitate unsupported constructs from the resource name
    std::string name = FS::NormalizePath(nameIn);
    ReplaceInPlace(name, "../", "");
    ReplaceInPlace(name, "./", "");

    // If the path refers to one of the resource directories, normalize the resource name
    if (searchDirs.size())
    {
        const std::string& exePath = FS::ExecutableDir();
        std::string namePath = FS::Path(name);

        for (uint32_t i = 0; i < searchDirs.size(); ++i)
        {
            std::string relativeResourcePath = searchDirs[i];
            if (StartsWith(relativeResourcePath, exePath))
                relativeResourcePath = relativeResourcePath.substr(exePath.length());

            if (StartsWith(namePath, searchDirs[i]))
                namePath = namePath.substr(searchDirs[i].length());
            else if (StartsWith(namePath, relativeResourcePath))
                namePath = namePath.substr(relativeResourcePath.length());
        }

        name = namePath + FS::FileNameAndExtension(name);
    }

    return Trim(name);
}
 
std::string SanitateDirName(const std::string& nameIn)
{
    // Convert path to absolute
    std::string fixedPath = FS::AddTrailingSlash(nameIn);
    if (!FS::IsAbsolutePath(fixedPath))
        fixedPath = FS::CurrentDir() + fixedPath;

    // Sanitate away /./ construct
    ReplaceInPlace(fixedPath, "/./", "/");

    return Trim(fixedPath);
}

}