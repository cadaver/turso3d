// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "AssetPreview.h"
#include "Audio/AudioSource.h"
#include "Resource/ResourceRef.h"

#include <imgui.h>
#include <string>
#include <vector>

/// What to do with the asset that was chosen in the browser.
enum AssetAction
{
    ASSET_NONE = 0,
    /// Create a node from a model or GLTF file.
    ASSET_ADD,
    /// Assign material to the selected node.
    ASSET_ASSIGN,
    /// Open a scene.
    ASSET_OPEN
};

/// Panel for browsing the resource search directories and contents of GLTF files. Assets can be dragged from it to the other panels.
class AssetBrowser
{
public:
    AssetBrowser();

    /// Create graphics resources. Call after graphics and the resource search directories have been initialized.
    void Init();
    /// Release resources. Must be called before uninitializing the resource cache and graphics.
    void Close();
    /// Draw contents to the current window, and handle input. Return an action to be performed on the chosen asset.
    AssetAction Draw(bool hasSelection);
    /// Render preview images. Must be called outside rendering the actual scene.
    void Render() { preview.Render(); }
    /// Read the current directory again and update the preview images.
    void Refresh();

    /// Return the asset that an action was requested for. For scenes the name is the full path.
    const ResourceRef& ChosenAsset() const { return chosen; }

private:
    struct Item
    {
        /// Type id is 0 for a directory. For scenes and directories the name is the full path.
        ResourceRef asset;
        std::string label;
        /// File that contains the asset. Empty if inside a GLTF file.
        std::string fullPath;
    };

    void DrawPath();
    void DrawItem(const Item& item, float size, bool hasSelection);
    void DrawImage(const Item& item, const ImVec2& position, float size);
    void CollectItems();
    void Open(const Item& item);
    void TogglePlay(const std::string& name);

    AssetPreview preview;
    AudioSource audio;
    /// Search directories that are not inside another.
    std::vector<std::string> rootDirs;
    std::string currentDir;
    /// Resource name of the GLTF file being shown instead of the directory, or empty if none.
    std::string currentContainer;
    std::vector<Item> items;
    std::vector<size_t> filtered;
    std::string selected;
    ResourceRef chosen;
    AssetAction action;
    bool refresh;
    bool hadFocus;
    /// Whether a texture has been loaded on this frame.
    bool textureLoaded;
    /// Whether the items include those in subdirectories.
    bool recursive;
    char filter[256];
};
