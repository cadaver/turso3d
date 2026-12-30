// For conditions of distribution and use, see copyright notice in License.txt

#include "LightFlash.h"
#include "NinjaGame.h"
#include "Potion.h"
#include "SnowBall.h"
#include "SnowCrate.h"

#include "Audio/Audio.h"
#include "Base/DebugNew.h"
#include "Gfx/Texture.h"
#include "Input/Input.h"
#include "Math/Random.h"
#include "Math/Ray.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/RigidBody.h"
#include "Render/Light.h"
#include "Render/LightEnvironment.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Render/StaticModel.h"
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

/// Game that currently receives points from actors.
static NinjaGame* activeGame = nullptr;

GameInput GameInput::Read()
{
    GameInput ret;
    Controls& controls = ret.controls;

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

    IntVector2 mouseMove = Input::MouseMove();
    controls.moveX = (float)mouseMove.x;
    controls.moveY = (float)mouseMove.y;

    ret.pausePressed = Input::KeyPressed(SDLK_P);
    ret.restartPressed = Input::MouseButtonPressed(SDL_BUTTON_LEFT) || Input::KeyPressed(SDLK_SPACE);
    return ret;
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

NinjaGame::NinjaGame() :
    scene(nullptr),
    hudFont(nullptr),
    gameOn(false),
    paused(false),
    score(0),
    hiscore(0),
    maxEnemies(INITIAL_MAX_ENEMIES),
    incrementCounter(0),
    enemySpawnTimer(0.0f),
    powerupSpawnTimer(0.0f)
{
    camera.SetFarClip(250.0f);
}

NinjaGame::~NinjaGame()
{
    Stop();
}

void NinjaGame::LoadResources()
{
    sightTexture = Cache::Load<Texture>("Sight.png");
    healthBarBorderTexture = Cache::Load<Texture>("HealthBarBorder.png");
    healthBarInsideTexture = Cache::Load<Texture>("HealthBarInside.png");
    hudFont = ImGui::GetIO().Fonts->AddFontFromFileTTF("BlueHighway.ttf", 20.0f);
}

void NinjaGame::FreeResources()
{
    sightTexture.Reset();
    healthBarBorderTexture.Reset();
    healthBarInsideTexture.Reset();
    hudFont = nullptr;
}

void NinjaGame::Start(Scene* scene_)
{
    assert(scene_);

    scene = scene_;
    activeGame = this;
    Actor::SetPointsCallback(HandlePoints);
    paused = false;

    ResetGame();
}

void NinjaGame::Stop()
{
    if (activeGame == this)
    {
        Actor::SetPointsCallback(nullptr);
        activeGame = nullptr;
    }

    player.Reset();
    scene = nullptr;
    gameOn = false;
}

void NinjaGame::Update(float dt, const GameInput& input)
{
    ZoneScoped;

    assert(scene);

    UpdateGame(dt, input);
    if (player)
        player->SetControls(input.controls);
    UpdateCamera();

    Audio::SetListenerTransform(camera.WorldPosition(), camera.WorldRotation());
}

bool NinjaGame::Save(Stream& dest)
{
    assert(scene);

    // Save game state to scene extra data
    JSONValue saveData;
    saveData["score"] = score;
    saveData["incrementCounter"] = incrementCounter;
    saveData["maxEnemies"] = maxEnemies;
    Ninja::SaveAIData(saveData);
    scene->SetData(saveData);

    return scene->SaveJSON(dest);
}

bool NinjaGame::Load(Stream& src)
{
    assert(scene);

    if (!scene->LoadJSON(src))
        return false;

    // Load game state from scene extra data
    const JSONValue& loadData = scene->Data();
    score = (int)loadData["score"].GetNumber();
    incrementCounter = (int)loadData["incrementCounter"].GetNumber();
    maxEnemies = (int)loadData["maxEnemies"].GetNumber();
    Ninja::LoadAIData(loadData);

    // Reacquire player if exists
    player = FindPlayer();
    return true;
}

void NinjaGame::CreateLevel(Scene* scene)
{
    Node* dirLightNode = scene->CreateNode();
    dirLightNode->SetDirection(Vector3(-1.0f, -1.0f, 1.0f));
    Light* dirLight = dirLightNode->CreateComponent<Light>();
    dirLight->SetLightType(LIGHT_DIRECTIONAL);
    dirLight->SetCastShadows(true);
    dirLight->SetShadowMinView(5.0f);
    dirLight->SetShadowSplitDistance(10.0f);
    dirLight->SetShadowMaxDistance(50.0f);

    LightEnvironment* env = scene->GetLightEnvironment();
    env->SetFogStart(50.0f);
    env->SetFogEnd(150.0f);
    env->SetFogColor(Color(0.2f, 0.2f, 0.7f));
    env->SetAmbientColor(Color(0.2f, 0.2f, 0.7f));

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
}

Ninja* NinjaGame::FindPlayer() const
{
    Node* playerNode = scene->FindNode("Player");
    return playerNode ? playerNode->GetComponent<Ninja>() : nullptr;
}

Ninja* NinjaGame::SpawnNinja(const Vector3& position, const Quaternion& rotation, int side)
{
    Node* ninjaNode = scene->CreateNode();
    ninjaNode->SetTransform(position, rotation);
    Ninja* ninja = ninjaNode->CreateComponent<Ninja>();
    ninja->SetSide(side);
    ninja->SetMaxHealth(side == SIDE_PLAYER ? PLAYER_NINJA_HEALTH : ENEMY_NINJA_HEALTH);
    return ninja;
}

void NinjaGame::NewGame()
{
    // Clear all existing actors (immediate remove) when a new game begins
    std::vector<Actor*> allActors = scene->FindComponents<Actor>();
    for (Actor* actor : allActors)
        actor->Remove(true);

    ResetGame();
}

void NinjaGame::ResetGame()
{
    player = FindPlayer();
    if (!player)
    {
        player = SpawnNinja(PLAYER_SPAWN_POSITION, Quaternion::IDENTITY, SIDE_PLAYER);
        player->GetNode()->SetName("Player"); // To re-find after load game
    }
    else
    {
        // Player placed in the scene editor
        player->SetSide(SIDE_PLAYER);
        player->SetMaxHealth(PLAYER_NINJA_HEALTH);
    }

    Ninja::ResetAI();
    gameOn = true;
    score = 0;
    maxEnemies = INITIAL_MAX_ENEMIES;
    incrementCounter = 0;
    enemySpawnTimer = 0.0f;
    powerupSpawnTimer = 0.0f;
}

void NinjaGame::SpawnObjects(float dt)
{
    ZoneScoped;

    // Spawn powerups
    powerupSpawnTimer += dt;
    if (powerupSpawnTimer >= POWERUP_SPAWN_INTERVAL)
    {
        powerupSpawnTimer = 0.0f;
        
        // Check combined amount of crates & potions
        int numPowerups = 0;
        for (Actor* actor : scene->FindComponents<Actor>())
        {
            uint32_t typeId = actor->TypeId();
            if (typeId == SnowCrate::TypeIdStatic() || typeId == Potion::TypeIdStatic())
                ++numPowerups;
        }
        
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
        for (Ninja* ninja : scene->FindComponents<Ninja>())
        {
            if (ninja->Side() == SIDE_ENEMY)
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

void NinjaGame::HandlePoints(int points, int damageSide, bool kill)
{
    if (activeGame)
        activeGame->AddPoints(points, damageSide, kill);
}

void NinjaGame::AddPoints(int points, int damageSide, bool kill)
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

void NinjaGame::UpdateGame(float dt, const GameInput& input)
{
    // End game when player ninja no longer exists
    if (!player)
        gameOn = false;

    if (gameOn)
    {
        if (!paused)
            SpawnObjects(dt);
        if (input.pausePressed)
            paused = !paused;
    }
    else
    {
        if (input.restartPressed)
            NewGame();
    }
}

void NinjaGame::UpdateCamera()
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

void NinjaGame::DrawHUD(ImDrawList* list, const ImVec2& position, const ImVec2& size)
{
    ZoneScoped;

    hiscore = Max(hiscore, score);

    float width = size.x;
    float height = size.y;
    float scale = height / HUD_REFERENCE_HEIGHT;
    float fontSize = HUD_FONT_SIZE * scale;
    float margin = HUD_TEXT_MARGIN * scale;

    // Score & hiscore
    std::string scoreStr = "Score " + std::to_string(score);
    list->AddText(hudFont, fontSize, ImVec2(position.x + margin, position.y + margin), HUD_TEXT_COLOR, scoreStr.c_str());
    std::string hiscoreStr = "Hiscore " + std::to_string(hiscore);
    ImVec2 hiscoreSize = hudFont->CalcTextSizeA(fontSize, M_MAX_FLOAT, 0.0f, hiscoreStr.c_str());
    list->AddText(hudFont, fontSize, ImVec2(position.x + width - hiscoreSize.x - margin, position.y + margin), HUD_TEXT_COLOR, hiscoreStr.c_str());

    // Health meter
    {
        float barWidth = HUD_HEALTHBAR_WIDTH * scale;
        float barHeight = HUD_HEALTHBAR_HEIGHT * scale;
        float border = HUD_HEALTHBAR_BORDER * scale;
        ImVec2 barMin(position.x + (width - barWidth) * 0.5f, position.y + HUD_HEALTHBAR_TOP * scale);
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
    ImVec2 sightMin(position.x + (width - sightSize) * 0.5f, position.y + (height - sightSize) * 0.5f);
    list->AddImage(ToTextureID(sightTexture), sightMin, ImVec2(sightMin.x + sightSize, sightMin.y + sightSize));

    if (!player)
    {
        static const char* restartMsg = "Press Fire or Jump to restart!";
        ImVec2 msgSize = hudFont->CalcTextSizeA(fontSize, M_MAX_FLOAT, 0.0f, restartMsg);
        list->AddText(hudFont, fontSize, ImVec2(position.x + (width - msgSize.x) * 0.5f, position.y + (height - msgSize.y) * 0.5f - 2.0f * HUD_SIGHT_SIZE * scale),
            HUD_MESSAGE_COLOR, restartMsg);
    }
    else if (paused)
    {
        static const char* pauseMsg = "PAUSED";
        ImVec2 msgSize = hudFont->CalcTextSizeA(fontSize, M_MAX_FLOAT, 0.0f, pauseMsg);
        list->AddText(hudFont, fontSize, ImVec2(position.x + (width - msgSize.x) * 0.5f, position.y + (height - msgSize.y) * 0.5f - 2.0f * HUD_SIGHT_SIZE * scale),
            HUD_MESSAGE_COLOR, pauseMsg);
    }
}
