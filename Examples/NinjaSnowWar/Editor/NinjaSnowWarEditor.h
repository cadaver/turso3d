// For conditions of distribution and use, see copyright notice in License.txt

#include "../NinjaGame.h"

#include "EditorApp.h"

class Actor;

/// Scene editor with the NinjaSnowWar object types and resources available. The game can also be played inside the editor. Is activated by giving the command line options -editor to NinjaSnowWar.
class NinjaSnowWarEditor : public EditorApp
{
public:
    NinjaSnowWarEditor();

protected:
    void RegisterTypes() override;
    void InitResources() override;
    void RegisterEditors() override;
    void UninitResources() override;
    void SetupNewScene(Scene* scene) override;
    void BeginPlay(Scene* scene) override;
    void EndPlay() override;
    bool UpdatePlay(float dt) override;
    Camera* PlayCamera() override;
    void DrawPlayUI(ImDrawList* list, const ImVec2& position, const ImVec2& size) override;

private:
    void DrawActor(Actor* actor);
    void SetHealth(Actor* actor, int health);

    NinjaGame game;
};
