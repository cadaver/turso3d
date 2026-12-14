// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <string>

static const int SHADOWS_OFF = 0;
static const int SHADOWS_LOW = 1;
static const int SHADOWS_HIGH = 2;

/// Editor preferences, stored in a JSON file.
struct EditorSettings
{
    EditorSettings();

    /// Load from a JSON file. Values missing from the file keep their defaults. Return false if the file could not be read.
    bool Load(const std::string& fileName);
    /// Save to a JSON file. Return true on success.
    bool Save(const std::string& fileName) const;

    /// Return whether the settings differ from another set.
    bool operator != (const EditorSettings& rhs) const;

    /// Render shadows in the viewport. 0 = off, 1 = low quality, 2 = high quality.
    int shadows;
    /// Use occlusion culling in the viewport.
    bool occlusion;
    /// Size of one directional light shadow cascade in pixels. The cascade texture contains two side by side.
    int cascadeSize;
    /// Size of the shadow atlas texture for point and spot lights in pixels.
    int atlasSize;
    /// Speed of flying with the editor camera in units per second.
    float moveSpeed;

    /// Smallest selectable shadow map size.
    static const int MIN_SHADOW_MAP_SIZE = 512;
    /// Largest selectable shadow map size.
    static const int MAX_SHADOW_MAP_SIZE = 4096;
    /// Name of the settings file, which is read from and written to the current directory.
    static const char* FILE_NAME;
};
