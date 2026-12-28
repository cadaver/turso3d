// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "AssetUtils.h"
#include "TransformGizmo.h"
#include "Base/AutoPtr.h"
#include "Gfx/FrameBuffer.h"
#include "Gfx/Texture.h"
#include "Math/IntVector2.h"
#include "Math/Vector2.h"
#include "Render/Camera.h"
#include "Render/DebugRenderer.h"
#include "Render/OcclusionBuffer.h"
#include "Render/ShadowMap.h"
#include "Render/View.h"

#include <imgui.h>

class Node;
class Scene;
class SceneDocument;
class ViewRenderer;
struct EditorSettings;

/// Panel that renders the scene to a texture, and handles camera movement and selecting nodes with the mouse.
class SceneViewport
{
public:
    SceneViewport(SceneDocument& document);
    ~SceneViewport();

    /// Create graphics resources. Call after graphics has been initialized.
    void Init();
    /// Apply rendering and camera settings. The camera speed is changed only if the setting has changed, so that a speed adjusted with the mouse wheel is kept.
    void ApplySettings(const EditorSettings& settings);
    /// Reset the camera and rendering state. Call when the scene has been replaced.
    void Reset();
    /// Prepare for rendering a new copy of the same scene. Does not move the camera.
    void ResetScene();
    /// Set a camera to show the scene with instead of the editor's own camera. In that case the scene can not be edited in the viewport. Null to use the editor's camera.
    void SetGameCamera(Camera* newCamera) { gameCamera = newCamera; }
    /// Draw to the current window, and handle input. Return true if the selection was changed.
    bool Draw(float dt);
    /// Draw render stats. Drawn last over possible game HUD.
    void DrawRenderStats();
    /// Render the scene to the texture shown by Draw(). Optionally run logic and physics. Call after the UI has been updated and before it is rendered.
    void Render(bool updateScene = false, float dt = 0.0f);
    /// Move the camera to view a node hierarchy.
    void Focus(Node* node);
    /// Move the camera to view several node hierarchies.
    void Focus(const std::vector<Node*>& nodes);

    /// Return the node at a position, given in normalized coordinates with top-left origin, or null if none.
    Node* Pick(const Vector2& position) const;
    /// Return the visible surface's world position at a position, given in normalized coordinates with top-left origin. If nothing is hit, return position on the ground or at a distance.
    Vector3 SurfacePosition(const Vector2& position) const;
    /// Project a world position to normalized coordinates with top-left origin. Return false if behind the camera or outside the view.
    bool Project(const Vector3& worldPosition, Vector2& dest) const;

    Camera& GetCamera() { return camera; }
    TransformGizmo& Gizmo() { return gizmo; }
    /// Return the asset that was dropped in the last draw.
    const AssetDrop& Drop() const { return drop; }
    /// Return the world position that the asset was dropped to.
    const Vector3& DropPosition() const { return dropPosition; }
    /// Return index of the geometry that the asset was dropped on, or M_MAX_UINT if not known.
    uint32_t DropGeometry() const { return dropGeometry; }
    /// Return position of the rendered scene in UI coordinates.
    const ImVec2& Position() const { return position; }
    /// Return size of the rendered scene in UI coordinates.
    const ImVec2& Size() const { return size; }
    /// Return whether the mouse is currently controlling the camera.
    bool IsMovingCamera() const { return flying || panning; }
    /// Return whether the left mouse button was pressed in the view on this frame while using a game camera.
    bool IsGameViewPressed() const { return gameViewPressed; }

    bool showGrid;
    bool showOcclusionDebug;
    bool showShadowDebug;

private:
    void HandleDrop();
    void DrawToolbar();
    void UpdateBuffers();
    void UpdateCamera(float dt, bool hovered);
    void DrawMarkers(ImDrawList* list) const;
    void AddDebugGeometry();

    /// Return whether the node should be shown as a marker, as it has nothing else visible.
    static bool HasMarker(Scene* scene, size_t id);

    SceneDocument& document;
    Camera camera;
    Camera* gameCamera;
    bool gameViewPressed;
    AssetDrop drop;
    Vector3 dropPosition;
    uint32_t dropGeometry;
    TransformGizmo gizmo;
    float yaw;
    float pitch;
    float moveSpeed;
    /// Camera speed from the settings, to detect when it changes.
    float settingsMoveSpeed;
    bool useShadows;
    bool useOcclusion;
    int cascadeSize;
    int atlasSize;
    bool flying;
    bool panning;
    ImVec2 position;
    ImVec2 size;
    /// Panel size in pixels. Zero if not possible to render.
    IntVector2 pixelSize;

    View view;
    AutoPtr<ViewRenderer> renderer;
    ShadowMap shadowMap;
    OcclusionBuffer occlusion;
    DebugRenderer debug;
    AutoPtr<Texture> colorTexture;
    AutoPtr<Texture> depthTexture;
    FrameBuffer viewFbo;
};
