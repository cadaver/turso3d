// For conditions of distribution and use, see copyright notice in License.txt

#include "NinjaGame.h"
#if TURSO3D_EDITOR
#include "Editor/NinjaSnowWarEditor.h"
#endif
#include "App.h"
#include "Turso3D.h"
#include "Audio/Audio.h"
#include "Audio/AudioFile.h"
#include "Audio/AudioSource.h"
#include "Base/DebugNew.h"
#include "Base/Timer.h"
#include "Base/Tasks.h"
#include "Gfx/Gfx.h"
#include "Gfx/Shader.h"
#include "Input/Input.h"
#include "IO/File.h"
#include "IO/FS.h"
#include "IO/StringUtils.h"
#include "Render/DebugRenderer.h"
#include "Render/Material.h"
#include "Render/OcclusionBuffer.h"
#include "Render/ShadowMap.h"
#include "Render/View.h"
#include "Resource/Cache.h"
#include "Resource/JSONFile.h"
#include "Scene/Scene.h"
#include "UI/UI.h"

#include <SDL3/SDL.h>
#include <tracy/Tracy.hpp>

/// Standalone NinjaSnowWar application.
class NinjaSnowWar : public App
{
public:
    bool Init(const std::vector<std::string>& args) override
    {
        RegisterObjects();
        RegisterGameObjects();

        // Gfx::Init() will also init UI and Input
        if (!Gfx::Init("NinjaSnowWar", IntVector2(1920, 1080)))
            return false;

        if (!Args::Contains(args, "-nothreads"))
            Tasks::Init(12);

        Cache::AddSearchDir(FS::ExecutableDir() + "Data");
        Cache::AddSearchDir(FS::ExecutableDir() + "Data/NinjaSnowWar");
        Audio::Init();
        Audio::SetDefaultAttenuation(2.0f, FLT_MAX, 0.33f);

        InitShaderPreload();

        return true;
    }

    void InitShaderPreload()
    {
        preloading = true;
        preloadIdx = 0;

        AutoPtr<Stream> shaderListFile = Cache::Open("ShaderList.json");
        if (shaderListFile)
        {
            JSONFile shaderListJson;
            shaderListJson.Load(shaderListFile);
            shaderPreloadList = shaderListJson.Root();
        }
    }

    void UpdateShaderPreload()
    {
        size_t numShaders = shaderPreloadList.Size();
        // Repeat if more shaders to load
        bool done = Shader::PreloadProgram(shaderPreloadList, preloadIdx);

        Gfx::Clear();

        if (numShaders)
        {
            ImDrawList* list = ImGui::GetForegroundDrawList();
            std::string shaderText = FormatString("Preloading shaders %d%%", preloadIdx * 100 / numShaders);
            ImVec2 msgSize = ImGui::CalcTextSize(shaderText.c_str(), nullptr);
            list->AddText(ImVec2((Gfx::Width() - msgSize.x) / 2, (Gfx::Height() - msgSize.y) / 2), IM_COL32(255, 255, 64, 255), shaderText.c_str());
        }

        UI::Render();
        Gfx::Present();

        if (done)
        {
            preloading = false;
            InitGame();
        }
    }

    void InitGame()
    {
        Input::SetMouseRelative(true);

        scene = Scene::Allocate();
        shadowMap.Init(1024, 1024, FMT_D16);

        Material::SetGlobalShaderDefines("", "HQSHADOW");

        game.LoadResources();
        NinjaGame::CreateLevel(scene);
        game.Start(scene);

        music.Play(Cache::Load<AudioFile>("Ninja Gods.ogg"), true);
        music.SetGain(0.5f);

        frameTimer.Reset();
    }

    bool RunFrame() override
    {
        float dt = frameTimer.ElapsedUSec(true) * 0.000001f;
        if (dt > 0.1f)
            dt = 0.1f;

        Input::Update();

        if (preloading)
        {
            UpdateShaderPreload();
            FrameMark;
            return !Input::ShouldExit();
        }

#ifndef __EMSCRIPTEN__
        if (Input::KeyPressed(SDLK_ESCAPE))
            return false;
#endif

        if (Input::KeyPressed(SDLK_F5))
        {
            File saveFile(FS::ExecutableDir() + "NinjaSnowWar.json", FILE_WRITE);
            game.Save(saveFile);
        }

        if (Input::KeyPressed(SDLK_F9))
        {
            File loadFile(FS::ExecutableDir() + "NinjaSnowWar.json", FILE_READ);
            if (loadFile.IsOpen())
                game.Load(loadFile);
        }

        if (Input::KeyPressed(SDLK_F))
            Gfx::SetFullScreen(Gfx::FullScreen() == WINDOWED ? BORDERLESS_FULLSCREEN : WINDOWED);

        if (Input::KeyPressed(SDLK_V))
            Gfx::SetVSync(!Gfx::VSync());

        game.Update(dt, GameInput::Read());
        game.DrawHUD(ImGui::GetForegroundDrawList(), ImVec2(0.0f, 0.0f), ImVec2((float)Gfx::Width(), (float)Gfx::Height()));

        Camera* camera = game.GetCamera();
        camera->SetAspectRatio((float)Gfx::RenderWidth() / (float)Gfx::RenderHeight());
        debug.SetView(camera);

        if (!game.IsPaused())
            scene->Update(dt);

        view.Update(scene, camera, &shadowMap, &occlusion);
        //scene->GetPhysicsWorld()->RenderDebug(&debug);

        if (!game.IsPaused())
            scene->PostUpdate(dt);

        // NinjaSnowWar doesn't use the ViewRenderer helper. Render shadow maps first and then the main view directly to backbuffer for max. performance
        view.RenderShadowMaps();
        Gfx::SetFrameBuffer(nullptr);
        Gfx::SetViewport(IntRect(0, 0, Gfx::RenderWidth(), Gfx::RenderHeight()));
        view.Render();
        debug.Render();
        UI::Render();

        // This will also wait for leftover threaded scene post-update work
        Gfx::Present();

        FrameMark;

        return !Input::ShouldExit();
    }

    void Uninit() override
    {
        // Dump loaded shaders so far to preload them next time
        std::string shaderListName = FS::ExecutableDir() + "Data/NinjaSnowWar/ShaderList.json";
        if (!FS::FileExists(shaderListName))
        {
            JSONFile shaderList;
            Shader::ListPrograms(shaderList.Root());
            File saveFile(shaderListName, FILE_WRITE);
            shaderList.Save(saveFile);
        }

        game.Stop();
        game.FreeResources();
        scene.Reset();
        Cache::Uninit();
        Audio::Uninit();
        Tasks::Uninit();
        Gfx::Uninit();
    }

private:
    HiresTimer frameTimer;
    AutoPtr<Scene> scene;
    NinjaGame game;
    ShadowMap shadowMap;
    AudioSource music;
    View view;
    OcclusionBuffer occlusion;
    DebugRenderer debug;
    
    JSONValue shaderPreloadList;
    size_t preloadIdx;
    bool preloading;
};

App* app = nullptr;

IMPLEMENT_RUNMAINLOOP(app);

int main(int argc, char** argv)
{
    SetMemoryDebug();
    const std::vector<std::string>& args = Args::Parse(argc, argv);

#ifdef TURSO3D_EDITOR
    if (Args::Contains(args, "-editor"))
        app = new NinjaSnowWarEditor();
    else
#endif
        app = new NinjaSnowWar();

    if (!app->Init(args))
        return 1;
    else
        return RunMainLoop();
}
