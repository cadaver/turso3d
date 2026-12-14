// For conditions of distribution and use, see copyright notice in License.txt

#include "SceneDocument.h"
#include "TransformGizmo.h"
#include "Math/Plane.h"
#include "Math/Ray.h"
#include "Render/Camera.h"

#include <cmath>

static const float GIZMO_SIZE = 90.0f;
static const float LINE_THICKNESS = 3.0f;
static const float PICK_DISTANCE = 7.0f;
static const float CENTER_RADIUS = 7.0f;
static const float ARROW_SIZE = 7.0f;
static const float AXIS_START = 0.15f;
static const float PLANE_START = 0.3f;
static const float PLANE_END = 0.5f;
static const float VIEW_RING_SIZE = 1.2f;
static const float MIN_PLANE_ANGLE = 0.15f;
static const float MAX_AXIS_ANGLE = 0.98f;
static const float SCALE_SENSITIVITY = 0.01f;
static const float MIN_SCALE_FACTOR = 0.01f;
static const int RING_SEGMENTS = 64;

static const char* dragDescriptions[] =
{
    "Move",
    "Rotate",
    "Scale"
};

static float Snap(float value, float step)
{
    return step > 0.0f ? roundf(value / step) * step : value;
}

static float& Element(Vector3& vector, int index)
{
    return index == 0 ? vector.x : (index == 1 ? vector.y : vector.z);
}

static float DistanceToLine(const ImVec2& point, const ImVec2& start, const ImVec2& end)
{
    Vector2 line(end.x - start.x, end.y - start.y);
    Vector2 offset(point.x - start.x, point.y - start.y);
    float lengthSquared = line.LengthSquared();
    float t = lengthSquared > 0.0f ? Clamp(offset.DotProduct(line) / lengthSquared, 0.0f, 1.0f) : 0.0f;
    return (offset - line * t).Length();
}

static bool IsInsideQuad(const ImVec2& point, const ImVec2* corners)
{
    bool positive = false;
    bool negative = false;

    for (int i = 0; i < 4; ++i)
    {
        const ImVec2& a = corners[i];
        const ImVec2& b = corners[(i + 1) & 3];
        float side = (b.x - a.x) * (point.y - a.y) - (b.y - a.y) * (point.x - a.x);
        positive |= side > 0.0f;
        negative |= side < 0.0f;
    }

    return !(positive && negative);
}

/// Return position along an axis that is closest to a ray. Return false if can not be determined reliably.
static bool ClosestOnAxis(const Ray& ray, const Vector3& origin, const Vector3& axis, float& dest)
{
    Vector3 offset = origin - ray.origin;
    float cosAngle = axis.DotProduct(ray.direction);
    float divisor = 1.0f - cosAngle * cosAngle;
    if (divisor < 0.0001f)
        return false;

    dest = (offset.DotProduct(ray.direction) * cosAngle - offset.DotProduct(axis)) / divisor;
    // The closest position must be in front of the camera
    return (offset + axis * dest).DotProduct(ray.direction) > 0.0f;
}

/// Return the position where a ray hits a plane. Return false if none.
static bool HitPlane(const Ray& ray, const Vector3& origin, const Vector3& normal, Vector3& dest)
{
    float divisor = normal.DotProduct(ray.direction);
    if (fabsf(divisor) < 0.0001f)
        return false;

    float distance = (origin - ray.origin).DotProduct(normal) / divisor;
    if (distance <= 0.0f)
        return false;

    dest = ray.origin + ray.direction * distance;
    return true;
}

TransformGizmo::TransformGizmo(SceneDocument& document_) :
    mode(GIZMO_MOVE),
    localSpace(false),
    snap(false),
    moveStep(0.5f),
    rotateStep(15.0f),
    scaleStep(0.1f),
    document(document_),
    camera(nullptr),
    viewPosition(0.0f, 0.0f),
    viewSize(0.0f, 0.0f),
    worldSize(0.0f),
    hoverHandle(HANDLE_NONE),
    pressedHandle(HANDLE_NONE),
    pressedPos(0.0f, 0.0f),
    dragging(false),
    cancelled(false),
    startAxisOffset(0.0f),
    lastAngle(0.0f),
    totalAngle(0.0f)
{
}

bool TransformGizmo::Update(ImDrawList* list, const Camera& camera_, const ImVec2& position, const ImVec2& size, bool hovered, bool pressed, bool down)
{
    camera = &camera_;
    viewPosition = position;
    viewSize = size;

    ImVec2 mousePos = ImGui::GetIO().MousePos;
    std::vector<Node*> nodes = document.SelectionRoots();

    // The selection may change during dragging, for example if a node is removed
    if (dragging && !IsDragged(nodes))
    {
        dragging = false;
        cancelled = true;
    }

    if (nodes.empty() || !UpdateView(nodes))
    {
        hoverHandle = HANDLE_NONE;
        // Retain the pressed handle so that releasing the button is not interpreted as a click in the scene
        bool used = pressedHandle != HANDLE_NONE;
        if (!down)
        {
            dragging = false;
            pressedHandle = HANDLE_NONE;
        }
        return used;
    }

    if (pressedHandle == HANDLE_NONE)
        hoverHandle = hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle) ? FindHandle(mousePos) : HANDLE_NONE;

    bool used = pressedHandle != HANDLE_NONE;

    if (pressed)
    {
        // Start dragging only when the mouse moves. An attribute being edited as text may still need to be stored first
        pressedHandle = hoverHandle;
        pressedPos = mousePos;
        cancelled = false;
        used = pressedHandle != HANDLE_NONE;
    }
    else if (down && pressedHandle != HANDLE_NONE && !cancelled)
    {
        if (!dragging && (mousePos.x != pressedPos.x || mousePos.y != pressedPos.y))
            BeginDrag(nodes);

        if (dragging)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape))
            {
                for (const DragTarget& target : dragTargets)
                    SetTransform(target, target.position, target.rotation, target.scale);
                dragging = false;
                cancelled = true;
                hoverHandle = HANDLE_NONE;
            }
            else
                Drag(mousePos);

            UpdateView(nodes);
        }
    }
    else if (!down)
    {
        dragging = false;
        pressedHandle = HANDLE_NONE;
    }

    Draw(list);
    return used;
}

bool TransformGizmo::UpdateView(const std::vector<Node*>& nodes)
{
    origin = Vector3::ZERO;
    for (Node* node : nodes)
        origin += node->WorldPosition();
    origin /= (float)nodes.size();

    Vector3 offset = origin - camera->WorldPosition();
    float depth = offset.DotProduct(camera->WorldDirection());
    if (depth <= camera->NearClip() * 2.0f)
        return false;

    viewDirection = offset.Normalized();
    worldSize = GIZMO_SIZE * 2.0f * camera->HalfViewSize() * depth / viewSize.y;

    bool local = localSpace || (mode == GIZMO_SCALE && nodes.size() == 1);
    Quaternion rotation = local ? nodes.back()->WorldRotation() : Quaternion::IDENTITY;
    axes[0] = rotation * Vector3::RIGHT;
    axes[1] = rotation * Vector3::UP;
    axes[2] = rotation * Vector3::FORWARD;
    return true;
}

TransformGizmo::Handle TransformGizmo::FindHandle(const ImVec2& mousePos) const
{
    Handle closest = HANDLE_NONE;
    float closestDistance = PICK_DISTANCE;

    if (mode == GIZMO_ROTATE)
    {
        static const Handle ringHandles[] = { HANDLE_X, HANDLE_Y, HANDLE_Z, HANDLE_CENTER };

        for (Handle handle : ringHandles)
        {
            ImVec2 points[RING_SEGMENTS + 1];
            int numPoints = RingPoints(handle, points);
            for (int i = 0; i < numPoints - 1; ++i)
            {
                float distance = DistanceToLine(mousePos, points[i], points[i + 1]);
                if (distance < closestDistance)
                {
                    closest = handle;
                    closestDistance = distance;
                }
            }
        }

        return closest;
    }

    ImVec2 center = ToScreen(origin);
    if (DistanceToLine(mousePos, center, center) <= CENTER_RADIUS)
        return HANDLE_CENTER;

    for (int i = 0; i < 3; ++i)
    {
        if (!IsAxisVisible(i))
            continue;

        float distance = DistanceToLine(mousePos, ToScreen(origin + axes[i] * worldSize * AXIS_START), ToScreen(origin + axes[i] * worldSize));
        if (distance < closestDistance)
        {
            closest = (Handle)(HANDLE_X + i);
            closestDistance = distance;
        }
    }

    if (closest == HANDLE_NONE && mode == GIZMO_MOVE)
    {
        for (int i = 0; i < 3; ++i)
        {
            ImVec2 corners[4];
            PlaneCorners(i, corners);
            if (IsPlaneVisible(i) && IsInsideQuad(mousePos, corners))
                return (Handle)(HANDLE_PLANE_X + i);
        }
    }

    return closest;
}

void TransformGizmo::Draw(ImDrawList* list) const
{
    list->PushClipRect(viewPosition, ImVec2(viewPosition.x + viewSize.x, viewPosition.y + viewSize.y), true);

    if (mode == GIZMO_ROTATE)
    {
        DrawRing(list, HANDLE_CENTER);
        for (int i = 0; i < 3; ++i)
            DrawRing(list, (Handle)(HANDLE_X + i));
    }
    else
    {
        if (mode == GIZMO_MOVE)
        {
            for (int i = 0; i < 3; ++i)
                DrawPlane(list, i);
        }

        // Draw the axes pointing away first
        for (int i = 0; i < 6; ++i)
        {
            int axis = i % 3;
            if ((axes[axis].DotProduct(viewDirection) >= 0.0f) == (i < 3))
                DrawAxis(list, axis);
        }

        ImVec2 center = ToScreen(origin);
        if (mode == GIZMO_SCALE)
            list->AddRectFilled(ImVec2(center.x - CENTER_RADIUS, center.y - CENTER_RADIUS), ImVec2(center.x + CENTER_RADIUS, center.y + CENTER_RADIUS), HandleColor(HANDLE_CENTER));
        else
            list->AddCircle(center, CENTER_RADIUS, HandleColor(HANDLE_CENTER), 0, 2.0f);
    }

    list->PopClipRect();
}

void TransformGizmo::DrawAxis(ImDrawList* list, int axis) const
{
    if (!IsAxisVisible(axis))
        return;

    ImU32 color = HandleColor((Handle)(HANDLE_X + axis));
    ImVec2 start = ToScreen(origin + axes[axis] * worldSize * AXIS_START);
    ImVec2 end = ToScreen(origin + axes[axis] * worldSize);
    list->AddLine(start, end, color, LINE_THICKNESS);

    if (mode == GIZMO_SCALE)
        list->AddRectFilled(ImVec2(end.x - ARROW_SIZE, end.y - ARROW_SIZE), ImVec2(end.x + ARROW_SIZE, end.y + ARROW_SIZE), color);
    else
    {
        Vector2 direction = Vector2(end.x - start.x, end.y - start.y).Normalized() * ARROW_SIZE;
        // Antialiasing expects the points in clockwise order
        list->AddTriangleFilled(ImVec2(end.x + 2.0f * direction.x, end.y + 2.0f * direction.y), ImVec2(end.x - direction.y, end.y + direction.x), ImVec2(end.x + direction.y, end.y - direction.x), color);
    }
}

void TransformGizmo::DrawPlane(ImDrawList* list, int axis) const
{
    if (!IsPlaneVisible(axis))
        return;

    ImVec2 corners[4];
    PlaneCorners(axis, corners);

    ImU32 color = HandleColor((Handle)(HANDLE_PLANE_X + axis));
    list->AddQuadFilled(corners[0], corners[1], corners[2], corners[3], (color & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 96));
    list->AddQuad(corners[0], corners[1], corners[2], corners[3], color);
}

void TransformGizmo::DrawRing(ImDrawList* list, Handle handle) const
{
    ImVec2 points[RING_SEGMENTS + 1];
    int numPoints = RingPoints(handle, points);
    list->AddPolyline(points, numPoints, HandleColor(handle), LINE_THICKNESS);
}

void TransformGizmo::BeginDrag(const std::vector<Node*>& nodes)
{
    dragging = true;
    dragTargets.clear();
    for (Node* node : nodes)
        dragTargets.push_back(DragTarget{ node, node->Position(), node->Rotation(), node->Scale(), node->WorldPosition(), node->WorldRotation() });

    startOrigin = origin;
    for (int i = 0; i < 3; ++i)
        startAxes[i] = axes[i];
    startViewDirection = viewDirection;
    startHit = origin;
    startAxisOffset = 0.0f;
    totalAngle = 0.0f;

    Ray ray = MouseRay(pressedPos);

    if (mode == GIZMO_ROTATE)
    {
        const Vector3& axis = pressedHandle == HANDLE_CENTER ? startViewDirection : startAxes[pressedHandle];

        // When the ring is seen from the side, the mouse position on its plane is not usable. In that case rotate according to movement along the ring on the screen
        screenTangent = Vector2::ZERO;
        if (fabsf(axis.DotProduct(startViewDirection)) < MIN_PLANE_ANGLE || !HitPlane(ray, startOrigin, axis, startHit))
        {
            Vector3 toCamera = -startViewDirection;
            Vector3 radius = (toCamera - axis * toCamera.DotProduct(axis)).Normalized() * worldSize;
            ImVec2 tangentStart = ToScreen(origin + radius);
            ImVec2 tangentEnd = ToScreen(origin + Quaternion(1.0f, axis) * radius);
            screenTangent = Vector2(tangentEnd.x - tangentStart.x, tangentEnd.y - tangentStart.y);
        }
        lastAngle = 0.0f;
    }
    else if (pressedHandle <= HANDLE_Z)
        ClosestOnAxis(ray, startOrigin, startAxes[pressedHandle], startAxisOffset);
    else if (pressedHandle != HANDLE_CENTER)
        HitPlane(ray, startOrigin, startAxes[pressedHandle - HANDLE_PLANE_X], startHit);
    else
        HitPlane(ray, startOrigin, camera->WorldDirection(), startHit);
}

void TransformGizmo::Drag(const ImVec2& mousePos)
{
    Ray ray = MouseRay(mousePos);
    Vector3 moveDelta = Vector3::ZERO;
    float angle = 0.0f;
    Vector3 scaleFactors = Vector3::ONE;

    if (mode == GIZMO_MOVE)
        moveDelta = DragMove(ray);
    else if (mode == GIZMO_ROTATE)
        angle = DragRotate(mousePos);
    else
        scaleFactors = DragScale(ray, mousePos);

    Vector3 rotationAxis = pressedHandle == HANDLE_CENTER ? startViewDirection : startAxes[Min((int)pressedHandle, (int)HANDLE_Z)];
    Quaternion worldDelta(angle, rotationAxis);

    // Modify the local transform instead of setting the world transform, so that its other parts stay exactly the same
    for (const DragTarget& target : dragTargets)
    {
        Node* node = target.node;
        Vector3 position = target.position;
        Quaternion rotation = target.rotation;
        Vector3 scale = target.scale;
        Vector3 worldPosition = target.worldPosition;

        switch (mode)
        {
        case GIZMO_MOVE:
            worldPosition += moveDelta;
            break;

        case GIZMO_ROTATE:
            if (angle != 0.0f)
            {
                worldPosition = startOrigin + worldDelta * (target.worldPosition - startOrigin);
                Vector3 axis = node->Parent() ? node->Parent()->WorldRotation().Inverse() * rotationAxis : rotationAxis;
                rotation = Quaternion(angle, axis) * target.rotation;
                rotation.Normalize();
            }
            break;

        case GIZMO_SCALE:
            if (dragTargets.size() == 1)
                scale = target.scale * scaleFactors;
            else
            {
                // Scale the distances from the center along the gizmo axes, and the nodes along their own axes as closely as possible
                Vector3 offset = target.worldPosition - startOrigin;
                worldPosition = startOrigin;
                for (int i = 0; i < 3; ++i)
                    worldPosition += startAxes[i] * offset.DotProduct(startAxes[i]) * Element(scaleFactors, i);

                for (int j = 0; j < 3; ++j)
                {
                    Vector3 nodeAxis = target.worldRotation * (j == 0 ? Vector3::RIGHT : (j == 1 ? Vector3::UP : Vector3::FORWARD));
                    float factor = 0.0f;
                    for (int i = 0; i < 3; ++i)
                    {
                        float cosine = nodeAxis.DotProduct(startAxes[i]);
                        factor += cosine * cosine * Element(scaleFactors, i);
                    }
                    Element(scale, j) *= factor;
                }
            }
            break;
        }

        if (worldPosition != target.worldPosition)
            position = node->Parent() ? node->Parent()->WorldTransform().Inverse() * worldPosition : worldPosition;

        SetTransform(target, position, rotation, scale);
    }
}

void TransformGizmo::SetTransform(const DragTarget& target, const Vector3& position, const Quaternion& rotation, const Vector3& scale)
{
    // A single node uses the node as the edit target, so that the edit continues an inspector edit of the same transform
    if (dragTargets.size() == 1)
        document.SetTransform(target.node, position, rotation, scale, dragDescriptions[mode]);
    else
    {
        document.BeginEdit(dragDescriptions[mode], this);
        target.node->SetTransform(position, rotation, scale);
    }
}

bool TransformGizmo::IsDragged(const std::vector<Node*>& nodes) const
{
    if (nodes.size() != dragTargets.size())
        return false;

    for (size_t i = 0; i < nodes.size(); ++i)
    {
        if (nodes[i] != dragTargets[i].node)
            return false;
    }

    return true;
}

Vector3 TransformGizmo::DragMove(const Ray& ray) const
{
    Vector3 delta = Vector3::ZERO;
    bool moveAxes[3] = { false, false, false };

    if (pressedHandle <= HANDLE_Z)
    {
        float offset;
        if (!ClosestOnAxis(ray, startOrigin, startAxes[pressedHandle], offset))
            offset = startAxisOffset;
        delta = startAxes[pressedHandle] * (offset - startAxisOffset);
        moveAxes[pressedHandle] = true;
    }
    else
    {
        int planeAxis = pressedHandle - HANDLE_PLANE_X;
        Vector3 hit;
        if (HitPlane(ray, startOrigin, pressedHandle == HANDLE_CENTER ? camera->WorldDirection() : startAxes[planeAxis], hit))
            delta = hit - startHit;
        for (int i = 0; i < 3; ++i)
            moveAxes[i] = i != planeAxis;
    }

    if (IsSnapping())
    {
        // With world axes snap to a grid, with local axes snap the distance
        Vector3 snapped = Vector3::ZERO;
        for (int i = 0; i < 3; ++i)
        {
            if (!moveAxes[i])
                continue;

            float distance = delta.DotProduct(startAxes[i]);
            float start = localSpace ? 0.0f : startOrigin.DotProduct(startAxes[i]);
            snapped += startAxes[i] * (Snap(start + distance, moveStep) - start);
        }
        delta = snapped;
    }

    return delta;
}

float TransformGizmo::DragRotate(const ImVec2& mousePos)
{
    if (screenTangent != Vector2::ZERO)
    {
        // The tangent is the movement on the screen during one degree
        Vector2 delta(mousePos.x - pressedPos.x, mousePos.y - pressedPos.y);
        totalAngle = delta.DotProduct(screenTangent) / screenTangent.LengthSquared();
    }
    else
    {
        const Vector3& axis = pressedHandle == HANDLE_CENTER ? startViewDirection : startAxes[pressedHandle];
        Vector3 hit;
        if (HitPlane(MouseRay(mousePos), startOrigin, axis, hit))
        {
            Vector3 from = startHit - startOrigin;
            Vector3 to = hit - startOrigin;
            float angle = Atan2(from.CrossProduct(to).DotProduct(axis), from.DotProduct(to));

            // Accumulate to allow several rounds
            float delta = angle - lastAngle;
            if (delta > 180.0f)
                delta -= 360.0f;
            else if (delta < -180.0f)
                delta += 360.0f;
            totalAngle += delta;
            lastAngle = angle;
        }
    }

    return IsSnapping() ? Snap(totalAngle, rotateStep) : totalAngle;
}

Vector3 TransformGizmo::DragScale(const Ray& ray, const ImVec2& mousePos) const
{
    float factor = 1.0f;

    if (pressedHandle == HANDLE_CENTER)
        factor = 1.0f + ((mousePos.x - pressedPos.x) - (mousePos.y - pressedPos.y)) * SCALE_SENSITIVITY;
    else
    {
        float offset;
        if (startAxisOffset > 0.0f && ClosestOnAxis(ray, startOrigin, startAxes[pressedHandle], offset))
            factor = offset / startAxisOffset;
    }

    if (IsSnapping())
        factor = Max(Snap(factor, scaleStep), scaleStep);
    factor = Max(factor, MIN_SCALE_FACTOR);

    Vector3 ret = Vector3::ONE;
    if (pressedHandle == HANDLE_CENTER)
        ret *= factor;
    else
        Element(ret, pressedHandle) = factor;
    return ret;
}

Ray TransformGizmo::MouseRay(const ImVec2& mousePos) const
{
    return camera->ScreenRay((mousePos.x - viewPosition.x) / viewSize.x, (mousePos.y - viewPosition.y) / viewSize.y);
}

ImVec2 TransformGizmo::ToScreen(const Vector3& worldPosition) const
{
    Vector2 screenPos = camera->WorldToScreenPoint(worldPosition);
    return ImVec2(viewPosition.x + screenPos.x * viewSize.x, viewPosition.y + screenPos.y * viewSize.y);
}

ImU32 TransformGizmo::HandleColor(Handle handle) const
{
    static const ImU32 axisColors[] = { IM_COL32(230, 60, 60, 255), IM_COL32(90, 200, 60, 255), IM_COL32(70, 110, 240, 255) };

    if (handle == hoverHandle)
        return IM_COL32(255, 220, 60, 255);
    if (handle == HANDLE_CENTER)
        return IM_COL32(220, 220, 220, 255);
    return axisColors[handle % 3];
}

bool TransformGizmo::IsAxisVisible(int axis) const
{
    return fabsf(axes[axis].DotProduct(viewDirection)) < MAX_AXIS_ANGLE;
}

bool TransformGizmo::IsPlaneVisible(int axis) const
{
    return fabsf(axes[axis].DotProduct(viewDirection)) > MIN_PLANE_ANGLE;
}

void TransformGizmo::PlaneCorners(int axis, ImVec2* dest) const
{
    // Place on the side that faces the camera
    Vector3 a = axes[(axis + 1) % 3] * worldSize;
    Vector3 b = axes[(axis + 2) % 3] * worldSize;
    if (a.DotProduct(viewDirection) > 0.0f)
        a = -a;
    if (b.DotProduct(viewDirection) > 0.0f)
        b = -b;
    dest[0] = ToScreen(origin + a * PLANE_START + b * PLANE_START);
    dest[1] = ToScreen(origin + a * PLANE_END + b * PLANE_START);
    dest[2] = ToScreen(origin + a * PLANE_END + b * PLANE_END);
    dest[3] = ToScreen(origin + a * PLANE_START + b * PLANE_END);
}

int TransformGizmo::RingPoints(Handle handle, ImVec2* dest) const
{
    bool viewRing = handle == HANDLE_CENTER;
    Vector3 axis = viewRing ? viewDirection : axes[handle];

    // Start from the direction closest to the camera, so that the half facing the camera is continuous
    Vector3 radius = -(viewDirection - axis * viewDirection.DotProduct(axis));
    if (viewRing || radius.LengthSquared() < 0.0001f)
        radius = axis.CrossProduct(fabsf(axis.y) < 0.9f ? Vector3::UP : Vector3::RIGHT);
    radius = radius.Normalized() * worldSize * (viewRing ? VIEW_RING_SIZE : 1.0f);

    // When seen nearly directly from the front, show the whole ring
    bool full = viewRing || fabsf(axis.DotProduct(viewDirection)) > MAX_AXIS_ANGLE;
    float startAngle = full ? 0.0f : -90.0f;
    float range = full ? 360.0f : 180.0f;

    for (int i = 0; i <= RING_SEGMENTS; ++i)
        dest[i] = ToScreen(origin + Quaternion(startAngle + range * i / RING_SEGMENTS, axis) * radius);

    return RING_SEGMENTS + 1;
}

bool TransformGizmo::IsSnapping() const
{
    return snap != ImGui::GetIO().KeyCtrl;
}
