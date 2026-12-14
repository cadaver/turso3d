// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "EditorSettings.h"
#include "Base/RefPtr.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

class Model;
class Node;
class SceneDocument;
class StaticModel;

/// Function for showing the result of an operation to the user.
typedef std::function<void(const std::string&)> MessageFunction;

/// Modal dialog for generating a simplified occluder model from a static model. The occluder model is saved next to the model's file, and assigned to the static model.
class OccluderDialog
{
public:
    OccluderDialog(SceneDocument& document);

    /// Open for a node's static model. Return false if the node is not suitable.
    bool Open(Node* node);
    /// Draw the dialog if open.
    void Draw(const MessageFunction& showMessage);

    /// Return whether the node has a static model with a model file that an occluder model can be generated from.
    static bool IsSuitable(Node* node);

private:
    /// Return the static model the dialog was opened for, or null if it no longer exists or has another model.
    StaticModel* Target() const;
    /// Generate with the current settings. Return null on failure.
    RefPtr<Model> Generate(StaticModel* staticModel) const;
    /// Generate, save and assign. Return false on failure, in which case the result text tells why.
    bool Create(StaticModel* staticModel, const MessageFunction& showMessage);

    SceneDocument& document;
    bool openRequested;
    uint32_t nodeId;
    std::string modelName;
    /// Full path to save the occluder model to.
    std::string outputPath;
    std::vector<std::string> geometryNames;
    int sourceTriangles;
    int targetTriangles;
    float relativeError;
    uint64_t geometryMask;
    unsigned options;
    /// Outcome of the last test.
    std::string result;
};

/// Modal dialog for editing the editor settings. Changes take effect immediately, and are reverted if cancelled.
class SettingsDialog
{
public:
    /// Outcome of drawing the dialog.
    enum Result
    {
        /// Nothing happened.
        NONE = 0,
        /// The settings were changed or reverted, and should be applied.
        CHANGED,
        /// The dialog was closed with OK. The settings should be saved.
        ACCEPTED
    };

    SettingsDialog();

    /// Open for editing settings.
    void Open(const EditorSettings& settings);
    /// Draw the dialog if open, modifying the settings.
    Result Draw(EditorSettings& settings);

private:
    bool openRequested;
    /// Settings when opened, restored on cancel.
    EditorSettings original;
};

/// Modal dialog for saving the resources inside a GLTF file as separate files.
class GLTFExtractDialog
{
public:
    GLTFExtractDialog();

    /// Open for a GLTF resource.
    void Open(const std::string& gltfName);
    /// Draw the dialog if open.
    void Draw(const MessageFunction& showMessage);

private:
    bool openRequested;
    std::string gltfName;
    char destDir[1024];
    bool models;
    bool materials;
    bool textures;
    bool animations;
    bool overwrite;
};
