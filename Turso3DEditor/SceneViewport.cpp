// For conditions of distribution and use, see copyright notice in License.txt

#include "EditorSettings.h"
#include "SceneDocument.h"
#include "SceneViewport.h"
#include "Gfx/Gfx.h"
#include "Input/Input.h"
#include "Math/Ray.h"
#include "Render/Drawable.h"
#include "Render/Material.h"
#include "Render/Octree.h"
#include "Render/ViewRenderer.h"
#include "Scene/Node.h"
#include "UI/UI.h"

#include <SDL3/SDL.h>
#include <cmath>

static const int MIN_VIEW_SIZE = 8;
static const int GRID_SIZE = 250;
static const float MARKER_RADIUS = 6.0f;
static const float MARKER_PICK_RADIUS = 9.0f;
static const float MAX_GROUND_DISTANCE = 200.0f;
static const float DEFAULT_DROP_DISTANCE = 10.0f;
static const float LOOK_SENSITIVITY = 0.15f;
static const float DEFAULT_MOVE_SPEED = 10.0f;
static const float FAST_MOVE_MULTIPLIER = 5.0f;
static const float WHEEL_MOVE_TIME = 0.1f;
static const float PAN_TIME = 0.002f;
static const float CAMERA_FAR_CLIP = 1000.0f;
static const Vector3 DEFAULT_CAMERA_POSITION(0.0f, 5.0f, -15.0f);
static const float DEFAULT_CAMERA_PITCH = 15.0f;

// The scene texture's alpha channel is not meaningful, so disable blending while drawing it
static void SetOpaqueBlend(const ImDrawList*, const ImDrawCmd*)
{
    Gfx::SetRenderState(BLEND_REPLACE, CULL_NONE, CMP_ALWAYS, true, false);
}

static void SetAlphaBlend(const ImDrawList*, const ImDrawCmd*)
{
    Gfx::SetRenderState(BLEND_ALPHA, CULL_NONE, CMP_ALWAYS, true, false);
}

SceneViewport::SceneViewport(SceneDocument& document_) :
    showGrid(true),
    showOcclusionDebug(false),
    showShadowDebug(false),
    document(document_),
    gameCamera(nullptr),
    gameViewPressed(false),
    dropPosition(Vector3::ZERO),
    dropGeometry(M_MAX_UINT),
    gizmo(document_),
    moveSpeed(DEFAULT_MOVE_SPEED),
    settingsMoveSpeed(DEFAULT_MOVE_SPEED),
    useShadows(true),
    useOcclusion(true),
    cascadeSize(1024),
    atlasSize(2048),
    flying(false),
    panning(false),
    position(0.0f, 0.0f),
    size(0.0f, 0.0f),
    pixelSize(IntVector2::ZERO)
{
    camera.SetFarClip(CAMERA_FAR_CLIP);
    Reset();
}

SceneViewport::~SceneViewport()
{
}

void SceneViewport::Init()
{
    shadowMap.Init(cascadeSize, atlasSize, FMT_D16);
    colorTexture = Texture::Allocate();
    depthTexture = Texture::Allocate();
    renderer = new ViewRenderer();
}

void SceneViewport::ApplySettings(const EditorSettings& settings)
{
    useShadows = settings.shadows > SHADOWS_OFF;
    useOcclusion = settings.occlusion;
    Material::SetGlobalShaderDefines("", settings.shadows > SHADOWS_LOW ? "HQSHADOW" : "");

    if (settings.moveSpeed != settingsMoveSpeed)
        moveSpeed = settingsMoveSpeed = settings.moveSpeed;

    if (settings.cascadeSize != cascadeSize || settings.atlasSize != atlasSize)
    {
        cascadeSize = settings.cascadeSize;
        atlasSize = settings.atlasSize;
        // Before Init() only store the sizes
        if (colorTexture)
            shadowMap.Init(cascadeSize, atlasSize, FMT_D16);
    }
}

void SceneViewport::Reset()
{
    yaw = 0.0f;
    pitch = DEFAULT_CAMERA_PITCH;
    camera.SetWorldTransform(DEFAULT_CAMERA_POSITION, Quaternion(pitch, yaw, 0.0f));
    ResetScene();
}

void SceneViewport::ResetScene()
{
    view.ResetLastBounds();
}

bool SceneViewport::Draw(float dt)
{
    gameViewPressed = false;
    drop = AssetDrop();

    DrawToolbar();

    position = ImGui::GetCursorScreenPos();
    size = ImGui::GetContentRegionAvail();
    ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    pixelSize = IntVector2((int)(size.x * scale.x), (int)(size.y * scale.y));
    if (pixelSize.x < MIN_VIEW_SIZE || pixelSize.y < MIN_VIEW_SIZE)
    {
        pixelSize = IntVector2::ZERO;
        return false;
    }

    camera.SetAspectRatio((float)pixelSize.x / (float)pixelSize.y);
    if (gameCamera)
        gameCamera->SetAspectRatio(camera.AspectRatio());
    UpdateBuffers();

    // Use a button to prevent the UI from handling clicks in the scene
    bool clicked = ImGui::InvisibleButton("Scene", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();
    bool activated = ImGui::IsItemActivated();
    bool selectionChanged = false;

    if (!gameCamera)
    {
        HandleDrop();
        UpdateCamera(dt, hovered);
    }

    ImDrawList* list = ImGui::GetWindowDrawList();
    ImVec2 end(position.x + size.x, position.y + size.y);

    // Framebuffer textures have bottom-left origin
    list->AddCallback(SetOpaqueBlend, nullptr);
    list->AddImage(ToTextureID(colorTexture), position, end, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    list->AddCallback(SetAlphaBlend, nullptr);

    bool pressed = activated && ImGui::IsMouseClicked(ImGuiMouseButton_Left);

    if (gameCamera)
    {
        gameViewPressed = pressed;
        return false;
    }

    DrawMarkers(list);

    bool down = active && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    bool gizmoUsed = gizmo.Update(list, camera, position, size, hovered && !IsMovingCamera(), pressed, down);

    // Select when the button is released. When it is pressed, a text field may still need to store its edited value to the old selection
    if (clicked && !gizmoUsed && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !IsMovingCamera())
    {
        const ImGuiIO& io = ImGui::GetIO();
        Node* picked = Pick(Vector2((io.MousePos.x - position.x) / size.x, (io.MousePos.y - position.y) / size.y));
        // With Shift or Ctrl add or remove a node, and keep the selection when clicking empty space
        if (io.KeyShift || io.KeyCtrl)
            document.ToggleSelection(picked);
        else
            document.Select(picked);
        selectionChanged = true;
    }

    return selectionChanged;
}

void SceneViewport::DrawRenderStats()
{
    const std::string& statsText = view.CombinedStatsString();

    float statsRowWidth = (float)size.x - 16.0f;
    ImVec2 statsPos(position.x + 8, position.y + 8);
    ImVec2 statsSize = ImGui::CalcTextSize(statsText.c_str(), 0, false, statsRowWidth);

    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(statsPos, ImVec2(statsPos.x + statsSize.x, statsPos.y + statsSize.y), IM_COL32(40, 40, 45, 128));
    list->AddText(nullptr, 0.0f, statsPos, IM_COL32(255, 255, 0, 255), statsText.c_str(), nullptr, statsRowWidth);
}

void SceneViewport::Render(bool updateScene, float dt)
{
    Scene* scene = document.GetScene();

    if (pixelSize == IntVector2::ZERO)
    {
        // Keep the game running even if there is no space to show it
        if (updateScene)
        {
            scene->Update(dt);
            scene->PostUpdate(dt);
        }
        return;
    }

    // Only update transforms to not run any logic while editing
    if (updateScene)
        scene->Update(dt);
    else
        scene->UpdateTransforms();

    Camera* viewCamera = gameCamera ? gameCamera : &camera;
    bool occlusionDebug = useOcclusion && showOcclusionDebug;
    view.Update(scene, viewCamera, useShadows ? &shadowMap : nullptr, useOcclusion ? &occlusion : nullptr, occlusionDebug);

    debug.SetView(viewCamera);
    if (!gameCamera)
        AddDebugGeometry();

    // Worker threads run physics and logic post-updates during the rendering, and finish in Gfx::Present()
    if (updateScene)
        scene->PostUpdate(dt);

    IntRect rect(0, 0, pixelSize.x, pixelSize.y);

    renderer->Render(&viewFbo, &view, &debug);

    int debugViewHeight = pixelSize.y / 4;

    if (useShadows && showShadowDebug)
        shadowMap.RenderDebug(IntRect(pixelSize.x - 3 * debugViewHeight, pixelSize.y - debugViewHeight, pixelSize.x, pixelSize.y));
    if (occlusionDebug)
    {
        float occlusionAspectRatio = (float)occlusion.Width() / (float)occlusion.Height();
        occlusion.RenderDebug(IntRect(0, pixelSize.y - debugViewHeight, (int)(occlusionAspectRatio * debugViewHeight), pixelSize.y), camera.NearClip(), camera.FarClip(), camera.IsOrthographic());
    }
}

void SceneViewport::Focus(Node* node)
{
    Focus(std::vector<Node*>{ node });
}

void SceneViewport::Focus(const std::vector<Node*>& nodes)
{
    BoundingBox bounds;
    for (Node* node : nodes)
        bounds.Merge(SceneDocument::HierarchyBounds(node));
    if (!bounds.IsDefined())
        return;

    // Back off according to the narrower of the view dimensions
    float halfAngleTan = tanf(camera.Fov() * 0.5f * M_DEGTORAD) * Min(camera.AspectRatio(), 1.0f);
    float distance = Max(bounds.HalfSize().Length(), 0.1f) / halfAngleTan + camera.NearClip();
    camera.SetWorldTransform(bounds.Center() - camera.WorldDirection() * distance, camera.WorldRotation());
}

Node* SceneViewport::Pick(const Vector2& pickPosition) const
{
    Scene* scene = document.GetScene();

    // Markers are drawn on top, so test them first
    Node* closest = nullptr;
    float closestDistance = MARKER_PICK_RADIUS;

    for (size_t i = 1; i < scene->nodes.size(); ++i)
    {
        Vector2 markerPosition;
        if (HasMarker(scene, i) && Project(scene->nodes[i]->WorldPosition(), markerPosition))
        {
            Vector2 delta((markerPosition.x - pickPosition.x) * size.x, (markerPosition.y - pickPosition.y) * size.y);
            if (delta.Length() < closestDistance)
            {
                closestDistance = delta.Length();
                closest = scene->nodes[i];
            }
        }
    }

    if (closest)
        return closest;

    RaycastResult result = scene->GetOctree()->RaycastSingle(camera.ScreenRay(pickPosition.x, pickPosition.y), camera.FarClip(), true);
    closest = result.drawable ? result.drawable->GetNode() : nullptr;

    // Temporary nodes are not editable, choose the node that owns them instead
    while (closest && closest->IsTemporary())
        closest = closest->Parent();

    return closest;
}

Vector3 SceneViewport::SurfacePosition(const Vector2& surfacePosition) const
{
    Ray ray = camera.ScreenRay(surfacePosition.x, surfacePosition.y);
    RaycastResult result = document.GetScene()->GetOctree()->RaycastSingle(ray, camera.FarClip(), true);
    if (result.drawable)
        return result.position;

    float groundDistance = ray.direction.y < 0.0f ? -ray.origin.y / ray.direction.y : -1.0f;
    return ray.origin + ray.direction * (groundDistance > 0.0f && groundDistance < MAX_GROUND_DISTANCE ? groundDistance : DEFAULT_DROP_DISTANCE);
}

bool SceneViewport::Project(const Vector3& worldPosition, Vector2& dest) const
{
    if ((worldPosition - camera.WorldPosition()).DotProduct(camera.WorldDirection()) <= camera.NearClip())
        return false;

    dest = camera.WorldToScreenPoint(worldPosition);
    return dest.x >= 0.0f && dest.x <= 1.0f && dest.y >= 0.0f && dest.y <= 1.0f;
}

void SceneViewport::HandleDrop()
{
    ResourceRef asset = DraggedAsset();
    if (asset.typeId != TYPEID_MODEL && asset.typeId != TYPEID_GLTFFILE && asset.typeId != TYPEID_MATERIAL && asset.typeId != TYPEID_SCENE && asset.typeId != TYPEID_NODE)
        return;

    ImVec2 mousePos = ImGui::GetIO().MousePos;
    Vector2 mousePosition((mousePos.x - position.x) / size.x, (mousePos.y - position.y) / size.y);
    if (!AcceptAssetDrop())
        return;

    drop.asset = asset;
    dropPosition = SurfacePosition(mousePosition);
    dropGeometry = M_MAX_UINT;

    if (asset.typeId == TYPEID_MATERIAL)
    {
        RaycastResult result = document.GetScene()->GetOctree()->RaycastSingle(camera.ScreenRay(mousePosition.x, mousePosition.y), camera.FarClip(), true);
        if (result.drawable)
        {
            drop.nodeId = result.drawable->GetNode()->Id();
            // Animated models return the bone instead
            if (result.drawable->TypeId() == TYPEID_STATICMODEL)
                dropGeometry = result.subObject;
        }
    }
    else if (gizmo.snap && gizmo.moveStep > 0.0f)
    {
        dropPosition.x = roundf(dropPosition.x / gizmo.moveStep) * gizmo.moveStep;
        dropPosition.z = roundf(dropPosition.z / gizmo.moveStep) * gizmo.moveStep;
    }
}

void SceneViewport::DrawToolbar()
{
    ImGui::BeginDisabled(gameCamera != nullptr);

    auto modeButton = [this](const char* label, GizmoMode mode, const char* tooltip)
    {
        if (ImGui::RadioButton(label, gizmo.mode == mode) && !gizmo.IsDragging())
            gizmo.mode = mode;
        ImGui::SetItemTooltip("%s", tooltip);
        ImGui::SameLine();
    };

    modeButton("Move", GIZMO_MOVE, "W");
    modeButton("Rotate", GIZMO_ROTATE, "E");
    modeButton("Scale", GIZMO_SCALE, "R");

    ImGui::SameLine(0.0f, 3.0f * ImGui::GetStyle().ItemSpacing.x);
    ImGui::BeginDisabled(gizmo.mode == GIZMO_SCALE);
    bool localSpace = gizmo.localSpace || gizmo.mode == GIZMO_SCALE;
    if (ImGui::Checkbox("Local axes", &localSpace))
        gizmo.localSpace = localSpace;
    ImGui::SetItemTooltip("X");
    ImGui::EndDisabled();

    ImGui::SameLine(0.0f, 3.0f * ImGui::GetStyle().ItemSpacing.x);
    ImGui::Checkbox("Snap", &gizmo.snap);
    ImGui::SetItemTooltip("Hold Ctrl to reverse temporarily");

    float& step = gizmo.mode == GIZMO_MOVE ? gizmo.moveStep : (gizmo.mode == GIZMO_ROTATE ? gizmo.rotateStep : gizmo.scaleStep);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
    if (ImGui::InputFloat("##step", &step, 0.0f, 0.0f, "%g"))
        step = Max(step, 0.0f);
    ImGui::SetItemTooltip("Snap step");

    ImGui::EndDisabled();
}

void SceneViewport::UpdateBuffers()
{
    if (colorTexture->Size2D() == pixelSize)
        return;

    colorTexture->Define(TEX_2D, pixelSize, FMT_RGBA8);
    colorTexture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
    depthTexture->Define(TEX_2D, pixelSize, FMT_D32);
    depthTexture->DefineSampler(FILTER_BILINEAR, ADDRESS_CLAMP);
    viewFbo.Define(colorTexture, depthTexture);
}

void SceneViewport::UpdateCamera(float dt, bool hovered)
{
    if (hovered && !IsMovingCamera())
    {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            flying = true;
        else if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
            panning = true;

        if (IsMovingCamera())
            Input::SetMouseRelative(true);
    }

    // Use the input subsystem for the button state, as it also resets when focus is lost
    if ((flying && !Input::MouseButtonDown(SDL_BUTTON_RIGHT)) || (panning && !Input::MouseButtonDown(SDL_BUTTON_MIDDLE)))
    {
        flying = panning = false;
        Input::SetMouseRelative(false);
    }

    Vector3 cameraPosition = camera.WorldPosition();
    Quaternion rotation = camera.WorldRotation();
    float wheel = (float)Input::MouseWheel().y;

    if (flying)
    {
        // Mouse wheel adjusts speed while flying
        if (wheel != 0.0f)
            moveSpeed = Clamp(moveSpeed * powf(1.2f, wheel), 0.1f, 1000.0f);

        yaw += Input::MouseMove().x * LOOK_SENSITIVITY;
        pitch = Clamp(pitch + Input::MouseMove().y * LOOK_SENSITIVITY, -90.0f, 90.0f);
        rotation = Quaternion(pitch, yaw, 0.0f);

        Vector3 move = Vector3::ZERO;
        if (Input::KeyDown(SDLK_W))
            move += Vector3::FORWARD;
        if (Input::KeyDown(SDLK_S))
            move += Vector3::BACK;
        if (Input::KeyDown(SDLK_A))
            move += Vector3::LEFT;
        if (Input::KeyDown(SDLK_D))
            move += Vector3::RIGHT;
        if (Input::KeyDown(SDLK_E))
            move += Vector3::UP;
        if (Input::KeyDown(SDLK_Q))
            move += Vector3::DOWN;

        float speed = moveSpeed * (Input::KeyDown(SDLK_LSHIFT) ? FAST_MOVE_MULTIPLIER : 1.0f);
        cameraPosition += rotation * move * speed * dt;
    }
    else if (panning)
    {
        Vector3 move((float)-Input::MouseMove().x, (float)Input::MouseMove().y, 0.0f);
        cameraPosition += rotation * move * moveSpeed * PAN_TIME;
    }
    else if (hovered && wheel != 0.0f)
        cameraPosition += rotation * Vector3::FORWARD * wheel * moveSpeed * WHEEL_MOVE_TIME;

    camera.SetWorldTransform(cameraPosition, rotation);
}

void SceneViewport::DrawMarkers(ImDrawList* list) const
{
    Scene* scene = document.GetScene();

    list->PushClipRect(position, ImVec2(position.x + size.x, position.y + size.y), true);

    for (size_t i = 1; i < scene->nodes.size(); ++i)
    {
        Vector2 markerPosition;
        if (!HasMarker(scene, i) || !Project(scene->nodes[i]->WorldPosition(), markerPosition))
            continue;

        ImU32 color = scene->drawables[i] ? IM_COL32(255, 255, 128, 255) : IM_COL32(128, 200, 255, 255);
        if (document.IsSelected(scene->nodes[i]))
            color = IM_COL32(255, 160, 0, 255);

        ImVec2 center(position.x + markerPosition.x * size.x, position.y + markerPosition.y * size.y);
        list->AddCircleFilled(center, MARKER_RADIUS, color);
        list->AddCircle(center, MARKER_RADIUS, IM_COL32(0, 0, 0, 255));
    }

    list->PopClipRect();
}

void SceneViewport::AddDebugGeometry()
{
    if (useOcclusion && showOcclusionDebug)
        occlusion.RenderOccluderDebug(&debug, view.OccludedBounds());

    if (showGrid)
    {
        Vector3 cameraPosition = camera.WorldPosition();
        IntVector3 intPosition((int)cameraPosition.x, (int)cameraPosition.y, (int)cameraPosition.z);
        intPosition.y = abs(intPosition.y);
        int multiplier = 1;
        int halfGridSize = GRID_SIZE / 2;
        Color gridColor(0.4f, 0.4f, 0.4f);
        Color hiresGridColor = gridColor;
        hiresGridColor.a = (30 - intPosition.y) / 45.0f;

        while (intPosition.y >= 30)
        {
            multiplier *= 10;
            intPosition /= 10;
            halfGridSize /= 10;
        }

        for (int z = intPosition.z - halfGridSize; z <= intPosition.z + halfGridSize; ++z)
        {
            Color color = z ? gridColor : Color(1.0f, 0.3f, 0.3f);
            if (multiplier == 1 && z % 10)
                color = hiresGridColor;

            float offset = (float)z * multiplier;
            debug.AddLine(Vector3((float)(intPosition.x - halfGridSize) * multiplier, 0.0f, offset), Vector3((float)(intPosition.x + halfGridSize) * multiplier, 0.0f, offset), color);
        }
        for (int x = intPosition.x - halfGridSize; x <= intPosition.x + halfGridSize; ++x)
        {
            Color color = x ? gridColor : Color(1.0f, 0.3f, 0.3f);
            if (multiplier == 1 && x % 10)
                color = hiresGridColor;

            float offset = (float)x * multiplier;
            debug.AddLine(Vector3(offset, 0.0f, (float)(intPosition.z - halfGridSize) * multiplier), Vector3(offset, 0.0f, (float)(intPosition.z + halfGridSize) * multiplier), color);
        }
    }

    for (Node* selection : document.SelectedNodes())
    {
        Drawable* drawable = static_cast<Drawable*>(document.GetScene()->drawables[selection->Id()].Get());
        if (drawable)
        {
            if (drawable->TypeId() == TYPEID_LIGHT)
                drawable->RenderDebug(&debug);
            else
                debug.AddBoundingBox(drawable->WorldBounds(), Color(1.0f, 0.6f, 0.0f), false);
        }
    }
}

bool SceneViewport::HasMarker(Scene* scene, size_t id)
{
    if (!scene->nodes[id] || scene->nodes[id]->IsTemporary())
        return false;

    if (scene->drawables[id])
        return scene->drawables[id]->TypeId() == TYPEID_LIGHT;

    return scene->logics[id] || scene->physicals[id];
}
