// For conditions of distribution and use, see copyright notice in License.txt

#include "LightFlash.h"
#include "Ninja.h"
#include "Potion.h"
#include "SnowBall.h"
#include "SnowCrate.h"

#include "App.h"
#include "Turso3D.h"
#include "Audio/Audio.h"
#include "Audio/AudioFile.h"
#include "Audio/AudioSource.h"
#include "Base/DebugNew.h"
#include "Base/Timer.h"
#include "Base/ThreadUtils.h"
#include "Base/Tasks.h"
#include "Gfx/Gfx.h"
#include "Gfx/Texture.h"
#include "Input/Input.h"
#include "IO/File.h"
#include "IO/FS.h"
#include "Math/Random.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/RigidBody.h"
#include "Render/Camera.h"
#include "Render/DebugRenderer.h"
#include "Render/Light.h"
#include "Render/LightEnvironment.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Render/OcclusionBuffer.h"
#include "Render/ShadowMap.h"
#include "Render/StaticModel.h"
#include "Render/View.h"
#include "Resource/Cache.h"
#include "Scene/Node.h"
#include "Scene/Scene.h"
#include "UI/UI.h"

#include <SDL3/SDL.h>
#include <tracy/Tracy.hpp>

static const float CAMERA_MIN_DIST = 0.25f;
static const float CAMERA_MAX_DIST = 5.0f;
static const float CAMERA_SAFETY_DIST = 0.3f;

static const int INITIAL_MAX_ENEMIES = 5;
static const int FINAL_MAX_ENEMIES = 25;
static const int MAX_POWERUPS = 5;
static const int INCREMENT_EACH = 10;
static const float ENEMY_SPAWN_INTERVAL = 1.0f;
static const float POWERUP_SPAWN_INTERVAL = 15.0f;
static const float ENEMY_SPAWN_MAX_OFFSET = 40.0f;
static const Vector3 ENEMY_SPAWN_POSITION(0.0f, 10.0f, -120.0f);
static const Vector3 ENEMY_SPAWN_VELOCITY(0.0f, 10.0f, 75.0f);
static const float POWERUP_SPAWN_MAX_OFFSET = 40.0f;
static const float POWERUP_SPAWN_HEIGHT = 50.0f;
static const Vector3 PLAYER_SPAWN_POSITION(0.0f, 0.97f, 0.0f);

// HUD dimensions in pixels at 720p, scaled according to the actual resolution
static const float HUD_REFERENCE_HEIGHT = 720.0f;
static const float HUD_FONT_SIZE = 20.0f;
static const float HUD_TEXT_MARGIN = 5.0f;
static const float HUD_HEALTHBAR_TOP = 8.0f;
static const float HUD_HEALTHBAR_WIDTH = 120.0f;
static const float HUD_HEALTHBAR_HEIGHT = 20.0f;
static const float HUD_HEALTHBAR_BORDER = 2.0f;
static const float HUD_SIGHT_SIZE = 32.0f;
static const ImU32 HUD_TEXT_COLOR = IM_COL32(255, 255, 64, 255);
static const ImU32 HUD_MESSAGE_COLOR = IM_COL32(255, 0, 0, 255);

class NinjaSnowWar;
static NinjaSnowWar* instance = nullptr;

class NinjaSnowWar : public App
{
public:
    ~NinjaSnowWar() override
    {
        Actor::SetPointsCallback(nullptr);
        instance = nullptr;
    }

    bool Init(const std::vector<std::string>& /*args*/) override
    {
        RegisterObjects();
        RegisterGameObjects();

        instance = this;
        Actor::SetPointsCallback(HandlePoints);

        // Gfx::Init() will also init UI and Input
        if (!Gfx::Init("NinjaSnowWar", IntVector2(1920, 1080)))
            return false;

        Tasks::Init(12);
        Cache::AddSearchDir(FS::ExecutableDir() + "Data");
        Cache::AddSearchDir(FS::ExecutableDir() + "Data/NinjaSnowWar");
        Audio::Init();
        Audio::SetDefaultAttenuation(2.0f, FLT_MAX, 0.33f);
        Input::SetMouseRelative(true);

        scene = Scene::Allocate();
        shadowMap.Init(1024, 1024, FMT_D16);

        sightTexture = Cache::Load<Texture>("Sight.png");
        healthBarBorderTexture = Cache::Load<Texture>("HealthBarBorder.png");
        healthBarInsideTexture = Cache::Load<Texture>("HealthBarInside.png");
        hudFont = ImGui::GetIO().Fonts->AddFontFromFileTTF("BlueHighway.ttf", 20.0f);

        Material::SetGlobalShaderDefines("", "HQSHADOW");

        CreateScene();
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
            
            // Save game state to scene extra data
            JSONValue saveData;
            saveData["score"] = score;
            saveData["incrementCounter"] = incrementCounter;
            saveData["maxEnemies"] = maxEnemies;
            Ninja::SaveAIData(saveData);
            scene->SetData(saveData);

            scene->SaveJSON(saveFile);
        }

        if (Input::KeyPressed(SDLK_F9))
        {
            File loadFile("NinjaSnowWar.json", FILE_READ);
            if (loadFile.IsOpen())
            {
                Actor::ClearActorsByType();

                scene->LoadJSON(loadFile);

                // Load game state from scene extra data
                const JSONValue& loadData = scene->Data();
                score = (int)loadData["score"].GetNumber();
                incrementCounter = (int)loadData["incrementCounter"].GetNumber();
                maxEnemies = (int)loadData["maxEnemies"].GetNumber();
                Ninja::LoadAIData(loadData);

                // Reacquire player if exists
                Node* playerNode = scene->FindNode("Player");
                if (playerNode)
                    player = playerNode->GetComponent<Ninja>();
            }
        }

        if (Input::KeyPressed(SDLK_F))
            Gfx::SetFullScreen(Gfx::FullScreen() == WINDOWED ? BORDERLESS_FULLSCREEN : WINDOWED);

        if (Input::KeyPressed(SDLK_V))
            Gfx::SetVSync(!Gfx::VSync());

        UpdateGame(dt);
        UpdatePlayerControls();
        UpdateCamera();
        UpdateHUD();

        camera.SetAspectRatio((float)Gfx::RenderWidth() / (float)Gfx::RenderHeight());
        Audio::SetListenerTransform(camera.WorldPosition(), camera.WorldRotation());
        debug.SetView(&camera);

        if (!paused)
            scene->Update(dt);

        view.Update(scene, &camera, &shadowMap, &occlusion);
        //scene->GetPhysicsWorld()->RenderDebug(&debug);

        if (!paused)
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
        scene.Reset();
        sightTexture.Reset();
        healthBarBorderTexture.Reset();
        healthBarInsideTexture.Reset();
        Cache::Uninit();
        Audio::Uninit();
        Tasks::Uninit();
        Gfx::Uninit();
    }

private:
    void CreateScene()
    {
        Node* dirLightNode = scene->CreateNode();
        dirLightNode->SetDirection(Vector3(-1.0f, -1.0f, 1.0f));
        Light* dirLight = dirLightNode->CreateComponent<Light>();
        dirLight->SetLightType(LIGHT_DIRECTIONAL);
        dirLight->SetCastShadows(true);
        dirLight->SetShadowMaxDistance(100.0f);
        dirLight->SetShadowCascadeSplit(0.15f);
        dirLight->SetShadowMapSize(1024);

        LightEnvironment* env = scene->GetLightEnvironment();
        env->SetFogStart(50.0f);
        env->SetFogEnd(150.0f);
        env->SetFogColor(Color(0.2f, 0.2f, 0.7f));
        env->SetAmbientColor(Color(0.2f, 0.2f, 0.7f));
        camera.SetFarClip(250.0f);

        {
            Node* levelNode = scene->CreateNode();
            StaticModel* levelModel = levelNode->CreateComponent<StaticModel>();
            levelModel->SetModel(Cache::Load<Model>("Level.mdl"));
            levelModel->SetMaterial(Cache::Load<Material>("Snow.json"));
            RigidBody* levelBody = levelNode->CreateComponent<RigidBody>();
            levelBody->SetCollisionLayer(COLLISION_WORLD);
            levelBody->SetTriangleShape(levelModel->GetModel());
        }

        {
            Node* skyNode = scene->CreateNode();
            skyNode->SetPosition(Vector3(0.0f, 30.0f, 0.0f));
            skyNode->SetScale(Vector3(300.0f, 1.0f, 300.0f));
            StaticModel* skyModel = skyNode->CreateComponent<StaticModel>();
            skyModel->SetModel(Cache::Load<Model>("CloudPlane.mdl"));
            skyModel->SetMaterial(Cache::Load<Material>("CloudPlane.json"));
        }

        NewGame();
    }

    Ninja* SpawnNinja(const Vector3& position, const Quaternion& rotation, int side)
    {
        Node* ninjaNode = scene->CreateNode();
        ninjaNode->SetTransform(position, rotation);
        Ninja* ninja = ninjaNode->CreateComponent<Ninja>();
        ninja->SetSide(side);
        ninja->SetMaxHealth(side == SIDE_PLAYER ? PLAYER_NINJA_HEALTH : ENEMY_NINJA_HEALTH);
        return ninja;
    }

    void NewGame()
    {
        // Clear all existing actors (immediate remove) when a new game begins
        std::vector<Actor*> allActors = Actor::AllActors();
        for (Actor* actor : allActors)
            actor->Remove(true);

        player = SpawnNinja(PLAYER_SPAWN_POSITION, Quaternion::IDENTITY, SIDE_PLAYER);
        player->GetNode()->SetName("Player"); // To re-find after load game

        Ninja::ResetAI();
        gameOn = true;
        score = 0;
        maxEnemies = INITIAL_MAX_ENEMIES;
        incrementCounter = 0;
        enemySpawnTimer = 0.0f;
        powerupSpawnTimer = 0.0f;
    }

    void SpawnObjects(float dt)
    {
        // Spawn powerups
        powerupSpawnTimer += dt;
        if (powerupSpawnTimer >= POWERUP_SPAWN_INTERVAL)
        {
            powerupSpawnTimer = 0.0f;
            size_t numPowerups = Actor::ActorsByType<SnowCrate>().size() + Actor::ActorsByType<Potion>().size();
            if (numPowerups < MAX_POWERUPS)
            {
                float xOffset = Random(-POWERUP_SPAWN_MAX_OFFSET, POWERUP_SPAWN_MAX_OFFSET);
                float zOffset = Random(-POWERUP_SPAWN_MAX_OFFSET, POWERUP_SPAWN_MAX_OFFSET);
                Node* crateNode = scene->CreateNode();
                crateNode->SetPosition(Vector3(xOffset, POWERUP_SPAWN_HEIGHT, zOffset));
                crateNode->CreateComponent<SnowCrate>();
            }
        }

        // Spawn enemies
        enemySpawnTimer += dt;
        if (enemySpawnTimer >= ENEMY_SPAWN_INTERVAL)
        {
            enemySpawnTimer = 0.0f;
            int numEnemies = 0;
            for (Actor* actor : Actor::ActorsByType<Ninja>())
            {
                if (actor->Side() == SIDE_ENEMY)
                    ++numEnemies;
            }

            if (numEnemies < maxEnemies)
            {
                // Jump in from a random north / east / south / west direction
                float offset = Random(-ENEMY_SPAWN_MAX_OFFSET, ENEMY_SPAWN_MAX_OFFSET);
                Quaternion rotation(0.0f, (float)(Rand() & 3) * 90.0f, 0.0f);
                Vector3 position = ENEMY_SPAWN_POSITION;
                position.x += offset;
                Ninja* enemy = SpawnNinja(rotation * position, rotation, SIDE_ENEMY);
                enemy->GetRigidBody()->SetLinearVelocity(rotation * ENEMY_SPAWN_VELOCITY);
            }
        }
    }

    static void HandlePoints(int points, int damageSide, bool kill)
    {
        if (instance)
            instance->AddPoints(points, damageSide, kill);
    }

    void AddPoints(int points, int damageSide, bool kill)
    {
        // Only the player side scores
        if (damageSide != SIDE_PLAYER || !gameOn)
            return;

        score += points;

        if (kill)
        {
            Ninja::MakeAIHarder();
            // Increment amount of simultaneous enemies after enough kills
            if (++incrementCounter >= INCREMENT_EACH)
            {
                incrementCounter = 0;
                if (maxEnemies < FINAL_MAX_ENEMIES)
                    ++maxEnemies;
            }
        }
    }

    void UpdateGame(float dt)
    {
        // End game when player ninja no longer exists
        if (!player)
            gameOn = false;

        if (gameOn)
        {
            if (!paused)
                SpawnObjects(dt);
            if (Input::KeyPressed(SDLK_P))
                paused = !paused;
        }
        else
        {
            if (Input::MouseButtonPressed(SDL_BUTTON_LEFT) || Input::KeyPressed(SDLK_SPACE))
                NewGame();
        }
    }

    void UpdatePlayerControls()
    {
        if (!player)
            return;

        IntVector2 mouseMove = Input::MouseMove();

        Controls controls;
        controls.ctrl = 0;

        if (Input::KeyDown(SDLK_W))
            controls.ctrl |= CTRL_FORWARD;
        if (Input::KeyDown(SDLK_S))
            controls.ctrl |= CTRL_BACK;
        if (Input::KeyDown(SDLK_A))
            controls.ctrl |= CTRL_LEFT;
        if (Input::KeyDown(SDLK_D))
            controls.ctrl |= CTRL_RIGHT;
        if (Input::KeyDown(SDLK_SPACE))
            controls.ctrl |= CTRL_JUMP;
        if (Input::MouseButtonPressed(SDL_BUTTON_LEFT))
            controls.ctrl |= CTRL_FIRE;
        if (Input::KeyDown(SDLK_K))
            controls.ctrl |= CTRL_SEPPUKU; // Debug

        controls.moveX = (float)mouseMove.x;
        controls.moveY = (float)mouseMove.y;
        player->SetControls(controls);
    }

    void UpdateCamera()
    {
        if (!player)
            return;

        Quaternion dir(player->AimX(), 2.0f * Vector3::UP);
        dir = dir * Quaternion(player->AimY(), Vector3::RIGHT);

        Vector3 aimPoint = player->GetNode()->WorldPosition() + Vector3::UP;
        Vector3 minDist = aimPoint + dir * Vector3(0, 0, -CAMERA_MIN_DIST);
        Vector3 maxDist = aimPoint + dir * Vector3(0, 0, -CAMERA_MAX_DIST);

        // Collide camera ray with static objects only
        Vector3 rayDir = (maxDist - minDist).Normalized();
        float rayDistance = CAMERA_MAX_DIST - CAMERA_MIN_DIST + CAMERA_SAFETY_DIST;
        PhysicsRaycastResult result = scene->GetPhysicsWorld()->RaycastSingle(Ray(minDist, rayDir), rayDistance, COLLISION_WORLD);
        if (result.rigidBody)
            rayDistance = Min(rayDistance, result.distance - CAMERA_SAFETY_DIST);

        camera.SetWorldTransform(minDist + rayDir * rayDistance, dir);
    }

    void UpdateHUD()
    {
        hiscore = Max(hiscore, score);

        ImDrawList* list = ImGui::GetForegroundDrawList();

        float width = (float)Gfx::Width();
        float height = (float)Gfx::Height();
        float scale = height / HUD_REFERENCE_HEIGHT;
        float fontSize = HUD_FONT_SIZE * scale;
        float margin = HUD_TEXT_MARGIN * scale;

        // Score & hiscore
        std::string scoreStr = "Score " + std::to_string(score);
        list->AddText(hudFont, fontSize, ImVec2(margin, margin), HUD_TEXT_COLOR, scoreStr.c_str());
        std::string hiscoreStr = "Hiscore " + std::to_string(hiscore);
        ImVec2 hiscoreSize = hudFont->CalcTextSizeA(fontSize, M_MAX_FLOAT, 0.0f, hiscoreStr.c_str());
        list->AddText(hudFont, fontSize, ImVec2(width - hiscoreSize.x - margin, margin), HUD_TEXT_COLOR, hiscoreStr.c_str());

        // Health meter
        {
            float barWidth = HUD_HEALTHBAR_WIDTH * scale;
            float barHeight = HUD_HEALTHBAR_HEIGHT * scale;
            float border = HUD_HEALTHBAR_BORDER * scale;
            ImVec2 barMin((width - barWidth) * 0.5f, HUD_HEALTHBAR_TOP * scale);
            ImVec2 barMax(barMin.x + barWidth, barMin.y + barHeight);
            list->AddImage(ToTextureID(healthBarBorderTexture), barMin, barMax);

            int health = player ? player->Health() : 0;
            float fraction = Clamp((float)health / (float)PLAYER_NINJA_HEALTH, 0.0f, 1.0f);
            if (fraction > 0.0f)
            {
                ImVec2 insideMin(barMin.x + border, barMin.y + border);
                ImVec2 insideMax(insideMin.x + (barWidth - 2.0f * border) * fraction, barMax.y - border);
                list->AddImage(ToTextureID(healthBarInsideTexture), insideMin, insideMax);
            }
        }

        // Sight in the center
        float sightSize = HUD_SIGHT_SIZE * scale;
        ImVec2 sightMin((width - sightSize) * 0.5f, (height - sightSize) * 0.5f);
        list->AddImage(ToTextureID(sightTexture), sightMin, ImVec2(sightMin.x + sightSize, sightMin.y + sightSize));

        if (!player)
        {
            static const char* restartMsg = "Press Fire or Jump to restart!";
            ImVec2 msgSize = hudFont->CalcTextSizeA(fontSize, M_MAX_FLOAT, 0.0f, restartMsg);
            list->AddText(hudFont, fontSize, ImVec2((width - msgSize.x) * 0.5f, (height - msgSize.y) * 0.5f - 2.0f * HUD_SIGHT_SIZE * scale),
                HUD_MESSAGE_COLOR, restartMsg);
        }
        else if (paused)
        {
            static const char* pauseMsg = "PAUSED";
            ImVec2 msgSize = hudFont->CalcTextSizeA(fontSize, M_MAX_FLOAT, 0.0f, pauseMsg);
            list->AddText(hudFont, fontSize, ImVec2((width - msgSize.x) * 0.5f, (height - msgSize.y) * 0.5f - 2.0f * HUD_SIGHT_SIZE * scale),
                HUD_MESSAGE_COLOR, pauseMsg);
        }
    }

    void RegisterGameObjects()
    {
        Actor::Register();
        Ninja::Register();
        SnowBall::Register();
        SnowCrate::Register();
        Potion::Register();
        LightFlash::Register();
    }

    HiresTimer frameTimer;
    AutoPtr<Scene> scene;
    ShadowMap shadowMap;
    AudioSource music;
    Camera camera;
    View view;
    OcclusionBuffer occlusion;
    DebugRenderer debug;
    WeakPtr<Ninja> player;
    RefPtr<Texture> sightTexture;
    RefPtr<Texture> healthBarBorderTexture;
    RefPtr<Texture> healthBarInsideTexture;
    ImFont* hudFont;
    bool gameOn = false;
    bool paused = false;
    int score = 0;
    int hiscore = 0;
    int maxEnemies = INITIAL_MAX_ENEMIES;
    int incrementCounter = 0;
    float enemySpawnTimer = 0.0f;
    float powerupSpawnTimer = 0.0f;
};

IMPLEMENT_MAIN(NinjaSnowWar);
