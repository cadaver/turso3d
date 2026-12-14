// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "App.h"
#include "AssetBrowser.h"
#include "HierarchyPanel.h"
#include "Inspector.h"
#include "ResourcePicker.h"
#include "SceneDocument.h"
#include "SceneViewport.h"
#include "ToolDialogs.h"
#include "Base/Timer.h"

#include <imgui.h>
#include <mutex>
#include <string>
#include <vector>

/// %Scene editor application. Can be used as is for scenes that contain only engine types. A game should subclass this in its own editor executable to register its types and resources.
class EditorApp : public App
{
public:
    EditorApp(const std::string& title = "Turso3D Editor");
    ~EditorApp() override;

    /// Initialize the engine and the editor. If a file name is given on the command line, it is opened.
    bool Init(const std::vector<std::string>& args) override;
    bool RunFrame() override;
    void Uninit() override;

protected:
    /// Register game-specific object types. Called after the engine types have been registered.
    virtual void RegisterTypes() {}
    /// Add resource search directories and do other resource setup. Default adds the Data directory next to the executable.
    virtual void InitResources();
    /// Customize how the game's object types are shown in the inspector. Called after the types have been registered and the resources set up.
    virtual void RegisterEditors() {}
    /// Release resources held by the subclass. Called after the scene has been destroyed, but before uninitializing the resource cache and graphics.
    virtual void UninitResources() {}
    /// Create initial content to a new scene. Default creates a directional light.
    virtual void SetupNewScene(Scene* scene);

    /// Start the game in a copy of the edited scene.
    virtual void BeginPlay(Scene* /*scene*/) {}
    /// Stop the game. Called before the copy of the scene is destroyed.
    virtual void EndPlay() {}
    /// Update the game before the scene is updated. Not called while paused. Read input only if HasGameInput() returns true. Return false to skip updating the scene, for example if the game itself is paused.
    virtual bool UpdatePlay(float /*dt*/) { return true; }
    /// Return the game's camera, or null if it has none, in which case the editor's camera is used. The aspect ratio is set by the editor.
    virtual Camera* PlayCamera() { return nullptr; }
    /// Draw the game's user interface to a rectangle given in UI coordinates. Called only when using the game's camera.
    virtual void DrawPlayUI(ImDrawList* /*list*/, const ImVec2& /*position*/, const ImVec2& /*size*/) {}

    /// Return whether the game should receive keyboard and mouse input.
    bool HasGameInput() const { return gameInput; }

    /// Operation that replaces the current scene, and needs confirmation if the scene has been modified.
    enum SceneAction
    {
        ACTION_NONE = 0,
        ACTION_NEW,
        ACTION_OPEN,
        ACTION_EXIT
    };

    /// Perform an action, asking first whether to save if the scene has been modified.
    void RequestAction(SceneAction action, const std::string& fileName = std::string());
    /// Save to the current file name, or ask for one if not set yet.
    void Save();
    /// Show a message dialog.
    void ShowMessage(const std::string& text);

    SceneDocument document;
    SceneViewport viewport;
    Inspector inspector;

private:
    enum Dialog
    {
        DIALOG_NONE = 0,
        DIALOG_SAVE_CHANGES,
        DIALOG_CONFIRM_SAVE,
        DIALOG_MESSAGE
    };

    void DrawUI(float dt);
    void DrawMenu();
    void DrawDialogs();
    void ShowDialog(Dialog newDialog);
    void DrawPlayMenu();
    void DrawToolsMenu();
    void HandleShortcuts();
    void StartPlay();
    void StopPlay();
    /// Give keyboard and mouse input to the game, or return it to the editor.
    void SetGameInput(bool enable);
    void PerformAction();
    void NewScene();
    void OpenScene(const std::string& fileName);
    void SaveTo(const std::string& fileName, bool confirmed = false);
    /// Return description of what could not be loaded from the scene file, or empty if everything was.
    std::string LoadProblems() const;
    void CreateNode();
    void InstantiateGLTF();
    void InstantiateNode();
    /// Add an asset dropped in the scene or hierarchy.
    void HandleDrop(const AssetDrop& drop, const Vector3* position, uint32_t geometryIndex);
    void AddAsset(const ResourceRef& asset, Node* parent, const Vector3* position);
    void AssignMaterial(Node* node, const std::string& materialName, uint32_t geometryIndex = M_MAX_UINT);
    void Undo();
    void Redo();
    void DeleteSelection();
    void DuplicateSelection();
    void CutSelection();
    void CopySelection();
    /// Paste nodes from the copy buffer next to the selection, or on the root level if nothing is selected.
    void PasteNodes();
    void FocusSelection();
    void UpdateTitle();

    void ShowFileDialog(bool save, bool node = false);
    void ProcessFileDialogResult();
    static void FileDialogCallback(void* userData, const char* const* fileList, int filter);

    ResourcePicker picker;
    EditorSettings settings;
    SettingsDialog settingsDialog;
    OccluderDialog occluderDialog;
    GLTFExtractDialog extractDialog;
    HierarchyPanel hierarchy;
    AssetBrowser browser;
    HiresTimer frameTimer;
    std::string title;
    std::string windowTitle;
    float hierarchyWidth;
    float inspectorWidth;
    float browserHeight;
    bool showBrowser;
    bool showRenderStats;
    bool exit;

    /// Start or stop playing at the beginning of the next frame.
    bool togglePlay;
    bool paused;
    /// Run one frame while paused.
    bool step;
    /// Show the scene with the game's camera while playing.
    bool gameView;
    bool gameInput;

    SceneAction pendingAction;
    std::string pendingFileName;
    Dialog dialog;
    bool openDialog;
    std::string message;
    /// File name waiting for confirmation to save a scene that was not fully loaded.
    std::string confirmFileName;

    // Result of a native file dialog, which may be received in another thread
    std::mutex fileDialogMutex;
    std::string fileDialogResult;
    bool fileDialogDone;
    bool fileDialogOpen;
    bool fileDialogSave;
    bool fileDialogNode;
};
