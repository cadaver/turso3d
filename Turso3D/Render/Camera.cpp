// For conditions of distribution and use, see copyright notice in License.txt

#include "Camera.h"
#include "Drawable.h"

static const Matrix4 flipMatrix(
    1.0f, 0.0f, 0.0f, 0.0f,
    0.0f, -1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 1.0f
);

Camera::Camera() :
    zoom(1.0f),
    lodBias(1.0f),
    orthoSize(DEFAULT_ORTHOSIZE),
    nearClip(DEFAULT_NEARCLIP),
    farClip(DEFAULT_FARCLIP),
    fov(DEFAULT_FOV),
    aspectRatio(1.0f),
    orthographic(false),
    flipVertical(false),
    flipCullMode(false),
    useClipPlane(false),
    viewMask(DEFAULT_VIEWMASK),
    worldTransform(Matrix3x4::IDENTITY)
{
}

void Camera::CopyFrom(const Camera* src)
{
    zoom = src->zoom;
    lodBias = src->lodBias;
    orthoSize = src->orthoSize;
    nearClip = src->nearClip;
    farClip = src->farClip;
    fov = src->fov;
    aspectRatio = src->aspectRatio;
    orthographic = src->orthographic;
    flipVertical = src->flipVertical;
    flipCullMode = src->flipCullMode;
    useClipPlane = src->useClipPlane;
    viewMask = src->viewMask;
    clipPlane = src->clipPlane;
}

Frustum Camera::WorldFrustum() const
{
    Frustum ret;

    if (!orthographic)
        ret.Define(fov, aspectRatio, zoom, NearClip(), farClip, WorldTransform());
    else
        ret.DefineOrtho(orthoSize, aspectRatio, zoom, NearClip(), farClip, WorldTransform());

    if (useClipPlane)
        ret.planes[PLANE_NEAR] = clipPlane;

    return ret;
}

Frustum Camera::WorldSplitFrustum(float nearClip_, float farClip_) const
{
    Frustum ret;

    nearClip_ = Max(nearClip_, NearClip());
    farClip_ = Min(farClip_, farClip);

    if (!orthographic)
        ret.Define(fov, aspectRatio, zoom, nearClip_, farClip_, WorldTransform());
    else
        ret.DefineOrtho(orthoSize, aspectRatio, zoom, nearClip_, farClip_, WorldTransform());

    return ret;
}

Frustum Camera::ViewSpaceFrustum() const
{
    Frustum ret;

    if (!orthographic)
        ret.Define(fov, aspectRatio, zoom, NearClip(), farClip);
    else
        ret.DefineOrtho(orthoSize, aspectRatio, zoom, NearClip(), farClip);

    return ret;
}

Frustum Camera::ViewSpaceSplitFrustum(float nearClip_, float farClip_) const
{
    Frustum ret;

    nearClip_ = Max(nearClip_, NearClip());
    farClip_ = Min(farClip_, farClip);
    if (farClip_ < nearClip_)
        farClip_ = nearClip_;

    if (!orthographic)
        ret.Define(fov, aspectRatio, zoom, nearClip_, farClip_);
    else
        ret.DefineOrtho(orthoSize, aspectRatio, zoom, nearClip_, farClip_);

    return ret;
}

Matrix4 Camera::ProjectionMatrix(bool apiSpecific, bool includeClipPlane) const
{
    Matrix4 ret(Matrix4::ZERO);

    bool openGLFormat = apiSpecific;

    if (!orthographic)
    {
        float h = (1.0f / tanf(fov * M_DEGTORAD * 0.5f)) * zoom;
        float w = h / aspectRatio;
        float q = farClip / (farClip - nearClip);
        float r = -q * nearClip;

        ret.m00 = w;
        ret.m02 = 0.0f;
        ret.m11 = h;
        ret.m12 = 0.0f;
        ret.m22 = q;
        ret.m23 = r;
        ret.m32 = 1.0f;
    }
    else
    {
        // Disregard near clip, because it does not affect depth precision as with perspective projection
        float h = (1.0f / (orthoSize * 0.5f)) * zoom;
        float w = h / aspectRatio;
        float q = 1.0f / farClip;
        float r = 0.0f;

        ret.m00 = w;
        ret.m03 = 0.0f;
        ret.m11 = h;
        ret.m13 = 0.0f;
        ret.m22 = q;
        ret.m23 = r;
        ret.m33 = 1.0f;
    }

    if (useClipPlane && includeClipPlane)
    {
        // Oblique near plane clipping (Eric Lengyel, "Oblique View Frustum Depth Projection and Clipping".)
        // Replace the depth row with the view space clip plane, scaled so that the far plane passes through the frustum corner opposite to the clip plane
        Vector4 plane = clipPlane.Transformed(ViewMatrix()).ToVector4();
        // The camera must be on the negative side of the plane, otherwise everything would be clipped
        if (plane.w < 0.0f)
        {
            Vector4 corner = ret.Inverse() * Vector4(plane.x >= 0.0f ? 1.0f : -1.0f, plane.y >= 0.0f ? 1.0f : -1.0f, 1.0f, 1.0f);
            float dot = plane.x * corner.x + plane.y * corner.y + plane.z * corner.z + plane.w * corner.w;
            if (dot != 0.0f)
            {
                float scale = 1.0f / dot;
                ret.m20 = plane.x * scale;
                ret.m21 = plane.y * scale;
                ret.m22 = plane.z * scale;
                ret.m23 = plane.w * scale;
            }
        }
    }

    if (flipVertical)
        ret = flipMatrix * ret;

    if (openGLFormat)
    {
        ret.m20 = 2.0f * ret.m20 - ret.m30;
        ret.m21 = 2.0f * ret.m21 - ret.m31;
        ret.m22 = 2.0f * ret.m22 - ret.m32;
        ret.m23 = 2.0f * ret.m23 - ret.m33;
    }

    return ret;
}

void Camera::FrustumSize(Vector3& near, Vector3& far) const
{
    near.z = NearClip();
    far.z = farClip;

    if (!orthographic)
    {
        float halfViewSize = tanf(fov * M_DEGTORAD * 0.5f) / zoom;
        near.y = near.z * halfViewSize;
        near.x = near.y * aspectRatio;
        far.y = far.z * halfViewSize;
        far.x = far.y * aspectRatio;
    }
    else
    {
        float halfViewSize = orthoSize * 0.5f / zoom;
        near.y = far.y = halfViewSize;
        near.x = far.x = near.y * aspectRatio;
    }

    if (flipVertical)
    {
        near.y = -near.y;
        far.y = -far.y;
    }
}

float Camera::HalfViewSize() const
{
    if (!orthographic)
        return tanf(fov * M_DEGTORAD * 0.5f) / zoom;
    else
        return orthoSize * 0.5f / zoom;
}

Ray Camera::ScreenRay(float x, float y) const
{
    Ray ret;

    // If projection is invalid, just return a ray pointing forward
    if (!IsProjectionValid())
    {
        ret.origin = worldTransform.Translation();
        ret.direction = worldTransform * Vector3::FORWARD;
        return ret;
    }

    Matrix4 viewProjInverse = (ProjectionMatrix(false) * ViewMatrix()).Inverse();

    // The parameters range from 0.0 to 1.0. Expand to normalized device coordinates (-1.0 to 1.0) & flip Y axis
    x = 2.0f * x - 1.0f;
    y = 1.0f - 2.0f * y;
    Vector3 near(x, y, 0.0f);
    Vector3 far(x, y, 1.0f);

    ret.origin = viewProjInverse * near;
    ret.direction = ((viewProjInverse * far) - ret.origin).Normalized();
    return ret;
}

Vector2 Camera::WorldToScreenPoint(const Vector3& worldPos) const
{
    Vector3 eyeSpacePos = ViewMatrix() * worldPos;
    Vector2 ret;

    if (eyeSpacePos.z > 0.0f)
    {
        Vector3 screenSpacePos = ProjectionMatrix(false) * eyeSpacePos;
        ret.x = screenSpacePos.x;
        ret.y = screenSpacePos.y;
    }
    else
    {
        ret.x = (-eyeSpacePos.x > 0.0f) ? -1.0f : 1.0f;
        ret.y = (-eyeSpacePos.y > 0.0f) ? -1.0f : 1.0f;
    }

    ret.x = (ret.x * 0.5f) + 0.5f;
    ret.y = 1.0f - ((ret.y * 0.5f) + 0.5f);
    return ret;
}

Vector3 Camera::ScreenToWorldPoint(const Vector3& screenPos) const
{
    Ray ray = ScreenRay(screenPos.x, screenPos.y);
    return ray.origin + ray.direction * screenPos.z;
}

bool Camera::IsProjectionValid() const
{
    return farClip > NearClip();
}
