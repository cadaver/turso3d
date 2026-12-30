// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/AutoPtr.h"
#include "../Base/RefPtr.h"
#include "../IO/Stream.h"

class Resource;

/// Resource cache subsystem. Add search dir(s) before loading resources. File and resource querying and loading is threadsafe, freeing resources or search dir operations are not.
namespace Cache
{

/// Add a directory to search resources from. Relative paths are converted to absolute using the current directory. Earlier added directories are searched first; addFirst puts the new directory at the front.
bool AddSearchDir(const std::string& pathName, bool addFirst = false);
/// Remove added resource search directory.
void RemoveSearchDir(const std::string& pathName);
/// Load or return a previously loaded resource. Return null if the file is not found. A resource that fails to load is stored as a null and returned on subsequent load attempts.
Resource* Load(uint32_t typeId, const std::string& name);
/// Return a previously loaded resource, or null if not loaded yet.
Resource* Get(uint32_t typeId, const std::string& name);
/// Store a manually created resource for serialization. It must be named.
bool Store(Resource* resource);
/// Remove a resource from the cache. It is destroyed once no other references exist. For any GPU-related resources, safe to call from the main thread only.
bool Free(Resource* resource);
/// Remove all resources of a type whose name contains the partial name. Empty partial name removes all resources of the type. For any GPU-related resources, safe to call from the main thread only.
bool Free(uint32_t typeId, const std::string& partialName = std::string());
/// Clear load failures (stored nulls) so that loads can be attempted again, e.g. in an editor.
void ClearFailed();
/// Remove all resources from the cache.
void Uninit();
/// Open a file stream from the search dirs without loading a resource. Falls back to opening the name as a path directly.
AutoPtr<Stream> Open(const std::string& name);
/// Return whether a file exists in the search dirs, or as a path directly.
bool Exists(const std::string& name);
/// Return a file's last modified time from the search dirs, or 0 if not found.
uint32_t LastModifiedTime(const std::string& name);
const std::vector<std::string>& SearchDirs();
std::vector<Resource*> FindResources(uint32_t typeId);

/// Normalize a resource name: convert backslashes, remove "./" and "../", and make relative to a search dir if the name includes one.
std::string SanitateFileName(const std::string& name);
/// Normalize a directory name to an absolute path with trailing slash.
std::string SanitateDirName(const std::string& name);

template <class T> T* Load(const std::string& name) { return static_cast<T*>(Load(T::TypeIdStatic(), name)); }
template <class T> T* Get(const std::string& name) { return static_cast<T*>(Get(T::TypeIdStatic(), name)); }
/// Reset the pointer and remove the resource from the cache. It is destroyed if the pointer held the last other reference.
template <class T> bool Free(RefPtr<T>& resource) { Resource* ptr = resource.Get(); resource.Reset(); return Free(ptr); }
template <class T> std::vector<T*> FindResources() { std::vector<T*> ret; auto resources = FindResources(T::TypeIdStatic()); for (auto resource : resources) ret.push_back(static_cast<T*>(resource)); return ret; }

}
