// For conditions of distribution and use, see copyright notice in License.txt

#include "AssetTools.h"
#include "AssetUtils.h"
#include "Gfx/Texture.h"
#include "IO/File.h"
#include "IO/FS.h"
#include "IO/Log.h"
#include "IO/VectorBuffer.h"
#include "Render/Animation.h"
#include "Render/GLTFFile.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Resource/Cache.h"
#include "IO/StringUtils.h"
#include "Resource/JSONFile.h"

#include <cstring>
#include <functional>
#include <map>
#include <set>

/// Return the part of a resource name after the GLTF file name, or the file name without extension otherwise.
static std::string SubName(const std::string& resourceName)
{
    size_t pos = resourceName.find('#');
    return pos != std::string::npos ? resourceName.substr(pos + 1) : FS::FileName(resourceName);
}

/// Write the contents of a buffer to a file. Return false on failure.
static bool WriteFile(const std::string& fileName, const void* data, size_t size)
{
    File file(fileName, FILE_WRITE);
    return file.IsOpen() && file.Write(data, size) == size;
}

std::string ResourceFilePath(const std::string& resourceName)
{
    std::string fileName = resourceName.substr(0, resourceName.find('#'));
    if (fileName.empty())
        return std::string();
    if (FS::IsAbsolutePath(fileName))
        return FS::FileExists(fileName) ? fileName : std::string();

    for (const std::string& dir : Cache::SearchDirs())
    {
        if (FS::FileExists(dir + fileName))
            return dir + fileName;
    }

    return std::string();
}

std::string SafeFileName(const std::string& name)
{
    std::string ret = name;
    for (char& c : ret)
    {
        if (c < 32 || strchr("<>:\"/\\|?*#;", c))
            c = '_';
    }

    // Trailing dots and spaces are not allowed on Windows
    while (ret.length() && (ret.back() == '.' || ret.back() == ' '))
        ret.back() = '_';

    return ret.empty() ? std::string("_") : ret;
}

std::string DerivedModelPath(const std::string& modelName, const std::string& suffix)
{
    std::string filePath = ResourceFilePath(modelName);
    if (filePath.empty())
        return filePath;

    std::string baseName = FS::FileName(filePath);
    if (modelName.find('#') != std::string::npos)
        baseName += "_" + SafeFileName(SubName(modelName));

    return FS::Path(filePath) + baseName + suffix + ".mdl";
}

std::string DefaultExtractDir(const std::string& gltfName)
{
    std::string filePath = ResourceFilePath(gltfName);
    return filePath.empty() ? std::string() : FS::Path(filePath) + FS::FileName(filePath) + "/";
}

GLTFExtractResult ExtractGLTF(GLTFFile* gltf, const std::string& destDir, const GLTFExtractOptions& options)
{
    GLTFExtractResult result;
    std::string dir = FS::AddTrailingSlash(destDir);

    if (!FS::DirExists(dir) && !FS::CreateDir(dir))
    {
        result.errors.push_back("Could not create directory " + dir);
        return result;
    }

    // Names already used in the directory, to not let resources of the same type overwrite each other
    std::set<std::string> usedNames;
    auto uniquePath = [&](const std::string& resourceName, const std::string& extension)
    {
        std::string baseName = SafeFileName(SubName(resourceName));
        std::string fileName = baseName + extension;
        for (int i = 1; usedNames.find(ToLower(fileName)) != usedNames.end(); ++i)
            fileName = baseName + "_" + std::to_string(i) + extension;
        usedNames.insert(ToLower(fileName));
        return dir + fileName;
    };

    // Write unless the file exists and should be kept. Return false on failure
    auto save = [&](const std::string& path, const std::string& description, const std::function<bool(Stream&)>& write)
    {
        if (!options.overwrite && FS::FileExists(path))
        {
            ++result.numSkipped;
            return true;
        }

        VectorBuffer buffer;
        if (!write(buffer) || !WriteFile(path, buffer.Data(), buffer.Size()))
        {
            result.errors.push_back("Could not save " + description + " to " + path);
            return false;
        }

        ++result.numSaved;
        return true;
    };

    // Textures first, so that materials can refer to the saved files
    std::map<std::string, std::string> textureNames;
    if (options.textures || options.materials)
    {
        std::vector<GLTFImageData> images;
        if (!gltf->ReadImageData(images))
            result.errors.push_back("Could not read the images of " + gltf->Name());

        const std::vector<RefPtr<Texture> >& textures = gltf->Textures();
        std::map<uint32_t, std::string> imagePaths;

        for (size_t i = 0; i < textures.size() && i < images.size(); ++i)
        {
            Texture* texture = textures[i];
            const GLTFImageData& image = images[i];
            // External image files are already separate resources
            if (!texture || image.imageIndex == M_MAX_UINT || image.data.empty())
                continue;

            // Textures with different samplers can share an image. Save it only once
            auto it = imagePaths.find(image.imageIndex);
            std::string path;
            if (it != imagePaths.end())
                path = it->second;
            else
            {
                path = uniquePath(texture->Name(), image.extension);
                if (options.textures && !save(path, texture->Name(), [&image](Stream& dest) { return dest.Write(image.data.data(), image.data.size()) == image.data.size(); }))
                    continue;
                imagePaths[image.imageIndex] = path;
            }

            if (FS::FileExists(path))
                textureNames[texture->Name()] = ResourceNameFromPath(path);
        }
    }

    if (options.models)
    {
        for (Model* model : gltf->Models())
        {
            if (model)
                save(uniquePath(model->Name(), ".mdl"), model->Name(), [model](Stream& dest) { return model->Save(dest); });
        }
    }

    if (options.materials)
    {
        for (Material* material : gltf->Materials())
        {
            if (!material)
                continue;

            save(uniquePath(material->Name(), ".json"), material->Name(), [material, &textureNames](Stream& dest)
            {
                VectorBuffer buffer;
                if (!material->Save(buffer))
                    return false;

                // Refer to the saved texture files instead of the textures inside the GLTF
                JSONFile json;
                buffer.Seek(0);
                if (!json.Load(buffer))
                    return false;

                JSONValue& textures = json.Root()["textures"];
                if (textures.IsObject())
                {
                    JSONObject units = textures.GetObject();
                    for (const auto& unit : units)
                    {
                        auto it = textureNames.find(unit.second.GetString());
                        if (it != textureNames.end())
                            textures[unit.first] = it->second;
                    }
                }

                return json.Save(dest);
            });
        }
    }

    if (options.animations)
    {
        for (Animation* animation : gltf->Animations())
        {
            if (animation)
                save(uniquePath(animation->Name(), ".ani"), animation->Name(), [animation](Stream& dest) { return animation->Save(dest); });
        }
    }

    return result;
}
