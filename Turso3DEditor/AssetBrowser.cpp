// For conditions of distribution and use, see copyright notice in License.txt

#include "AssetBrowser.h"
#include "AssetUtils.h"
#include "Audio/AudioFile.h"
#include "Input/Input.h"
#include "IO/FS.h"
#include "IO/StringUtils.h"
#include "Render/Animation.h"
#include "Render/GLTFFile.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Resource/Cache.h"
#include "UI/UI.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstring>

static const float TILE_SIZE = 80.0f;
static const float TILE_PADDING = 4.0f;

static const char* TypeLabel(uint32_t typeId)
{
    switch (typeId)
    {
    case 0: return "Folder";
    case TYPEID_TEXTURE: return "Texture";
    case TYPEID_MODEL: return "Model";
    case TYPEID_MATERIAL: return "Material";
    case TYPEID_ANIMATION: return "Anim";
    case TYPEID_GLTFFILE: return "GLTF";
    case TYPEID_AUDIOFILE: return "Audio";
    case TYPEID_SHADER: return "Shader";
    case TYPEID_NODE: return "Node";
    case TYPEID_SCENE: return "Scene";
    default: return "";
    }
}

static ImU32 TypeColor(uint32_t typeId)
{
    switch (typeId)
    {
    case 0: return IM_COL32(150, 125, 60, 255);
    case TYPEID_ANIMATION: return IM_COL32(90, 70, 130, 255);
    case TYPEID_GLTFFILE: return IM_COL32(50, 105, 70, 255);
    case TYPEID_AUDIOFILE: return IM_COL32(130, 70, 60, 255);
    case TYPEID_NODE: return IM_COL32(70, 130, 150, 255);
    case TYPEID_SCENE: return IM_COL32(50, 90, 140, 255);
    default: return IM_COL32(70, 70, 75, 255);
    }
}

/// Open a directory in the operating system's file manager.
static void ShowInFileManager(const std::string& dir)
{
    static const char* hexDigits = "0123456789ABCDEF";

    std::string url = StartsWith(dir, "/") ? "file://" : "file:///";
    for (char c : dir)
    {
        if (isalnum((unsigned char)c) || strchr("/:-_.~", c))
            url += c;
        else
        {
            url += '%';
            url += hexDigits[(unsigned char)c >> 4];
            url += hexDigits[(unsigned char)c & 15];
        }
    }

    SDL_OpenURL(url.c_str());
}

/// Return the part of a resource name that is inside a GLTF file.
static std::string NameInContainer(const std::string& name)
{
    size_t pos = name.find('#');
    return pos != std::string::npos ? name.substr(pos + 1) : FS::FileNameAndExtension(name);
}

AssetBrowser::AssetBrowser() :
    action(ASSET_NONE),
    refresh(false),
    hadFocus(false),
    textureLoaded(false),
    recursive(false)
{
    filter[0] = 0;
}

void AssetBrowser::Init()
{
    preview.Init();

    for (const std::string& dir : Cache::SearchDirs())
    {
        bool inside = false;
        for (const std::string& otherDir : Cache::SearchDirs())
            inside |= dir != otherDir && StartsWith(dir, otherDir);
        if (!inside)
            rootDirs.push_back(dir);
    }

    if (!rootDirs.empty())
        currentDir = rootDirs[0];
    audio.SetPositional(false);
    refresh = true;
}

void AssetBrowser::Close()
{
    // Release also the audio file
    audio.Play(nullptr);
    preview.Close();
}

void AssetBrowser::Refresh()
{
    // Allow files that were previously missing to be loaded
    Cache::ClearFailed();
    preview.Clear();
    refresh = true;
}

AssetAction AssetBrowser::Draw(bool hasSelection)
{
    action = ASSET_NONE;
    textureLoaded = false;

    DrawPath();

    // Files may have been changed in another program
    if (Input::HasFocus() && !hadFocus)
        refresh = true;
    hadFocus = Input::HasFocus();

    // Search also the subdirectories when filtering
    if (refresh || recursive != (filter[0] != 0))
    {
        refresh = false;
        recursive = filter[0] != 0;
        CollectItems();
    }

    std::string lowerFilter = ToLower(filter);
    filtered.clear();
    for (size_t i = 0; i < items.size(); ++i)
    {
        if (lowerFilter.empty() || ToLower(items[i].label).find(lowerFilter) != std::string::npos)
            filtered.push_back(i);
    }

    if (ImGui::BeginChild("Assets"))
    {
        float tileWidth = TILE_SIZE + 2.0f * TILE_PADDING;
        float tileHeight = tileWidth + ImGui::GetTextLineHeight();
        int columns = Max((int)(ImGui::GetContentRegionAvail().x / tileWidth), 1);
        // Opening a directory changes the items
        size_t numItems = filtered.size();
        const Item* opened = nullptr;

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
        ImGuiListClipper clipper;
        clipper.Begin(((int)numItems + columns - 1) / columns, tileHeight);
        while (clipper.Step())
        {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
            {
                for (int i = row * columns; i < (row + 1) * columns && i < (int)numItems; ++i)
                {
                    if (i % columns)
                        ImGui::SameLine();

                    const Item& item = items[filtered[i]];
                    ImGui::PushID((int)filtered[i]);
                    DrawItem(item, TILE_SIZE, hasSelection);
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        opened = &item;
                    ImGui::PopID();
                }
            }
        }
        ImGui::PopStyleVar();

        if (items.empty())
            ImGui::TextDisabled("No assets");

        if (opened)
            Open(*opened);
    }
    ImGui::EndChild();

    return action;
}

void AssetBrowser::DrawPath()
{
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputTextWithHint("##assetFilter", "Filter", filter, sizeof filter);
    ImGui::SameLine();
    if (ImGui::Button("Refresh"))
        Refresh();

    std::string newDir;

    for (size_t i = 0; i < rootDirs.size(); ++i)
    {
        const std::string& root = rootDirs[i];
        ImGui::PushID((int)i);
        ImGui::SameLine();

        // The directory name is enough to tell the roots apart
        if (ImGui::Button(FS::FileNameAndExtension(FS::RemoveTrailingSlash(root)).c_str()))
            newDir = root;
        ImGui::SetItemTooltip("%s", root.c_str());

        if (StartsWith(currentDir, root))
        {
            for (size_t start = root.length(); start < currentDir.length();)
            {
                size_t end = currentDir.find('/', start);
                ImGui::SameLine(0.0f, 0.0f);
                ImGui::TextUnformatted("/");
                ImGui::SameLine(0.0f, 0.0f);
                ImGui::PushID((int)start);
                if (ImGui::Button(currentDir.substr(start, end - start).c_str()))
                    newDir = currentDir.substr(0, end + 1);
                ImGui::PopID();
                start = end + 1;
            }

            if (!currentContainer.empty())
            {
                ImGui::SameLine(0.0f, 0.0f);
                ImGui::TextUnformatted("/");
                ImGui::SameLine(0.0f, 0.0f);
                ImGui::TextUnformatted(FS::FileNameAndExtension(currentContainer).c_str());
            }
        }

        ImGui::PopID();
    }

    if (!newDir.empty())
    {
        currentDir = newDir;
        currentContainer.clear();
        filter[0] = 0;
        refresh = true;
    }
}

void AssetBrowser::DrawItem(const Item& item, float size, bool hasSelection)
{
    uint32_t typeId = item.asset.typeId;
    ImVec2 position = ImGui::GetCursorScreenPos();
    ImVec2 tileSize(size + 2.0f * TILE_PADDING, size + 2.0f * TILE_PADDING + ImGui::GetTextLineHeight());

    ImGui::InvisibleButton("##asset", tileSize, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right))
        selected = item.asset.name;

    ImDrawList* list = ImGui::GetWindowDrawList();
    if (selected == item.asset.name || ImGui::IsItemHovered())
        list->AddRectFilled(position, ImVec2(position.x + tileSize.x, position.y + tileSize.y), ImGui::GetColorU32(selected == item.asset.name ? ImGuiCol_Header : ImGuiCol_FrameBgHovered));

    DrawImage(item, ImVec2(position.x + TILE_PADDING, position.y + TILE_PADDING), size);

    ImVec2 textPosition(position.x + TILE_PADDING, position.y + size + TILE_PADDING);
    ImVec4 textClip(textPosition.x, textPosition.y, textPosition.x + size, textPosition.y + ImGui::GetTextLineHeight());
    list->AddText(nullptr, 0.0f, textPosition, ImGui::GetColorU32(ImGuiCol_Text), item.label.c_str(), nullptr, 0.0f, &textClip);

    if (typeId)
        DragAsset(item.asset);

    if (!ImGui::GetDragDropPayload())
        ImGui::SetItemTooltip("%s\n%s", item.label.c_str(), TypeLabel(typeId));

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 4.0f));
    if (ImGui::BeginPopupContextItem())
    {
        auto choice = [this, &item](const char* label, AssetAction newAction, bool enabled = true)
        {
            if (ImGui::MenuItem(label, nullptr, false, enabled))
            {
                action = newAction;
                chosen = item.asset;
            }
        };

        if (typeId == TYPEID_SCENE)
            choice("Open scene", ASSET_OPEN);
        if (typeId == TYPEID_MODEL || typeId == TYPEID_GLTFFILE)
            choice("Add to scene", ASSET_ADD);
        if (typeId == TYPEID_MATERIAL)
            choice("Assign to selected node", ASSET_ASSIGN, hasSelection);
        if (typeId == TYPEID_AUDIOFILE && ImGui::MenuItem(audio.IsPlaying() && audio.File() && audio.File()->Name() == item.asset.name ? "Stop" : "Play"))
            TogglePlay(item.asset.name);
        if (typeId && ImGui::MenuItem("Copy name"))
            ImGui::SetClipboardText(item.asset.name.c_str());
        if (!item.fullPath.empty() && ImGui::MenuItem("Show in file manager"))
            ShowInFileManager(typeId ? FS::Path(item.fullPath) : item.fullPath);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void AssetBrowser::DrawImage(const Item& item, const ImVec2& position, float size)
{
    ImDrawList* list = ImGui::GetWindowDrawList();
    ImVec2 end(position.x + size, position.y + size);

    if (item.asset.typeId == TYPEID_TEXTURE)
    {
        // Load only one at a time to not stop for long when opening a directory
        Texture* texture = Cache::Get<Texture>(item.asset.name);
        if (!texture && !textureLoaded)
        {
            texture = Cache::Load<Texture>(item.asset.name);
            textureLoaded = true;
        }
        if (texture && texture->TexType() == TEX_2D && texture->Width() > 0 && texture->Height() > 0)
        {
            float scale = size / (float)Max(texture->Width(), texture->Height());
            ImVec2 imageSize(texture->Width() * scale, texture->Height() * scale);
            ImVec2 imagePosition(position.x + (size - imageSize.x) * 0.5f, position.y + (size - imageSize.y) * 0.5f);
            list->AddRectFilled(position, end, IM_COL32(40, 40, 45, 255));
            list->AddImage(ToTextureID(texture), imagePosition, ImVec2(imagePosition.x + imageSize.x, imagePosition.y + imageSize.y));
            return;
        }
    }
    else if (AssetPreview::IsSupported(item.asset))
    {
        Texture* texture = preview.Image(item.asset);
        if (texture)
        {
            // Rendered textures have bottom-left origin
            list->AddImage(ToTextureID(texture), position, end, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
            return;
        }
    }

    const char* label = TypeLabel(item.asset.typeId);
    if (item.asset.typeId == TYPEID_AUDIOFILE && audio.IsPlaying() && audio.File() && audio.File()->Name() == item.asset.name)
        label = "Playing";

    list->AddRectFilled(position, end, TypeColor(item.asset.typeId), 4.0f);
    ImVec2 textSize = ImGui::CalcTextSize(label);
    list->AddText(ImVec2(position.x + (size - textSize.x) * 0.5f, position.y + (size - textSize.y) * 0.5f), IM_COL32(255, 255, 255, 255), label);
}

void AssetBrowser::CollectItems()
{
    items.clear();

    if (!currentContainer.empty())
    {
        GLTFFile* gltf = Cache::Load<GLTFFile>(currentContainer);
        if (gltf)
        {
            auto addItem = [this](Resource* resource)
            {
                if (resource)
                    items.push_back(Item{ ResourceRef(resource->TypeId(), resource->Name()), NameInContainer(resource->Name()), std::string() });
            };

            for (Model* model : gltf->Models())
                addItem(model);
            for (Material* material : gltf->Materials())
                addItem(material);
            for (Texture* texture : gltf->Textures())
                addItem(texture);
            for (Animation* animation : gltf->Animations())
                addItem(animation);
        }
        return;
    }

    if (currentDir.empty())
        return;

    if (!recursive)
    {
        std::vector<std::string> dirs;
        FS::ScanDir(dirs, currentDir, "*", SCAN_DIRS);
        for (const std::string& dir : dirs)
        {
            if (dir != "." && dir != "..")
                items.push_back(Item{ ResourceRef(0u, currentDir + dir + "/"), dir, currentDir + dir + "/" });
        }
    }

    for (const std::string& file : FindAssetFiles(currentDir, 0, recursive))
    {
        uint32_t typeId = AssetTypeFromFile(file);
        items.push_back(Item{ ResourceRef(typeId, typeId == TYPEID_SCENE ? file : ResourceNameFromPath(file)), FS::FileNameAndExtension(file), file });
    }

    std::sort(items.begin(), items.end(), [](const Item& lhs, const Item& rhs)
    {
        if ((lhs.asset.typeId == 0) != (rhs.asset.typeId == 0))
            return lhs.asset.typeId == 0;
        std::string lhsLower = ToLower(lhs.label);
        std::string rhsLower = ToLower(rhs.label);
        return lhsLower != rhsLower ? lhsLower < rhsLower : lhs.fullPath < rhs.fullPath;
    });
}

void AssetBrowser::Open(const Item& item)
{
    switch (item.asset.typeId)
    {
    case 0:
        currentDir = item.fullPath;
        refresh = true;
        break;

    case TYPEID_GLTFFILE:
        // When found by filtering, go to the directory that the file is in
        currentDir = FS::Path(item.fullPath);
        currentContainer = item.asset.name;
        filter[0] = 0;
        refresh = true;
        break;

    case TYPEID_NODE:
    case TYPEID_MODEL:
        action = ASSET_ADD;
        chosen = item.asset;
        break;

    case TYPEID_SCENE:
        action = ASSET_OPEN;
        chosen = item.asset;
        break;

    case TYPEID_AUDIOFILE:
        TogglePlay(item.asset.name);
        break;

    default:
        break;
    }
}

void AssetBrowser::TogglePlay(const std::string& name)
{
    bool wasPlaying = audio.IsPlaying() && audio.File() && audio.File()->Name() == name;
    audio.Stop();
    if (!wasPlaying)
        audio.Play(Cache::Load<AudioFile>(name));
}
