// For conditions of distribution and use, see copyright notice in License.txt

#include "AssetUtils.h"
#include "ResourcePicker.h"
#include "IO/StringUtils.h"
#include "Resource/Cache.h"
#include "Resource/Resource.h"

#include <imgui.h>
#include <set>

ResourcePicker::ResourcePicker() :
    openRequested(false)
{
    filter[0] = 0;
}

void ResourcePicker::Open(uint32_t typeId, const Callback& callback_)
{
    // Allow files that were previously missing to be loaded
    Cache::ClearFailed();

    callback = callback_;
    openRequested = true;
    filter[0] = 0;
    CollectNames(typeId);
}

void ResourcePicker::Draw()
{
    static const char* popupName = "Choose resource";

    if (openRequested)
    {
        ImGui::OpenPopup(popupName);
        openRequested = false;
    }

    ImGui::SetNextWindowSize(ImVec2(500.0f, 500.0f), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    bool open = true;
    if (!ImGui::BeginPopupModal(popupName, &open))
        return;

    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##filter", "Filter", filter, sizeof filter);

    std::string lowerFilter = ToLower(filter);
    filtered.clear();
    for (size_t i = 0; i < names.size(); ++i)
    {
        if (lowerFilter.empty() || ToLower(names[i]).find(lowerFilter) != std::string::npos)
            filtered.push_back(i);
    }

    const std::string* chosen = nullptr;

    if (ImGui::BeginChild("Names", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders))
    {
        ImGuiListClipper clipper;
        clipper.Begin((int)filtered.size());
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                ImGui::PushID(i);
                if (ImGui::Selectable(names[filtered[i]].c_str()))
                    chosen = &names[filtered[i]];
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();

    if (chosen)
    {
        callback(*chosen);
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

bool ResourcePicker::IsSupported(uint32_t typeId)
{
    return HasAssetFiles(typeId);
}

void ResourcePicker::CollectNames(uint32_t typeId)
{
    // Use a set to remove duplicates when search directories are inside each other
    std::set<std::string> uniqueNames;

    // Include loaded resources, which may exist only inside a container such as a GLTF file
    for (Resource* resource : Cache::ResourcesByType(typeId))
    {
        if (!resource->Name().empty())
            uniqueNames.insert(resource->Name());
    }

    for (const std::string& dir : Cache::SearchDirs())
    {
        for (const std::string& file : FindAssetFiles(dir, typeId, true))
            uniqueNames.insert(ResourceNameFromPath(file));
    }

    names.assign(uniqueNames.begin(), uniqueNames.end());
}
