// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Base/AutoPtr.h"
#include "Base/RefPtr.h"
#include "Gfx/FrameBuffer.h"
#include "Gfx/Texture.h"
#include "Render/Camera.h"
#include "Render/View.h"
#include "Resource/ResourceRef.h"
#include "Scene/Scene.h"

#include <map>
#include <string>
#include <utility>

class Model;
class Node;

/// Renders small images of models, materials and GLTF files. One image is rendered per frame to not disturb using the editor.
class AssetPreview
{
public:
    AssetPreview();
    ~AssetPreview();

    /// Create graphics resources. Call after graphics has been initialized.
    void Init();
    /// Release the images and other resources. Must be called before uninitializing the resource cache and graphics.
    void Close();
    /// Forget the images, so that they will be rendered again.
    void Clear();
    /// Return an image of a loaded or loadable asset, or null if not available yet. Image is upside down in the same way as all rendered textures.
    Texture* Image(const ResourceRef& asset);
    /// Render an image that has been asked for. Must be called outside rendering the actual scene.
    void Render();

    /// Return whether images can be made of the asset.
    static bool IsSupported(const ResourceRef& asset);

private:
    struct Preview
    {
        /// Null if could not be rendered.
        RefPtr<Texture> texture;
        uint32_t lastUsed;
    };

    typedef std::pair<uint32_t, std::string> PreviewKey;

    Node* CreateContent(const ResourceRef& asset);
    void CreateSphere();

    AutoPtr<Scene> scene;
    RefPtr<Model> sphere;
    Camera camera;
    View view;
    AutoPtr<Texture> colorTexture;
    AutoPtr<Texture> depthTexture;
    FrameBuffer viewFbo;
    FrameBuffer imageFbo;

    std::map<PreviewKey, Preview> previews;
    /// Asset to render next. Type id is 0 if none.
    ResourceRef requested;
    uint32_t frame;
};
