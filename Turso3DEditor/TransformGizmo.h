// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Math/Quaternion.h"
#include "Math/Vector2.h"
#include "Math/Vector3.h"

#include <imgui.h>
#include <vector>

class Camera;
class Node;
class SceneDocument;
struct Ray;

enum GizmoMode
{
    GIZMO_MOVE = 0,
    GIZMO_ROTATE,
    GIZMO_SCALE
};

/// Handles for moving, rotating and scaling the selected nodes in the viewport with the mouse. Several nodes are transformed around their average position.
class TransformGizmo
{
public:
    TransformGizmo(SceneDocument& document);

    /// Handle input and draw on top of the viewport. Pressed is true on the frame the mouse button was pressed in the viewport, and down while it is kept pressed. Return true if the mouse is being used by the gizmo.
    bool Update(ImDrawList* list, const Camera& camera, const ImVec2& position, const ImVec2& size, bool hovered, bool pressed, bool down);

    /// Return whether a handle is being dragged.
    bool IsDragging() const { return dragging; }

    GizmoMode mode;
    /// Whether to move and rotate along the node's own axes instead of the world axes. With several nodes, the axes of the last selected are used. Scaling a single node always uses its own axes.
    bool localSpace;
    /// Whether to snap to the steps below. Holding Ctrl reverses.
    bool snap;
    float moveStep;
    float rotateStep;
    float scaleStep;

private:
    /// Handles in common to all modes. The last is the center handle, which also represents the view direction when rotating.
    enum Handle
    {
        HANDLE_NONE = -1,
        HANDLE_X = 0,
        HANDLE_Y,
        HANDLE_Z,
        HANDLE_PLANE_X,
        HANDLE_PLANE_Y,
        HANDLE_PLANE_Z,
        HANDLE_CENTER
    };

    /// Start transform of a node being dragged.
    struct DragTarget
    {
        Node* node;
        Vector3 position;
        Quaternion rotation;
        Vector3 scale;
        Vector3 worldPosition;
        Quaternion worldRotation;
    };

    /// Calculate gizmo position, axes and size for the current view. Return false if can not be shown.
    bool UpdateView(const std::vector<Node*>& nodes);
    Handle FindHandle(const ImVec2& mousePos) const;
    void Draw(ImDrawList* list) const;
    void DrawAxis(ImDrawList* list, int axis) const;
    void DrawPlane(ImDrawList* list, int axis) const;
    void DrawRing(ImDrawList* list, Handle handle) const;

    void BeginDrag(const std::vector<Node*>& nodes);
    void Drag(const ImVec2& mousePos);
    /// Set the transform of the dragged nodes, as one undo step.
    void SetTransform(const DragTarget& target, const Vector3& position, const Quaternion& rotation, const Vector3& scale);
    /// Return whether the nodes are the ones being dragged.
    bool IsDragged(const std::vector<Node*>& nodes) const;
    Vector3 DragMove(const Ray& ray) const;
    float DragRotate(const ImVec2& mousePos);
    Vector3 DragScale(const Ray& ray, const ImVec2& mousePos) const;

    Ray MouseRay(const ImVec2& mousePos) const;
    ImVec2 ToScreen(const Vector3& worldPosition) const;
    ImU32 HandleColor(Handle handle) const;
    /// Return whether an axis is visible, as it is not pointing toward or away from the camera.
    bool IsAxisVisible(int axis) const;
    /// Return whether an axis plane is visible, as it is not seen from the side.
    bool IsPlaneVisible(int axis) const;
    /// Return the corners of a plane handle.
    void PlaneCorners(int axis, ImVec2* dest) const;
    /// Return points of a rotation ring. Only the half facing the camera is included, except for the ring around the view direction.
    int RingPoints(Handle handle, ImVec2* dest) const;
    bool IsSnapping() const;

    SceneDocument& document;

    // Current view
    const Camera* camera;
    ImVec2 viewPosition;
    ImVec2 viewSize;
    Vector3 origin;
    Vector3 axes[3];
    Vector3 viewDirection;
    float worldSize;
    Handle hoverHandle;

    // Current drag
    Handle pressedHandle;
    ImVec2 pressedPos;
    bool dragging;
    /// Drag was cancelled, and the mouse is ignored until the button is released.
    bool cancelled;
    std::vector<DragTarget> dragTargets;
    Vector3 startOrigin;
    Vector3 startAxes[3];
    Vector3 startViewDirection;
    Vector3 startHit;
    float startAxisOffset;
    float lastAngle;
    float totalAngle;
    Vector2 screenTangent;
};
