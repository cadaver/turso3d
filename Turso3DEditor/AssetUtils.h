// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Resource/ResourceRef.h"

#include <cstdint>
#include <string>
#include <vector>

class Node;

/// Asset that was dropped with the mouse to a place in the scene.
struct AssetDrop
{
    AssetDrop() :
        nodeId(0)
    {
    }

    /// Dropped asset. Type id is 0 if nothing was dropped. For scenes the name is the full path.
    ResourceRef asset;
    /// Node it was dropped on, or 0 if none.
    uint32_t nodeId;
};

/// Return the asset type from the file extension, and in case of JSON files from the contents. TYPEID_SCENE means a scene file. Return 0 if not usable as an asset.
uint32_t AssetTypeFromFile(const std::string& fullPath);
/// Return whether resources of the type can be loaded from files.
bool HasAssetFiles(uint32_t typeId);
/// Return full paths of files in a directory that contain a type of asset, or all assets if the type is 0.
std::vector<std::string> FindAssetFiles(const std::string& dir, uint32_t typeId, bool recursive);
/// Return the resource name for a file, which is relative to the innermost search directory that the cache would load the same file from.
std::string ResourceNameFromPath(const std::string& fullPath);

/// Make the last UI item draggable as an asset.
void DragAsset(const ResourceRef& asset);
/// Return the asset that is being dragged, or a reference with type id 0 if none.
ResourceRef DraggedAsset();
/// Receive a dragged asset on the last UI item. The type must have been checked to be suitable by using DraggedAsset(). Return true if was dropped.
bool AcceptAssetDrop();
