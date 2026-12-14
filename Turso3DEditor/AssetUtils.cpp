// For conditions of distribution and use, see copyright notice in License.txt

#include "AssetUtils.h"
#include "Base/Object.h"
#include "IO/File.h"
#include "IO/FS.h"
#include "IO/StringUtils.h"
#include "Resource/Cache.h"

#include <imgui.h>

#include <algorithm>

static const char* ASSET_PAYLOAD = "Asset";
static const size_t READ_SIZE = 4096;

struct AssetExtension
{
    const char* extension;
    uint32_t typeId;
};

static const AssetExtension assetExtensions[] =
{
    { ".dds", TYPEID_TEXTURE },
    { ".png", TYPEID_TEXTURE },
    { ".jpg", TYPEID_TEXTURE },
    { ".tga", TYPEID_TEXTURE },
    { ".bmp", TYPEID_TEXTURE },
    { ".mdl", TYPEID_MODEL },
    { ".json", TYPEID_MATERIAL },
    { ".ani", TYPEID_ANIMATION },
    { ".glb", TYPEID_GLTFFILE },
    { ".gltf", TYPEID_GLTFFILE },
    { ".wav", TYPEID_AUDIOFILE },
    { ".ogg", TYPEID_AUDIOFILE },
    { ".glsl", TYPEID_SHADER }
};

/// Find out what a JSON file contains from the key names on the topmost level. Read only as much as is necessary, as scenes can be large.
static uint32_t JSONAssetType(const std::string& fullPath)
{
    File file(fullPath);
    if (!file.IsOpen())
        return 0;

    std::vector<char> buffer(READ_SIZE);
    std::string text;
    int depth = 0;
    bool inString = false;
    bool escape = false;

    for (;;)
    {
        size_t size = file.Read(buffer.data(), buffer.size());
        if (!size)
            return 0;

        for (size_t i = 0; i < size; ++i)
        {
            char c = buffer[i];

            if (inString)
            {
                if (escape)
                    escape = false;
                else if (c == '\\')
                    escape = true;
                else if (c == '"')
                    inString = false;
                else if (depth == 1)
                    text += c;
            }
            else if (c == '"')
            {
                inString = true;
                text.clear();
            }
            else if (c == '{' || c == '[')
                ++depth;
            else if (c == '}' || c == ']')
                --depth;
            else if (c == ':' && depth == 1)
            {
                if (text == "passes")
                    return TYPEID_MATERIAL;
                if (text == "data" || "nodes" || text == "octree" || text == "lightEnvironment")
                    return TYPEID_SCENE;
                if (text == "components" || text == "children")
                    return TYPEID_NODE;
            }
        }
    }
}

uint32_t AssetTypeFromFile(const std::string& fullPath)
{
    std::string extension = FS::Extension(fullPath, true);
    if (extension == ".json")
        return JSONAssetType(fullPath);

    for (const AssetExtension& entry : assetExtensions)
    {
        if (extension == entry.extension)
            return entry.typeId;
    }

    return 0;
}

bool HasAssetFiles(uint32_t typeId)
{
    for (const AssetExtension& entry : assetExtensions)
    {
        if (entry.typeId == typeId)
            return true;
    }

    return false;
}

std::vector<std::string> FindAssetFiles(const std::string& dir, uint32_t typeId, bool recursive)
{
    std::vector<std::string> files;
    std::vector<std::string> ret;
    FS::ScanDir(files, dir, "*.*", SCAN_FILES, recursive);

    for (const std::string& file : files)
    {
        // Compare the extension first to not read files needlessly
        std::string extension = FS::Extension(file, true);
        bool matches = false;
        for (const AssetExtension& entry : assetExtensions)
            matches |= extension == entry.extension && (!typeId || entry.typeId == typeId || extension == ".json");
        if (!matches)
            continue;

        uint32_t fileTypeId = AssetTypeFromFile(dir + file);
        if (fileTypeId && (!typeId || fileTypeId == typeId))
            ret.push_back(dir + file);
    }

    return ret;
}

std::string ResourceNameFromPath(const std::string& fullPath)
{
    const std::vector<std::string>& searchDirs = Cache::SearchDirs();
    std::vector<std::string> names;

    for (const std::string& dir : searchDirs)
    {
        if (StartsWith(fullPath, dir))
            names.push_back(fullPath.substr(dir.length()));
    }

    // The shortest name is from the innermost directory
    std::sort(names.begin(), names.end(), [](const std::string& lhs, const std::string& rhs) { return lhs.length() < rhs.length(); });

    for (const std::string& name : names)
    {
        // A file with the same name may exist in another directory, which is searched earlier
        auto it = std::find_if(searchDirs.begin(), searchDirs.end(), [&name](const std::string& dir) { return FS::FileExists(dir + name); });
        if (it != searchDirs.end() && *it + name == fullPath)
            return name;
    }

    return names.empty() ? fullPath : names[0];
}

void DragAsset(const ResourceRef& asset)
{
    if (ImGui::BeginDragDropSource())
    {
        std::string payload = asset.ToString();
        ImGui::SetDragDropPayload(ASSET_PAYLOAD, payload.c_str(), payload.length() + 1);
        ImGui::TextUnformatted(FS::FileNameAndExtension(asset.name).c_str());
        ImGui::EndDragDropSource();
    }
}

ResourceRef DraggedAsset()
{
    const ImGuiPayload* payload = ImGui::GetDragDropPayload();
    return payload && payload->IsDataType(ASSET_PAYLOAD) ? ResourceRef(static_cast<const char*>(payload->Data)) : ResourceRef();
}

bool AcceptAssetDrop()
{
    bool dropped = false;

    if (ImGui::BeginDragDropTarget())
    {
        dropped = ImGui::AcceptDragDropPayload(ASSET_PAYLOAD) != nullptr;
        ImGui::EndDragDropTarget();
    }

    return dropped;
}
