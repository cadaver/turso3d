// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

/// Modal dialog for choosing a resource by name, from the resource search directories and resources already in the cache.
class ResourcePicker
{
public:
    typedef std::function<void(const std::string&)> Callback;

    ResourcePicker();

    /// Open for choosing a type of resource. The callback is called from Draw() if a resource is chosen.
    void Open(uint32_t typeId, const Callback& callback);
    /// Draw the dialog if open.
    void Draw();

    /// Return whether resources of the type can be listed.
    static bool IsSupported(uint32_t typeId);

private:
    void CollectNames(uint32_t typeId);

    bool openRequested;
    Callback callback;
    std::vector<std::string> names;
    std::vector<size_t> filtered;
    char filter[256];
};
