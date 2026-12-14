// For conditions of distribution and use, see copyright notice in License.txt

#include "AssetTools.h"
#include "AssetUtils.h"
#include "SceneDocument.h"
#include "ToolDialogs.h"
#include "IO/File.h"
#include "IO/FS.h"
#include "IO/StringUtils.h"
#include "Render/Geometry.h"
#include "Render/GeometryUtils.h"
#include "Render/GLTFFile.h"
#include "Render/Model.h"
#include "Render/StaticModel.h"
#include "Resource/Cache.h"
#include "Resource/ResourceRef.h"
#include "Scene/Node.h"

#include <cstring>
#include <imgui.h>

static const char* OCCLUDER_DIALOG_NAME = "Create occluder model";
static const char* EXTRACT_DIALOG_NAME = "Save GLTF resources";
static const char* SETTINGS_DIALOG_NAME = "Editor settings";
static const char* OCCLUDER_SUFFIX = "_Occluder";
static const size_t MAX_LISTED_ERRORS = 10;
static const float BUTTON_WIDTH = 120.0f;

struct OptionDesc
{
    unsigned flag;
    const char* name;
    const char* description;
};

static const OptionDesc occluderOptions[] =
{
    { GEN_LOCKBORDER, "Lock border", "Do not move vertices on the border of the mesh, which have no paired triangle." },
    { GEN_PRUNE, "Prune", "Remove disconnected parts of the mesh during simplification." },
    { GEN_REGULARIZE, "Regularize", "Produce more regular triangle sizes and shapes, at some cost to quality." },
    { GEN_REGULARIZELIGHT, "Regularize lightly", "Produce more regular triangle sizes and shapes, at a small cost to quality." },
    { GEN_PERMISSIVE, "Permissive", "Allow collapses across attribute discontinuities." },
    { GEN_PRESERVEFOLDS, "Preserve folds", "Experimental: try to preserve fold lines between opposite-facing triangles." },
    { GEN_ERRORABSOLUTE, "Absolute error", "The error limit is in model units instead of relative to the model size." },
    { GEN_SPARSE, "Sparse", "Faster when the chosen geometries are a small part of the model. The error becomes relative to their size." },
    { GEN_ERRORCLAMPED, "Clamp error", "Experimental: clamp attribute error to the scale of the position error." }
};

/// Return the part of a resource name after the GLTF file name, or the file name without extension otherwise.
static std::string SubNameOf(const std::string& resourceName)
{
    size_t pos = resourceName.find('#');
    return pos != std::string::npos ? resourceName.substr(pos + 1) : FS::FileName(resourceName);
}

static int NumTriangles(Model* model)
{
    int ret = 0;
    for (size_t i = 0; i < model->NumGeometries(); ++i)
    {
        Geometry* geometry = model->GetGeometry(i, 0);
        if (geometry)
            ret += (int)(geometry->drawCount / 3);
    }
    return ret;
}

static void HelpTooltip(const char* text)
{
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        ImGui::SetTooltip("%s", text);
}

OccluderDialog::OccluderDialog(SceneDocument& document_) :
    document(document_),
    openRequested(false),
    nodeId(0),
    sourceTriangles(0),
    targetTriangles(0),
    relativeError(0.05f),
    geometryMask(0xffffffffffffffffULL),
    options(0)
{
}

bool OccluderDialog::IsSuitable(Node* node)
{
    StaticModel* staticModel = node ? node->GetComponent<StaticModel>() : nullptr;
    return staticModel && staticModel->GetModel() && !staticModel->GetModel()->Name().empty();
}

bool OccluderDialog::Open(Node* node)
{
    if (!IsSuitable(node))
        return false;

    StaticModel* staticModel = node->GetComponent<StaticModel>();
    Model* model = staticModel->GetModel();

    nodeId = node->Id();
    modelName = model->Name();
    outputPath = DerivedModelPath(modelName, OCCLUDER_SUFFIX);
    sourceTriangles = NumTriangles(model);
    targetTriangles = Max(sourceTriangles / 10, Min(sourceTriangles, 12));
    geometryMask = 0xffffffffffffffffULL;
    result.clear();

    ResourceRefList materials;
    Attribute* attr = staticModel->FindAttribute("materials");
    if (attr)
        attr->ToValue(staticModel, &materials);

    geometryNames.clear();
    for (size_t i = 0; i < model->NumGeometries(); ++i)
    {
        std::string name = i < materials.names.size() ? SubNameOf(materials.names[i]) : std::string();
        geometryNames.push_back(std::to_string(i) + (name.empty() ? std::string() : ": " + name));
    }

    openRequested = true;
    return true;
}

void OccluderDialog::Draw(const MessageFunction& showMessage)
{
    if (openRequested)
    {
        ImGui::OpenPopup(OCCLUDER_DIALOG_NAME);
        openRequested = false;
    }

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(OCCLUDER_DIALOG_NAME, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;

    StaticModel* staticModel = Target();
    if (!staticModel)
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }

    ImGui::Text("Model: %s, %d triangles", modelName.c_str(), sourceTriangles);
    if (outputPath.empty())
        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.3f, 1.0f), "The model's file was not found, so the occluder model can not be saved");
    else
        ImGui::Text("Save to: %s%s", outputPath.c_str(), FS::FileExists(outputPath) ? " (replaces the existing file)" : "");
    ImGui::Spacing();

    ImGui::SetNextItemWidth(300.0f);
    ImGui::SliderInt("Target triangles", &targetTriangles, 1, Max(sourceTriangles, 1), "%d", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    HelpTooltip("Simplification stops when this is reached, or the error limit would be exceeded.");
    ImGui::SetNextItemWidth(300.0f);
    ImGui::SliderFloat("Error limit", &relativeError, 0.0001f, 1.0f, "%.4f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    HelpTooltip("How much the shape may change, relative to the model size unless the absolute error option is used.");

    if (geometryNames.size() > 1)
    {
        ImGui::SeparatorText("Geometries");
        for (size_t i = 0; i < geometryNames.size() && i < 64; ++i)
        {
            // The highest bit includes all the rest
            uint64_t bit = 1ULL << i;
            std::string label = geometryNames[i];
            if (i == 63 && geometryNames.size() > 64)
                label += " and the remaining " + std::to_string(geometryNames.size() - 64);

            bool enabled = (geometryMask & bit) != 0;
            if (ImGui::Checkbox(label.c_str(), &enabled))
                geometryMask = enabled ? geometryMask | bit : geometryMask & ~bit;
        }
    }

    ImGui::SeparatorText("Options");
    for (size_t i = 0; i < sizeof occluderOptions / sizeof occluderOptions[0]; ++i)
    {
        if (i % 2)
            ImGui::SameLine(180.0f);
        ImGui::CheckboxFlags(occluderOptions[i].name, &options, occluderOptions[i].flag);
        HelpTooltip(occluderOptions[i].description);
    }

    ImGui::Spacing();
    if (result.length())
        ImGui::TextUnformatted(result.c_str());
    ImGui::Spacing();

    if (ImGui::Button("Test", ImVec2(BUTTON_WIDTH, 0.0f)))
    {
        RefPtr<Model> model = Generate(staticModel);
        result = model ? FormatString("Result: %d triangles", NumTriangles(model)) : std::string("Could not generate. The model may lack CPU-side geometry data");
    }
    HelpTooltip("Generate without saving, to see the resulting triangle count.");
    ImGui::SameLine();
    ImGui::BeginDisabled(outputPath.empty());
    if (ImGui::Button("Create", ImVec2(BUTTON_WIDTH, 0.0f)) && Create(staticModel, showMessage))
        ImGui::CloseCurrentPopup();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(BUTTON_WIDTH, 0.0f)))
        ImGui::CloseCurrentPopup();

    ImGui::EndPopup();
}

StaticModel* OccluderDialog::Target() const
{
    Scene* scene = document.GetScene();
    Node* node = scene ? scene->GetNode(nodeId) : nullptr;
    StaticModel* staticModel = node ? node->GetComponent<StaticModel>() : nullptr;
    return staticModel && staticModel->GetModel() && staticModel->GetModel()->Name() == modelName ? staticModel : nullptr;
}

RefPtr<Model> OccluderDialog::Generate(StaticModel* staticModel) const
{
    return GenerateOccluderModel(staticModel->GetModel(), (uint32_t)targetTriangles * 3, geometryMask, relativeError, (uint16_t)options);
}

bool OccluderDialog::Create(StaticModel* staticModel, const MessageFunction& showMessage)
{
    RefPtr<Model> model = Generate(staticModel);
    if (!model)
    {
        result = "Could not generate. The model may lack CPU-side geometry data";
        return false;
    }

    {
        File file(outputPath, FILE_WRITE);
        if (!file.IsOpen() || !model->Save(file))
        {
            result = "Could not save to " + outputPath;
            return false;
        }
    }

    // Replace a previously generated model in the cache, so that it is used when assigning the reference
    std::string resourceName = ResourceNameFromPath(outputPath);
    model->SetName(resourceName);
    Cache::Store(model);

    document.CommitEdit();
    document.BeginEdit("Create occluder model", staticModel);
    staticModel->SetOccluderModel(model);
    staticModel->SetOccluder(true);
    document.CommitEdit();

    showMessage(FormatString("Saved %s with %d triangles, and assigned it as the occluder model.", resourceName.c_str(), NumTriangles(model)));
    return true;
}

/// Combo box for a power of two shadow map size. Return true if changed.
static bool ShadowMapSizeCombo(const char* label, int& size)
{
    bool changed = false;
    ImGui::SetNextItemWidth(BUTTON_WIDTH);
    if (ImGui::BeginCombo(label, std::to_string(size).c_str()))
    {
        for (int option = EditorSettings::MIN_SHADOW_MAP_SIZE; option <= EditorSettings::MAX_SHADOW_MAP_SIZE; option *= 2)
        {
            if (ImGui::Selectable(std::to_string(option).c_str(), option == size) && option != size)
            {
                size = option;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

SettingsDialog::SettingsDialog() :
    openRequested(false)
{
}

void SettingsDialog::Open(const EditorSettings& settings)
{
    original = settings;
    openRequested = true;
}

SettingsDialog::Result SettingsDialog::Draw(EditorSettings& settings)
{
    if (openRequested)
    {
        ImGui::OpenPopup(SETTINGS_DIALOG_NAME);
        openRequested = false;
    }

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(SETTINGS_DIALOG_NAME, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return NONE;

    Result result = NONE;
    auto changed = [&result](bool edited)
    {
        if (edited)
            result = CHANGED;
    };

    ImGui::SeparatorText("Viewport rendering");
    changed(ImGui::Combo("Shadows", &settings.shadows, "Off\0Low\0High"));
    ImGui::BeginDisabled(!settings.shadows);
    changed(ShadowMapSizeCombo("Directional light cascade size", settings.cascadeSize));
    HelpTooltip("Size of each of the two shadow cascades of a directional light, in pixels.");
    changed(ShadowMapSizeCombo("Point and spot light atlas size", settings.atlasSize));
    HelpTooltip("Size of the texture that the shadows of point and spot lights share, in pixels.");
    ImGui::EndDisabled();
    changed(ImGui::Checkbox("Occlusion culling", &settings.occlusion));
    HelpTooltip("Skip rendering objects hidden behind occluders.");

    ImGui::SeparatorText("Camera");
    ImGui::SetNextItemWidth(BUTTON_WIDTH);
    changed(ImGui::DragFloat("Move speed", &settings.moveSpeed, 0.1f, 0.1f, 1000.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic));
    HelpTooltip("Units per second when flying with the right mouse button held. The mouse wheel adjusts the speed while flying, until the setting is changed again.");
    ImGui::SameLine();
    if (ImGui::Button("Default"))
    {
        settings.moveSpeed = EditorSettings().moveSpeed;
        result = CHANGED;
    }

    ImGui::Spacing();
    if (ImGui::Button("OK", ImVec2(BUTTON_WIDTH, 0.0f)))
    {
        ImGui::CloseCurrentPopup();
        result = ACCEPTED;
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(BUTTON_WIDTH, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        ImGui::CloseCurrentPopup();
        settings = original;
        result = CHANGED;
    }

    ImGui::EndPopup();
    return result;
}

GLTFExtractDialog::GLTFExtractDialog() :
    openRequested(false),
    models(true),
    materials(true),
    textures(true),
    animations(true),
    overwrite(false)
{
    destDir[0] = 0;
}

void GLTFExtractDialog::Open(const std::string& gltfName_)
{
    gltfName = gltfName_;
    std::string dir = DefaultExtractDir(gltfName);
    strncpy(destDir, dir.c_str(), sizeof destDir - 1);
    destDir[sizeof destDir - 1] = 0;
    openRequested = true;
}

void GLTFExtractDialog::Draw(const MessageFunction& showMessage)
{
    if (openRequested)
    {
        ImGui::OpenPopup(EXTRACT_DIALOG_NAME);
        openRequested = false;
    }

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(EXTRACT_DIALOG_NAME, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;

    GLTFFile* gltf = Cache::Load<GLTFFile>(gltfName);
    if (!gltf)
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        showMessage("Could not load " + gltfName);
        return;
    }

    ImGui::Text("GLTF file: %s", gltfName.c_str());
    ImGui::SetNextItemWidth(500.0f);
    ImGui::InputText("Directory", destDir, sizeof destDir);
    ImGui::Spacing();

    auto countOf = [](const auto& resources)
    {
        int ret = 0;
        for (const auto& resource : resources)
            ret += resource ? 1 : 0;
        return ret;
    };

    ImGui::Checkbox(FormatString("Models (%d)", countOf(gltf->Models())).c_str(), &models);
    ImGui::Checkbox(FormatString("Materials (%d)", countOf(gltf->Materials())).c_str(), &materials);
    ImGui::Checkbox(FormatString("Textures (%d)", countOf(gltf->Textures())).c_str(), &textures);
    HelpTooltip("Images inside the GLTF file are saved in their original format. Textures in external files are already separate.");
    ImGui::Checkbox(FormatString("Animations (%d)", countOf(gltf->Animations())).c_str(), &animations);
    ImGui::Checkbox("Replace existing files", &overwrite);
    HelpTooltip("Otherwise existing files are kept, and saved materials refer to the existing texture files.");
    ImGui::Spacing();

    bool anything = models || materials || textures || animations;
    ImGui::BeginDisabled(!anything || !destDir[0]);
    if (ImGui::Button("Save", ImVec2(BUTTON_WIDTH, 0.0f)))
    {
        GLTFExtractOptions extractOptions;
        extractOptions.models = models;
        extractOptions.materials = materials;
        extractOptions.textures = textures;
        extractOptions.animations = animations;
        extractOptions.overwrite = overwrite;
        GLTFExtractResult extractResult = ExtractGLTF(gltf, destDir, extractOptions);

        std::string text = FormatString("Saved %d files to %s.", (int)extractResult.numSaved, destDir);
        if (extractResult.numSkipped)
            text += FormatString(" Kept %d existing files.", (int)extractResult.numSkipped);
        for (size_t i = 0; i < extractResult.errors.size(); ++i)
        {
            if (i == MAX_LISTED_ERRORS)
            {
                text += FormatString("\n(%d more problems)", (int)(extractResult.errors.size() - i));
                break;
            }
            text += "\n" + extractResult.errors[i];
        }

        ImGui::CloseCurrentPopup();
        showMessage(text);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(BUTTON_WIDTH, 0.0f)))
        ImGui::CloseCurrentPopup();

    ImGui::EndPopup();
}
