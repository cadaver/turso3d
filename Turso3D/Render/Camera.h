// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Math/Color.h"
#include "../Math/Frustum.h"
#include "../Math/Ray.h"

static const float DEFAULT_NEARCLIP = 0.1f;
static const float DEFAULT_FARCLIP = 1000.0f;
static const float DEFAULT_FOV = 45.0f;
static const float DEFAULT_ORTHOSIZE = 20.0f;

/// Rendering, occlusion and debug rendering viewpoint. Not part of the scene hierarchy to persist through scene clears/loads and allow Light to define shadow cameras in worker threads.
class Camera
{
public:
    Camera();

    void SetWorldTransform(const Vector3& position, const Quaternion& rotation) { worldTransform.SetTransform(position, rotation, Vector3::ONE); }
    void SetWorldTransform(const Matrix3x4& worldTransform_) { worldTransform = worldTransform_; }
    /// Set perspective mode with the vertical field of view in degrees.
    void SetPerspective(float degrees) { orthographic = false; fov = Clamp(degrees, 0.0f, 180.0f); }
    /// Set orthographic mode with vertical view size in world units and as aspect ratio to 1.
    void SetOrthographic(float size) { orthographic = true; orthoSize = size; aspectRatio = 1.0f; }
    /// Set orthographic mode with view width and height in world units.
    void SetOrthographic(const Vector2& size) { orthographic = true; orthoSize = size.y; aspectRatio = size.x / size.y; }
    void SetAspectRatio(float ratio) { aspectRatio = Max(ratio, M_EPSILON); }
    void SetNearClip(float distance) { nearClip = Max(distance, M_EPSILON); }
    void SetFarClip(float distance) { farClip = Max(distance, M_EPSILON); }
    /// Set zoom factor, which narrows the view.
    void SetZoom(float level) { zoom = Max(level, M_EPSILON); }
    /// Set LOD bias. Higher values use more detailed LOD levels at a distance.
    void SetLodBias(float bias) { lodBias = Max(bias, M_EPSILON); }
    /// Set whether to flip the projection vertically, for example when rendering to a texture that is later sampled upside down.
    void SetFlipVertical(bool enable) { flipVertical = enable; }
    /// Set whether to flip the culling mode. Should be enabled if either flipping vertically or rendering a reflection.
    void SetFlipCullMode(bool enable) { flipCullMode = enable; }
    /// Set a world space clip plane to use as an oblique near plane, for example for reflection rendering. Geometry on the negative side of the plane is clipped. Takes effect only when enabled and the camera is on the negative side of the plane.
    void SetClipPlane(const Plane& plane) { clipPlane = plane; useClipPlane = true; }
    /// Disable use of the clip plane.
    void ResetClipPlane() { useClipPlane = false; }
    /// Set bitmask of view layers to render. Drawables are rendered if their view layer bits intersect the mask. Default is all layers.
    void SetViewMask(uint16_t mask) { viewMask = mask; }
    /// Move the camera with a world space translation vector.
    void Translate(const Vector3& translation) { worldTransform.Translate(translation); }
    /// Copy view settings from another camera.
    void CopyFrom(const Camera* src);

    float FarClip() const { return farClip; }
    /// Return near clip distance. Always 0 in orthographic mode.
    float NearClip() const { return orthographic ? 0.0f : nearClip; }
    /// Field of view is relevant only in perspective mode.
    float Fov() const { return fov; }
    float OrthoSize() const { return orthoSize; }
    float AspectRatio() const { return aspectRatio; }
    float Zoom() const { return zoom; }
    float LodBias() const { return lodBias; }
    bool IsPerspective() const { return !orthographic; }
    bool IsOrthographic() const { return orthographic; }
    bool FlipVertical() const { return flipVertical; }
    bool FlipCullMode() const { return flipCullMode; }
    const Plane& ClipPlane() const { return clipPlane; }
    bool UseClipPlane() const { return useClipPlane; }
    uint16_t ViewMask() const { return viewMask; }

    Vector3 WorldPosition() const { return worldTransform.Translation(); }
    Quaternion WorldRotation() const { return worldTransform.Rotation(); }
    Vector3 WorldDirection() const { return worldTransform.Rotation() * Vector3::FORWARD; }
    const Matrix3x4& WorldTransform() const { return worldTransform; }
    /// Return world space frustum. If the oblique clip plane is in use, it replaces the near plane.
    Frustum WorldFrustum() const;
    /// Return world space frustum with custom near and far clip distances, for example for shadow cascade splits.
    Frustum WorldSplitFrustum(float nearClip, float farClip) const;
    Frustum ViewSpaceFrustum() const;
    /// Return view space frustum with custom near and far clip distances.
    Frustum ViewSpaceSplitFrustum(float nearClip, float farClip) const;
    Matrix3x4 ViewMatrix() const { return WorldTransform().Inverse(); }
    /// Return projection matrix. If API-specific, maps depth to OpenGL's -1 to 1 range instead of 0 to 1. Clip plane is also possible to exclude (used to ensure properly functioning light frustum grid.)
    Matrix4 ProjectionMatrix(bool apiSpecific = true, bool includeClipPlane = true) const;
    /// Return the top-right corners of the near and far planes in view space.
    void FrustumSize(Vector3& near, Vector3& far) const;
    /// Return half of the vertical view size: at unit distance for perspective, or in world units for orthographic.
    float HalfViewSize() const;
    /// Return a world space ray from normalized screen coordinates, which range from 0 to 1 with top-left origin.
    Ray ScreenRay(float x, float y) const;
    /// Return normalized screen coordinates (0 to 1, top-left origin) of a world position. Positions behind the camera are pushed to the screen edges.
    Vector2 WorldToScreenPoint(const Vector3& worldPos) const;
    /// Return world position from normalized screen coordinates (xy) and distance along the view ray (z).
    Vector3 ScreenToWorldPoint(const Vector3& screenPos) const;
    /// Return whether far clip is greater than near clip.
    bool IsProjectionValid() const;

    /// Scale a scene node's distance for LOD purposes by the camera's zoom and LOD bias, and the scene node's scale.
    float LodDistance(float distance, float scaleFactor) const { float d = Max(lodBias * zoom * scaleFactor, M_EPSILON); return !orthographic ? distance / d : orthoSize / d; }

private:
    float zoom;
    float lodBias;
    float orthoSize;
    float nearClip;
    float farClip;
    float fov;
    float aspectRatio;
    bool orthographic;
    bool flipVertical;
    bool flipCullMode;
    bool useClipPlane;
    uint16_t viewMask;
    Matrix3x4 worldTransform;
    Plane clipPlane;
};
