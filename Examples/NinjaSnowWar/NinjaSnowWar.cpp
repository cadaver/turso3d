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
#include "Input/Input.h"
#include "IO/File.h"
#include "IO/FS.h"
#include "Render/DebugRenderer.h"
#include "Render/Material.h"
#include "Render/OcclusionBuffer.h"
#include "Render/ShadowMap.h"
#include "Render/View.h"
#include "Resource/Cache.h"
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
        return true;
    }

    bool RunFrame() override
    {
        float dt = frameTimer.ElapsedUSec(true) * 0.000001f;
        if (dt > 0.1f)
            dt = 0.1f;

        Input::Update();

#ifndef __EMSCRIPTEN__
        if (Input::KeyPressed(SDLK_ESCAPE))
            return false;
#endif

        if (Input::KeyPressed(SDLK_F5))
        {
            File saveFile("NinjaSnowWar.json", FILE_WRITE);
            game.Save(saveFile);
        }

        if (Input::KeyPressed(SDLK_F9))
        {
            File loadFile("NinjaSnowWar.json", FILE_READ);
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
