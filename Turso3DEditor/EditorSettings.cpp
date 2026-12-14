// For conditions of distribution and use, see copyright notice in License.txt

#include "EditorSettings.h"
#include "IO/File.h"
#include "IO/FS.h"
#include "Math/Math.h"
#include "Resource/JSONFile.h"

const char* EditorSettings::FILE_NAME = "EditorSettings.json";

/// Clamp a shadow map size to the allowed range and round down to a power of two.
static int ValidShadowMapSize(int size)
{
    int ret = EditorSettings::MIN_SHADOW_MAP_SIZE;
    while (ret * 2 <= size && ret * 2 <= EditorSettings::MAX_SHADOW_MAP_SIZE)
        ret *= 2;
    return ret;
}

EditorSettings::EditorSettings() :
    shadows(SHADOWS_HIGH),
    occlusion(true),
    cascadeSize(1024),
    atlasSize(2048),
    moveSpeed(10.0f)
{
}

bool EditorSettings::Load(const std::string& fileName)
{
    if (!FS::FileExists(fileName))
        return false;

    File file(fileName);
    JSONFile json;
    if (!file.IsOpen() || !json.Load(file))
        return false;

    const JSONValue& root = json.Root();
    if (root["shadows"].IsNumber())
        shadows = (int)root["shadows"].GetNumber();
    if (root["occlusion"].IsBool())
        occlusion = root["occlusion"].GetBool();
    if (root["cascadeSize"].IsNumber())
        cascadeSize = ValidShadowMapSize((int)root["cascadeSize"].GetNumber());
    if (root["atlasSize"].IsNumber())
        atlasSize = ValidShadowMapSize((int)root["atlasSize"].GetNumber());
    if (root["moveSpeed"].IsNumber())
        moveSpeed = Clamp((float)root["moveSpeed"].GetNumber(), 0.1f, 1000.0f);

    return true;
}

bool EditorSettings::Save(const std::string& fileName) const
{
    JSONFile json;
    JSONValue& root = json.Root();
    root["shadows"] = shadows;
    root["occlusion"] = occlusion;
    root["cascadeSize"] = cascadeSize;
    root["atlasSize"] = atlasSize;
    root["moveSpeed"] = (double)moveSpeed;

    File file(fileName, FILE_WRITE);
    return file.IsOpen() && json.Save(file);
}

bool EditorSettings::operator != (const EditorSettings& rhs) const
{
    return shadows != rhs.shadows || occlusion != rhs.occlusion || cascadeSize != rhs.cascadeSize || atlasSize != rhs.atlasSize || moveSpeed != rhs.moveSpeed;
}
