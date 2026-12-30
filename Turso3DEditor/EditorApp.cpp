// For conditions of distribution and use, see copyright notice in License.txt

#include "EditorApp.h"
#include "EditorUI.h"
#include "Turso3D.h"
#include "Audio/Audio.h"
#include "Base/Tasks.h"
#include "Gfx/Gfx.h"
#include "Input/Input.h"
#include "IO/FS.h"
#include "IO/Log.h"
#include "Render/Light.h"
#include "Render/LightEnvironment.h"
#include "Resource/Cache.h"
#include "Scene/Node.h"
#include "UI/UI.h"

#include <SDL3/SDL.h>
#include <tracy/Tracy.hpp>

static const float MIN_PANEL_WIDTH = 150.0f;
static const float MIN_PANEL_HEIGHT = 80.0f;
static const float SPLITTER_WIDTH = 6.0f;
static const size_t MAX_LISTED_RESOURCES = 10;
static const float STEP_TIME = 1.0f / 60.0f;
static const ImVec4 PLAY_MENU_COLOR(0.45f, 0.22f, 0.05f, 1.0f);

static const SDL_DialogFileFilter sceneFileFilters[] =
{
    { "JSON scene", "json" }
};

static const SDL_DialogFileFilter nodeFileFilters[] =
{
    { "JSON node", "json" }
};

/// Draw a vertical splitter that modifies the width of the panel on either side.
static void DrawSplitter(const char* id, float& width, float direction, float maxWidth)
{
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::InvisibleButton(id, ImVec2(SPLITTER_WIDTH, Max(ImGui::GetContentRegionAvail().y, 1.0f)));
    if (ImGui::IsItemActive())
        width += ImGui::GetIO().MouseDelta.x * direction;
    if (ImGui::IsItemActive() || ImGui::IsItemHovered())
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    width = Clamp(width, MIN_PANEL_WIDTH, Max(maxWidth, MIN_PANEL_WIDTH));
    ImGui::SameLine(0.0f, 0.0f);
}

/// Draw a horizontal splitter that modifies the height of the panel below.
static void DrawHorizontalSplitter(const char* id, float& height, float maxHeight)
{
    ImGui::InvisibleButton(id, ImVec2(Max(ImGui::GetContentRegionAvail().x, 1.0f), SPLITTER_WIDTH));
    if (ImGui::IsItemActive())
        height -= ImGui::GetIO().MouseDelta.y;
    if (ImGui::IsItemActive() || ImGui::IsItemHovered())
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    height = Clamp(height, MIN_PANEL_HEIGHT, Max(maxHeight, MIN_PANEL_HEIGHT));
}

EditorApp::EditorApp(const std::string& title_) :
    viewport(document),
    inspector(document, picker),
    occluderDialog(document),
    hierarchy(document),
    title(title_),
    hierarchyWidth(320.0f),
    inspectorWidth(420.0f),
    browserHeight(240.0f),
    showBrowser(true),
    showRenderStats(false),
    exit(false),
    togglePlay(false),
    paused(false),
    step(false),
    gameView(true),
    gameInput(false),
    pendingAction(ACTION_NONE),
    dialog(DIALOG_NONE),
    openDialog(false),
    fileDialogDone(false),
    fileDialogOpen(false),
    fileDialogSave(false)
{
}

EditorApp::~EditorApp()
{
}

bool EditorApp::Init(const std::vector<std::string>& args)
{
    RegisterObjects();
    RegisterTypes();

    // Gfx::Init() will also init UI and Input
    if (!Gfx::Init(title.c_str(), IntVector2(1600, 900), WINDOWED, true))
        return false;

    if (!Args::Contains(args, "-nothreads"))
        Tasks::Init(12);

    Audio::Init();
    // Add the editor's font first, so that fonts added by the game do not become the default
    ImGui::GetIO().FontDefault = ImGui::GetIO().Fonts->AddFontDefault();
    InitResources();
    settings.Load(EditorSettings::FILE_NAME);
    viewport.ApplySettings(settings);
    viewport.Init();
    browser.Init();
    inspector.Init();
    RegisterEditors();

    NewScene();

    for (auto it = args.begin() + 1; it != args.end(); ++it)
    {
        if ((*it)[0] != '-')
        {
            OpenScene(*it);
            break;
        }
    }

    frameTimer.Reset();
    return true;
}

bool EditorApp::RunFrame()
{
    float dt = Min(frameTimer.ElapsedUSec(true) * 0.000001f, 0.1f);

    Input::Update();

    if (Input::ShouldExit())
        RequestAction(ACTION_EXIT);

    ProcessFileDialogResult();
    HandleShortcuts();

    if (togglePlay)
    {
        togglePlay = false;
        if (document.IsPlaying())
            StopPlay();
        else
            StartPlay();
        // Do not count the time taken to create the scene
        dt = 0.0f;
        frameTimer.Reset();
    }

    bool updateScene = false;
    float playDt = paused ? STEP_TIME : dt;
    if (document.IsPlaying() && (!paused || step))
        updateScene = UpdatePlay(playDt);
    step = false;

    viewport.SetGameCamera(document.IsPlaying() && gameView ? PlayCamera() : nullptr);
    DrawUI(dt);

    // An edit made by dragging, or by keeping a button pressed, becomes an undo step once finished
    if (!ImGui::IsAnyItemActive())
        document.CommitEdit();

    UpdateTitle();

    browser.Render();
    // Playing may have been stopped from the UI
    viewport.Render(updateScene && document.IsPlaying(), playDt);

    Gfx::SetFrameBuffer(nullptr);
    Gfx::SetViewport(IntRect::ZERO);
    Gfx::Clear();
    UI::Render();
    Gfx::Present();

    FrameMark;

    return !exit;
}

void EditorApp::Uninit()
{
    if (document.IsPlaying())
        EndPlay();
    document.Close();
    browser.Close();
    UninitResources();
    Cache::Uninit();
    Audio::Uninit();
    Tasks::Uninit();
    Gfx::Uninit();
}

void EditorApp::InitResources()
{
    Cache::AddSearchDir(FS::ExecutableDir() + "Data");
}

void EditorApp::SetupNewScene(Scene* scene)
{
    Node* lightNode = scene->CreateNode("Light");
    lightNode->SetPosition(Vector3(0.0f, 10.0f, 0.0f));
    lightNode->SetDirection(Vector3(-1.0f, -1.0f, 1.0f));
    Light* light = lightNode->CreateComponent<Light>();
    light->SetLightType(LIGHT_DIRECTIONAL);
    light->SetCastShadows(true);

    LightEnvironment* environment = scene->GetLightEnvironment();
    environment->SetAmbientColor(Color(0.3f, 0.3f, 0.35f));
    environment->SetFogColor(Color(0.5f, 0.6f, 0.75f));
    environment->SetFogStart(300.0f);
    environment->SetFogEnd(1000.0f);
}

void EditorApp::RequestAction(SceneAction action, const std::string& fileName)
{
    // Return to the edited scene to be able to save it
    StopPlay();

    pendingAction = action;
    pendingFileName = fileName;

    if (document.IsModified())
        ShowDialog(DIALOG_SAVE_CHANGES);
    else
        PerformAction();
}

void EditorApp::Save()
{
    if (document.FileName().empty())
        ShowFileDialog(true);
    else
        SaveTo(document.FileName());
}

void EditorApp::ShowMessage(const std::string& text)
{
    message = text;
    ShowDialog(DIALOG_MESSAGE);
}

void EditorApp::DrawUI(float dt)
{
    ZoneScoped;

    ImGui::PushFont(nullptr, 15.5f);

    DrawMenu();
    
    const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(mainViewport->WorkPos);
    ImGui::SetNextWindowSize(mainViewport->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("Editor", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(2);

    float totalWidth = ImGui::GetContentRegionAvail().x;
    float totalHeight = ImGui::GetContentRegionAvail().y;
    bool browserVisible = showBrowser;

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.0f));
    ImGui::BeginChild("Scene panels", ImVec2(0.0f, browserVisible ? Max(totalHeight - browserHeight - SPLITTER_WIDTH, 1.0f) : 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    if (ImGui::BeginChild("Hierarchy", ImVec2(hierarchyWidth, 0.0f), ImGuiChildFlags_Borders))
        hierarchy.Draw();
    ImGui::EndChild();
    HandleDrop(hierarchy.Drop(), nullptr, M_MAX_UINT);

    DrawSplitter("##hierarchySplitter", hierarchyWidth, 1.0f, totalWidth * 0.4f);

    float viewportWidth = Max(totalWidth - hierarchyWidth - inspectorWidth - 2.0f * SPLITTER_WIDTH, 1.0f);
    if (ImGui::BeginChild("Viewport", ImVec2(viewportWidth, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
    {
        if (viewport.Draw(dt))
            hierarchy.RevealSelection();

        if (document.IsPlaying() && gameView && PlayCamera())
        {
            ImVec2 position = viewport.Position();
            ImVec2 size = viewport.Size();
            ImDrawList* list = ImGui::GetWindowDrawList();
            list->PushClipRect(position, ImVec2(position.x + size.x, position.y + size.y), true);
            DrawPlayUI(list, position, size);
            list->PopClipRect();

            if (viewport.IsGameViewPressed())
                SetGameInput(true);
        }

        if (showRenderStats)
            viewport.DrawRenderStats();
    }
    ImGui::EndChild();
    HandleDrop(viewport.Drop(), &viewport.DropPosition(), viewport.DropGeometry());

    DrawSplitter("##inspectorSplitter", inspectorWidth, -1.0f, totalWidth * 0.4f);

    if (ImGui::BeginChild("Inspector", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders))
        inspector.Draw();
    ImGui::EndChild();

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.0f));
    ImGui::EndChild();
    if (browserVisible)
        DrawHorizontalSplitter("##browserSplitter", browserHeight, totalHeight * 0.7f);
    ImGui::PopStyleVar();

    if (browserVisible)
    {
        AssetAction action = ASSET_NONE;
        if (ImGui::BeginChild("Asset browser", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders))
            action = browser.Draw(document.Selection() != nullptr);
        ImGui::EndChild();

        if (action == ASSET_ADD)
        {
            Vector3 position = viewport.SurfacePosition(Vector2(0.5f, 0.5f));
            AddAsset(browser.ChosenAsset(), nullptr, &position);
        }
        else if (action == ASSET_ASSIGN && document.Selection())
            AssignMaterial(document.Selection(), browser.ChosenAsset().name);
        else if (action == ASSET_OPEN)
            RequestAction(ACTION_OPEN, browser.ChosenAsset().name);
    }

    picker.Draw();
    MessageFunction showMessage = [this](const std::string& text) { ShowMessage(text); };
    SettingsDialog::Result settingsResult = settingsDialog.Draw(settings);
    if (settingsResult != SettingsDialog::NONE)
        viewport.ApplySettings(settings);
    if (settingsResult == SettingsDialog::ACCEPTED && !settings.Save(EditorSettings::FILE_NAME))
        ShowMessage(std::string("Could not save ") + EditorSettings::FILE_NAME);
    occluderDialog.Draw(showMessage);
    extractDialog.Draw(showMessage);
    DrawDialogs();

    ImGui::PopFont();
    ImGui::End();
}

void EditorApp::DrawMenu()
{
    bool playing = document.IsPlaying();

    // Remind that modifications made while playing will be lost
    if (playing)
        ImGui::PushStyleColor(ImGuiCol_MenuBarBg, PLAY_MENU_COLOR);
    bool open = ImGui::BeginMainMenuBar();
    if (playing)
        ImGui::PopStyleColor();
    if (!open)
        return;

    bool hasSelection = !document.SelectedNodes().empty();

    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::MenuItem("New", "Ctrl+N"))
            RequestAction(ACTION_NEW);
        if (ImGui::MenuItem("Open scene", "Ctrl+O"))
            ShowFileDialog(false);
        if (ImGui::MenuItem("Save scene", "Ctrl+S", false, !playing))
            Save();
        if (ImGui::MenuItem("Save scene as", "Ctrl+Shift+S", false, !playing))
            ShowFileDialog(true);
        ImGui::Separator();
        if (ImGui::MenuItem("Save node as...", nullptr, false, document.SelectedNodes().size() == 1))
            ShowFileDialog(true, true);
        ImGui::Separator();
        if (ImGui::MenuItem("Settings"))
            settingsDialog.Open(settings);
        ImGui::Separator();
        if (ImGui::MenuItem("Exit"))
            RequestAction(ACTION_EXIT);
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Edit"))
    {
        if (ImGui::MenuItem(("Undo " + document.UndoDescription()).c_str(), "Ctrl+Z", false, document.CanUndo()))
            Undo();
        if (ImGui::MenuItem(("Redo " + document.RedoDescription()).c_str(), "Ctrl+Y", false, document.CanRedo()))
            Redo();
        ImGui::Separator();
        if (ImGui::MenuItem("Create node"))
            CreateNode();
        if (ImGui::MenuItem("Instantiate GLTF"))
            InstantiateGLTF();
        if (ImGui::MenuItem("Instantiate node"))
            InstantiateNode();
        ImGui::Separator();
        if (ImGui::MenuItem("Cut", "Ctrl+X", false, hasSelection))
            CutSelection();
        if (ImGui::MenuItem("Copy", "Ctrl+C", false, hasSelection))
            CopySelection();
        if (ImGui::MenuItem("Paste", "Ctrl+V", false, document.CanPaste()))
            PasteNodes();
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, hasSelection))
            DuplicateSelection();
        if (ImGui::MenuItem("Delete", "Del", false, hasSelection))
            DeleteSelection();
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("View"))
    {
        if (ImGui::MenuItem("Focus on selection", "F", false, hasSelection))
            FocusSelection();
        ImGui::MenuItem("Grid", nullptr, &viewport.showGrid);
        ImGui::MenuItem("Asset browser", nullptr, &showBrowser);
        ImGui::MenuItem("Occlusion debug", "Ctrl+6", &viewport.showOcclusionDebug);
        ImGui::MenuItem("Shadow debug", "Ctrl+7", &viewport.showShadowDebug);
        ImGui::MenuItem("Render stats", "Ctrl+8", &showRenderStats);
        ImGui::EndMenu();
    }

    DrawToolsMenu();
    DrawPlayMenu();

    const char* help = "Right mouse + WASDQE: fly    Middle mouse: pan    Wheel: zoom";
    if (gameInput)
        help = "Esc: release mouse    F5: stop";
    else if (document.IsPlaying() && gameView && PlayCamera())
        help = "Click in the view to control the game";
    ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(help).x - 2.0f * ImGui::GetStyle().ItemSpacing.x);
    ImGui::TextDisabled("%s", help);

    ImGui::EndMainMenuBar();
}

void EditorApp::DrawToolsMenu()
{
    if (ImGui::BeginMenu("Tools"))
    {
        bool playing = document.IsPlaying();

        if (ImGui::MenuItem("Create occluder model", nullptr, false, !playing && OccluderDialog::IsSuitable(document.Selection())))
            occluderDialog.Open(document.Selection());
        if (ImGui::MenuItem("Save GLTF resources"))
            picker.Open(TYPEID_GLTFFILE, [this](const std::string& name) { extractDialog.Open(name); });
        ImGui::EndMenu();
    }
}

void EditorApp::DrawPlayMenu()
{
    if (ImGui::BeginMenu("Game"))
    {
        bool playing = document.IsPlaying();

        if (ImGui::MenuItem(playing ? "Stop" : "Play", "F5"))
            togglePlay = true;
        if (ImGui::MenuItem("Pause", "F6", paused, playing))
            paused = !paused;
        if (ImGui::MenuItem("Step one frame", "F7", false, playing))
            paused = step = true;
        ImGui::Separator();
        if (ImGui::MenuItem("Use game camera", "F8", gameView))
        {
            gameView = !gameView;
            SetGameInput(false);
        }
        ImGui::EndMenu();
    }

    // The same without opening the menu
    ImGui::Separator();

    if (!document.IsPlaying())
    {
        if (ImGui::MenuItem("Play"))
            togglePlay = true;
        return;
    }

    if (ImGui::MenuItem("Stop"))
        togglePlay = true;
    if (ImGui::MenuItem(paused ? "Resume" : "Pause"))
        paused = !paused;
    if (ImGui::MenuItem("Step"))
        paused = step = true;
}

void EditorApp::DrawDialogs()
{
    if (dialog == DIALOG_NONE)
        return;

    static const char* names[] = { "", "Save changes?", "Save incomplete scene?", "Message" };
    const char* name = names[dialog];

    if (openDialog)
    {
        ImGui::OpenPopup(name);
        openDialog = false;
    }

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(name, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;

    // Close the dialog before acting on the choice, as that may open another
    auto choice = [this](const char* label)
    {
        bool pressed = ImGui::Button(label, ImVec2(120.0f, 0.0f));
        if (pressed)
        {
            ImGui::CloseCurrentPopup();
            dialog = DIALOG_NONE;
        }
        return pressed;
    };

    switch (dialog)
    {
    case DIALOG_SAVE_CHANGES:
        ImGui::TextUnformatted("The scene has unsaved changes.");
        ImGui::Spacing();
        if (choice("Save"))
            Save(); // Continues with the pending action once saved
        ImGui::SameLine();
        if (choice("Discard"))
            PerformAction();
        ImGui::SameLine();
        if (choice("Cancel"))
            pendingAction = ACTION_NONE;
        break;

    case DIALOG_CONFIRM_SAVE:
        ImGui::TextUnformatted(message.c_str());
        ImGui::Spacing();
        if (choice("Save anyway"))
            SaveTo(confirmFileName, true);
        ImGui::SameLine();
        if (choice("Cancel"))
            pendingAction = ACTION_NONE;
        break;

    default:
        ImGui::TextUnformatted(message.c_str());
        ImGui::Spacing();
        choice("OK");
        break;
    }

    ImGui::EndPopup();
}

void EditorApp::ShowDialog(Dialog newDialog)
{
    dialog = newDialog;
    openDialog = true;
}

void EditorApp::HandleShortcuts()
{
    // Keys are used for moving while flying. Also do not change the scene while an attribute or the transform gizmo is being dragged
    if (!gameInput && (viewport.IsMovingCamera() || ImGui::IsAnyItemActive()))
        return;

    if (ShortcutPressed(ImGuiKey_F5))
        togglePlay = true;
    if (document.IsPlaying())
    {
        if (ShortcutPressed(ImGuiKey_F6))
            paused = !paused;
        if (ShortcutPressed(ImGuiKey_F7))
            paused = step = true;
        if (ShortcutPressed(ImGuiKey_F8))
        {
            gameView = !gameView;
            SetGameInput(false);
        }
    }

    // The game receives all other keys
    if (gameInput)
    {
        if (Input::KeyPressed(SDLK_ESCAPE))
            SetGameInput(false);
        return;
    }

    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
        Undo();
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ShortcutPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))
        Redo();

    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_N))
        RequestAction(ACTION_NEW);
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_O))
        ShowFileDialog(false);
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_S) && !document.IsPlaying())
        Save();
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S) && !document.IsPlaying())
        ShowFileDialog(true);
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_X))
        CutSelection();
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_C))
        CopySelection();
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_V))
        PasteNodes();
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_D))
        DuplicateSelection();
    if (ShortcutPressed(ImGuiKey_Delete))
        DeleteSelection();
    if (ShortcutPressed(ImGuiKey_F))
        FocusSelection();
    if (ShortcutPressed(ImGuiKey_W))
        viewport.Gizmo().mode = GIZMO_MOVE;
    if (ShortcutPressed(ImGuiKey_E))
        viewport.Gizmo().mode = GIZMO_ROTATE;
    if (ShortcutPressed(ImGuiKey_R))
        viewport.Gizmo().mode = GIZMO_SCALE;
    if (ShortcutPressed(ImGuiKey_X))
        viewport.Gizmo().localSpace = !viewport.Gizmo().localSpace;
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_6))
        viewport.showOcclusionDebug = !viewport.showOcclusionDebug;
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_7))
        viewport.showShadowDebug = !viewport.showShadowDebug;
    if (ShortcutPressed(ImGuiMod_Ctrl | ImGuiKey_8))
        showRenderStats = !showRenderStats;
}

void EditorApp::StartPlay()
{
    if (document.IsPlaying())
        return;

    document.StartPlay();
    viewport.ResetScene();
    paused = step = false;
    BeginPlay(document.GetScene());

    if (gameView && PlayCamera())
        SetGameInput(true);
}

void EditorApp::StopPlay()
{
    if (!document.IsPlaying())
        return;

    SetGameInput(false);
    viewport.SetGameCamera(nullptr);
    paused = step = false;
    EndPlay();
    document.StopPlay();
    viewport.ResetScene();
}

void EditorApp::SetGameInput(bool enable)
{
    if (enable == gameInput)
        return;

    gameInput = enable;
    Input::SetMouseRelative(enable);

    // Prevent the UI from reacting to clicks that are meant for the game
    ImGuiIO& io = ImGui::GetIO();
    if (enable)
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
    else
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
}

void EditorApp::PerformAction()
{
    SceneAction action = pendingAction;
    pendingAction = ACTION_NONE;

    switch (action)
    {
    case ACTION_NEW:
        NewScene();
        break;

    case ACTION_OPEN:
        OpenScene(pendingFileName);
        break;

    case ACTION_EXIT:
        exit = true;
        break;

    default:
        break;
    }
}

void EditorApp::NewScene()
{
    document.New();
    SetupNewScene(document.GetScene());
    document.ClearHistory();
    hierarchy.Reset();
    viewport.Reset();
}

void EditorApp::OpenScene(const std::string& fileName)
{
    // Allow resources that were previously missing to be loaded
    Cache::ClearFailed();

    if (!document.Open(fileName))
    {
        LOGERROR(document.LastError());
        ShowMessage(document.LastError());
        return;
    }

    hierarchy.Reset();
    viewport.Reset();

    std::string problems = LoadProblems();
    if (!problems.empty())
        ShowMessage(problems);
}

void EditorApp::SaveTo(const std::string& fileName, bool confirmed)
{
    std::string problems = LoadProblems();
    if (!confirmed && !problems.empty())
    {
        confirmFileName = fileName;
        message = problems;
        ShowDialog(DIALOG_CONFIRM_SAVE);
        return;
    }

    if (document.Save(fileName))
        PerformAction(); // If was asked to save before another action, continue with it
    else
    {
        pendingAction = ACTION_NONE;
        LOGERROR(document.LastError());
        ShowMessage(document.LastError());
    }
}

std::string EditorApp::LoadProblems() const
{
    std::string ret;

    if (document.GetScene()->HasUnknownComponents())
    {
        ret += "The scene has components whose types are not registered in this editor.\n"
            "They can not be edited. Saving keeps them, but their references to other nodes may become incorrect.\n"
            "Use the game's own editor to edit this scene safely.\n";
    }

    const std::set<std::string>& missing = document.MissingResources();
    if (!missing.empty())
    {
        if (!ret.empty())
            ret += "\n";
        ret += "The following resources could not be loaded. Saving removes the references to them:\n";

        size_t count = 0;
        for (const std::string& name : missing)
        {
            if (count == MAX_LISTED_RESOURCES)
            {
                ret += "(" + std::to_string(missing.size() - count) + " more)\n";
                break;
            }
            ret += "- " + name + "\n";
            ++count;
        }
    }

    return ret;
}

void EditorApp::CreateNode()
{
    document.CreateNode("Node");
    hierarchy.RevealSelection();
}

void EditorApp::InstantiateGLTF()
{
    picker.Open(TYPEID_GLTFFILE, [this](const std::string& name)
    {
        if (document.InstantiateGLTF(name))
            hierarchy.RevealSelection();
        else
            ShowMessage("Could not instantiate " + name);
    });
}

void EditorApp::InstantiateNode()
{
    picker.Open(TYPEID_NODE, [this](const std::string& name)
        {
            if (document.InstantiateNode(name))
                hierarchy.RevealSelection();
            else
                ShowMessage("Could not instantiate " + name);
        });
}

void EditorApp::HandleDrop(const AssetDrop& drop, const Vector3* position, uint32_t geometryIndex)
{
    Node* node = drop.nodeId ? document.GetScene()->GetNode(drop.nodeId) : nullptr;

    if (drop.asset.typeId == TYPEID_SCENE)
        RequestAction(ACTION_OPEN, drop.asset.name);
    else if (drop.asset.typeId == TYPEID_MATERIAL)
    {
        if (node)
            AssignMaterial(node, drop.asset.name, geometryIndex);
    }
    else if (drop.asset.typeId)
        AddAsset(drop.asset, node, position);
}

void EditorApp::AddAsset(const ResourceRef& asset, Node* parent, const Vector3* position)
{
    Node* node = nullptr;

    if (asset.typeId == TYPEID_GLTFFILE)
        node = document.InstantiateGLTF(asset.name, parent, position);
    else if (asset.typeId == TYPEID_NODE)
        node = document.InstantiateNode(asset.name, parent, position);
    else
        node = document.CreateModelNode(asset.name, parent, position);

    if (node)
        hierarchy.RevealSelection();
    else
        ShowMessage("Could not add " + asset.name);
}

void EditorApp::AssignMaterial(Node* node, const std::string& materialName, uint32_t geometryIndex)
{
    if (!document.AssignMaterial(node, materialName, geometryIndex))
        ShowMessage("Could not assign material " + materialName);
}

void EditorApp::Undo()
{
    if (document.Undo())
        hierarchy.RevealSelection();
}

void EditorApp::Redo()
{
    if (document.Redo())
        hierarchy.RevealSelection();
}

void EditorApp::DeleteSelection()
{
    document.DeleteNodes(document.SelectionRoots());
}

void EditorApp::DuplicateSelection()
{
    std::vector<Node*> roots = document.SelectionRoots();
    if (roots.size())
    {
        document.DuplicateNodes(roots);
        hierarchy.RevealSelection();
    }
}

void EditorApp::CutSelection()
{
    std::vector<Node*> roots = document.SelectionRoots();
    if (roots.size())
        document.CutNodes(roots);
}

void EditorApp::CopySelection()
{
    std::vector<Node*> roots = document.SelectionRoots();
    if (roots.size())
        document.CopyNodes(roots);
}

void EditorApp::PasteNodes()
{
    if (!document.CanPaste())
        return;

    // Paste as siblings when the selected nodes have a common parent
    std::vector<Node*> roots = document.SelectionRoots();
    Node* parent = roots.size() ? roots[0]->Parent() : nullptr;
    for (Node* root : roots)
    {
        if (root->Parent() != parent)
            parent = nullptr;
    }

    document.PasteNodes(parent);
    hierarchy.RevealSelection();
}

void EditorApp::FocusSelection()
{
    std::vector<Node*> roots = document.SelectionRoots();
    if (roots.size())
        viewport.Focus(roots);
}

void EditorApp::UpdateTitle()
{
    std::string newTitle = (document.FileName().empty() ? std::string("Untitled") : document.FileName()) + (document.IsModified() ? "* - " : " - ") + title + (document.IsPlaying() ? " (playing)" : "");
    if (newTitle != windowTitle)
    {
        windowTitle = newTitle;
        SDL_SetWindowTitle(Gfx::Window(), windowTitle.c_str());
    }
}

void EditorApp::ShowFileDialog(bool save, bool node)
{
    if (fileDialogOpen)
        return;

    fileDialogOpen = true;
    fileDialogSave = save;
    fileDialogNode = node;

    std::string location = FS::NativePath(document.FileName().empty() ? FS::ExecutableDir() + "Data/" : document.FileName());

    if (save)
        SDL_ShowSaveFileDialog(FileDialogCallback, this, Gfx::Window(), node ? nodeFileFilters : sceneFileFilters, 1, location.c_str());
    else
        SDL_ShowOpenFileDialog(FileDialogCallback, this, Gfx::Window(), node ? nodeFileFilters : sceneFileFilters, 1, location.c_str(), false);
}

void EditorApp::ProcessFileDialogResult()
{
    std::string fileName;

    {
        std::lock_guard<std::mutex> lock(fileDialogMutex);
        if (!fileDialogDone)
            return;

        fileDialogDone = false;
        fileName.swap(fileDialogResult);
    }

    fileDialogOpen = false;

    if (fileName.empty())
    {
        // Cancelling the save dialog also cancels what was to be done after saving
        pendingAction = ACTION_NONE;
        return;
    }

    fileName = FS::NormalizePath(fileName);

    if (fileDialogSave)
    {
        StopPlay();
        if (FS::Extension(fileName).empty())
            fileName += ".json";
        if (!fileDialogNode)
            SaveTo(fileName);
        else
            document.SaveNode(fileName);
    }
    else
        RequestAction(ACTION_OPEN, fileName);
}

void EditorApp::FileDialogCallback(void* userData, const char* const* fileList, int /*filter*/)
{
    EditorApp* editor = static_cast<EditorApp*>(userData);

    std::lock_guard<std::mutex> lock(editor->fileDialogMutex);
    editor->fileDialogResult = fileList && fileList[0] ? fileList[0] : "";
    editor->fileDialogDone = true;
}
