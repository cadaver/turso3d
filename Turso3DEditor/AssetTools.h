// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <string>
#include <vector>

class GLTFFile;

/// Which resources to save from a GLTF file.
struct GLTFExtractOptions
{
    GLTFExtractOptions() :
        models(true),
        materials(true),
        textures(true),
        animations(true),
        overwrite(false)
    {
    }

    bool models;
    bool materials;
    bool textures;
    bool animations;
    /// Replace existing files. Otherwise they are kept, and saved materials refer to them.
    bool overwrite;
};

/// Result of saving resources from a GLTF file.
struct GLTFExtractResult
{
    GLTFExtractResult() :
        numSaved(0),
        numSkipped(0)
    {
    }

    /// Number of files written.
    size_t numSaved;
    /// Number of existing files that were kept.
    size_t numSkipped;
    /// Descriptions of resources that could not be saved.
    std::vector<std::string> errors;
};

/// Return the full path of the file that a resource is loaded from, or empty if not found. For a resource inside a GLTF file, return the path of the GLTF file.
std::string ResourceFilePath(const std::string& resourceName);
/// Replace characters that are not suitable in a file name.
std::string SafeFileName(const std::string& name);
/// Return the full path for saving a model derived from another model: in the same directory as the model's file, with a suffix added to the name. Return empty if the model's file is not found.
std::string DerivedModelPath(const std::string& modelName, const std::string& suffix);
/// Return the default directory for saving resources from a GLTF file: a directory next to it, named after it.
std::string DefaultExtractDir(const std::string& gltfName);
/// Save resources from a GLTF file to separate files in a directory: models as .mdl, materials as .json, textures in their original encoded format and animations as .ani. Saved materials refer to the saved textures.
GLTFExtractResult ExtractGLTF(GLTFFile* gltf, const std::string& destDir, const GLTFExtractOptions& options);
