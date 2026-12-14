// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Ninja.h"
#include "Render/Camera.h"

#include <imgui.h>

class Scene;
class Stream;
class Texture;

/// Player input for one frame of the game. Leave default-constructed when the game should not receive input.
struct GameInput
{
    GameInput() :
        pausePressed(false),
        restartPressed(false)
    {
    }

    /// Fill from the Input subsystem.
    static GameInput Read();

    Controls controls;
    bool pausePressed;
    bool restartPressed;
};

/// Register the game's object types. Call after RegisterObjects().
void RegisterGameObjects();

/// NinjaSnowWar game rules, operating on a scene owned by the application. Only one game can be started at a time.
class NinjaGame
{
public:
    NinjaGame();
    ~NinjaGame();

    /// Load the HUD resources. Call after graphics and the resource search dirs have been initialized.
    void LoadResources();
    /// Free the HUD resources. Call before uninitializing the resource cache and graphics.
    void FreeResources();

    /// Start a new game in a scene. Actors that already exist in the scene are included in the game, and the player is spawned if not found.
    void Start(Scene* scene);
    /// Stop the game. Does not modify the scene. Should be called before destroying the scene.
    void Stop();
    /// Update game rules, player controls and camera. Call before the scene update, which should be skipped while the game is paused.
    void Update(float dt, const GameInput& input);
    /// Draw the HUD to a rectangle given in UI coordinates.
    void DrawHUD(ImDrawList* list, const ImVec2& position, const ImVec2& size);

    /// Save the scene and game state as JSON.
    bool Save(Stream& dest);
    /// Load the scene and game state from JSON.
    bool Load(Stream& src);

    bool IsPaused() const { return paused; }
    /// Return the player camera. The aspect ratio should be set by the application.
    Camera* GetCamera() { return &camera; }

    /// Create the static level content to an empty scene.
    static void CreateLevel(Scene* scene);

private:
    Ninja* FindPlayer() const;
    Ninja* SpawnNinja(const Vector3& position, const Quaternion& rotation, int side);
    void NewGame();
    void ResetGame();
    void SpawnObjects(float dt);
    void AddPoints(int points, int damageSide, bool kill);
    void UpdateGame(float dt, const GameInput& input);
    void UpdateCamera();

    static void HandlePoints(int points, int damageSide, bool kill);

    Scene* scene;
    Camera camera;
    WeakPtr<Ninja> player;
    RefPtr<Texture> sightTexture;
    RefPtr<Texture> healthBarBorderTexture;
    RefPtr<Texture> healthBarInsideTexture;
    ImFont* hudFont;
    bool gameOn;
    bool paused;
    int score;
    int hiscore;
    int maxEnemies;
    int incrementCounter;
    float enemySpawnTimer;
    float powerupSpawnTimer;
};
