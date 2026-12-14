// For conditions of distribution and use, see copyright notice in License.txt

#include "NinjaSnowWarEditor.h"
#include "../Ninja.h"

#include "Audio/Audio.h"
#include "IO/FS.h"
#include "Render/Material.h"
#include "Resource/Cache.h"

NinjaSnowWarEditor::NinjaSnowWarEditor() :
    EditorApp("NinjaSnowWar Editor")
{
}

void NinjaSnowWarEditor::RegisterTypes()
{
    RegisterGameObjects();
}

void NinjaSnowWarEditor::InitResources()
{
    EditorApp::InitResources();
    Cache::AddSearchDir(FS::ExecutableDir() + "Data/NinjaSnowWar");
    Material::SetGlobalShaderDefines("", "HQSHADOW");
    Audio::SetDefaultAttenuation(2.0f, FLT_MAX, 0.33f);
    game.LoadResources();
}

void NinjaSnowWarEditor::RegisterEditors()
{
    std::vector<std::string> layerNames { "Actors", "World" };
    inspector.SetFlagNames(TYPEID_RIGIDBODY, "collisionLayer", layerNames);
    inspector.SetFlagNames(TYPEID_RIGIDBODY, "collisionMask", layerNames);
    inspector.SetNodeReference(TYPEID_NINJA, "target", TYPEID_NINJA);

    for (uint32_t typeId : { TYPEID_NINJA, TYPEID_SNOWCRATE })
        inspector.SetObjectEditor(typeId, [this](Serializable* target) { DrawActor(static_cast<Actor*>(target)); });
}

void NinjaSnowWarEditor::UninitResources()
{
    game.FreeResources();
}

void NinjaSnowWarEditor::SetupNewScene(Scene* scene)
{
    NinjaGame::CreateLevel(scene);
}

void NinjaSnowWarEditor::BeginPlay(Scene* scene)
{
    game.Start(scene);
}

void NinjaSnowWarEditor::EndPlay()
{
    game.Stop();
}

bool NinjaSnowWarEditor::UpdatePlay(float dt)
{
    game.Update(dt, HasGameInput() ? GameInput::Read() : GameInput());
    return !game.IsPaused();
}

Camera* NinjaSnowWarEditor::PlayCamera()
{
    return game.GetCamera();
}

void NinjaSnowWarEditor::DrawPlayUI(ImDrawList* list, const ImVec2& position, const ImVec2& size)
{
    game.DrawHUD(list, position, size);
}

void NinjaSnowWarEditor::DrawActor(Actor* actor)
{
    std::string text = std::to_string(actor->Health()) + " / " + std::to_string(actor->MaxHealth());
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.15f, 0.5f, 0.2f, 1.0f));
    ImGui::ProgressBar(actor->MaxHealth() > 0 ? (float)actor->Health() / actor->MaxHealth() : 0.0f, ImVec2(-1.0f, 0.0f), text.c_str());
    ImGui::PopStyleColor();

    // Change the health through the document, so that it can be undone
    if (ImGui::Button("Restore health"))
        SetHealth(actor, actor->MaxHealth());
    ImGui::SameLine();
    if (ImGui::Button("Kill"))
        SetHealth(actor, 0);

    inspector.DrawAttributes(actor);
}

void NinjaSnowWarEditor::SetHealth(Actor* actor, int health)
{
    document.SetAttribute(actor, actor->FindAttribute("health"), &health);
}

