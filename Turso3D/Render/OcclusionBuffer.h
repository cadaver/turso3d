// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/RefPtr.h"
#include "../Gfx/GfxDefs.h"
#include "../Math/BoundingBox.h"
#include "../Math/IntRect.h"
#include "../Math/IntVector2.h"
#include "../Math/Matrix4.h"
#include "../Math/Vector4.h"

#include <atomic>
#include <set>
#include <vector>

class Camera;
class Drawable;
class ShaderProgram;
class Texture;
struct Frustum;
struct Geometry;
struct Matrix3x4;
struct OccluderBatch;
struct RasterizeOcclusionBandTask;
struct SetupOccludersTask;

static const int OCCLUSION_BAND_HEIGHT = 8; // Rows per rasterization band. Each band is rasterized by one task without synchronization
static const size_t OCCLUSION_BAND_LEVELS = 3; // Hi-Z levels built inside the band tasks (log2 of band height)

/// Screen-space occluder triangle with positive winding. Vertices are (x, y, depth)
struct OccluderTriangle
{
    Vector3 v[3];
    float maxZ;
    int minX;
    int maxX;
    int minY;
    int maxY;
};

/// Z-buffer min and max values for the occlusion depth pyramid.
struct HiZValue
{
    float minZ;
    float maxZ;
};

/// Candidate occluder with screen size.
struct OccluderCandidate
{
    Drawable* drawable;
    float screenSize;
};

/// Optional helper class for CPU-rasterized occlusion. Supply to View::Update() to enable occlusion testing.
class OcclusionBuffer
{
    friend struct SetupOccludersTask;
    friend struct RasterizeOcclusionBandTask;

public:
    OcclusionBuffer();
    ~OcclusionBuffer();

    /// Change parameters, including buffer width (rounded up to a power of two; height is determined from camera aspect ratio), occluder minimum screen size ratio (default 0.1) and maximum triangle count.
    void Init(int width, float minScreenSize, uint32_t triangleBudget);
    /// Set up camera frustum. Called by View.
    void SetView(Camera* camera);
    /// Choose the occluders to rasterize from candidates, largest estimated screen size first, until the triangle budget or occluder count limit is reached. Return number of triangles selected. Called by View.
    uint32_t SelectOccluders(const std::set<Drawable*>& candidates, Camera* camera, const Frustum& frustum, uint16_t viewMask, uint32_t maxOccluders = M_MAX_UINT);
    /// Rasterize all bands using worker tasks and build the Hi-Z pyramid. Main thread only, as it waits for tasks to complete. Called by View.
    void Rasterize();

    /// Test a world space bounding box against the depth pyramid. Return true if possibly visible.
    bool IsVisible(const BoundingBox& worldBox) const;
    /// Render occluders and rejected bounds as debug geometry.
    void RenderOccluderDebug(DebugRenderer* debug, const std::vector<const BoundingBox*>& occludedBounds);
    /// Render the finest depth level into a viewport of the current framebuffer for debugging.
    void RenderDebug(const IntRect& viewport, float nearClip, float farClip, bool orthographic);

    int Width() const { return width; }
    int Height() const { return height; }
    uint32_t NumBands() const { return height / OCCLUSION_BAND_HEIGHT; }
    size_t NumLevels() const { return hiZLevels.size() + 1; }
    const IntVector2& LevelSize(size_t level) const { return levelSizes[level]; }
    /// Return the configured width, rounded up to a power of two. Takes effect on the next SetView().
    int BufferWidth() const { return bufferWidth; }
    float MinScreenSize() const { return minScreenSize; }
    uint32_t TriangleBudget() const { return triangleBudget; }
    const std::vector<Drawable*>& SelectedOccluders() const { return selectedOccluders; }
    const std::vector<OccluderBatch>& SelectedBatches() const { return selectedBatches; }

private:
    void SetSize(int width, int height); // Height is rounded up to a multiple of the band height
    void SetupOccluders(uint32_t threadIndex, size_t startBatch, size_t endBatch); // Set up triangles from a range of selected occluder batches
    void AddTriangles(uint32_t threadIndex, const Matrix3x4& worldTransform, const Vector3* positions, const void* indexData, size_t indexSize, size_t drawStart, size_t drawCount, CullMode cullMode = CULL_BACK);
    bool AddGeometry(uint32_t threadIndex, const Matrix3x4& worldTransform, const Geometry* geometry, CullMode cullMode = CULL_BACK); // Return false if no CPU-side data
    void RasterizeBand(uint32_t band); // Clear and rasterize one band, and build its part of the first Hi-Z levels
    void FinishHiZ(); // Build remaining Hi-Z levels after all bands are rasterized
    void AddClipTriangle(std::vector<OccluderTriangle>& dest, const Vector4& v0, const Vector4& v1, const Vector4& v2, CullMode cullMode);
    void AddScreenTriangle(std::vector<OccluderTriangle>& dest, const Vector4& v0, const Vector4& v1, const Vector4& v2, CullMode cullMode);
    void RasterizeTriangle(const OccluderTriangle& tri, int startRow, int endRow);
    void BuildHiZLevel(size_t level, int startRow, int endRow);

    Matrix4 viewProj;
    int width;
    int height;
    bool flipWinding;

    std::vector<float> firstLevel;
    std::vector<std::vector<HiZValue> > hiZLevels; // Levels 1- with min/max Z values
    std::vector<IntVector2> levelSizes;
    std::vector<std::vector<OccluderTriangle> > triangles; // Per thread
    std::vector<OccluderCandidate> candidateOccluders;
    std::vector<Drawable*> selectedOccluders;
    std::vector<OccluderBatch> selectedBatches;
    std::vector<AutoPtr<SetupOccludersTask> > setupTasks;
    std::vector<AutoPtr<RasterizeOcclusionBandTask> > bandTasks;
    AutoPtr<Texture> debugTexture;
    RefPtr<ShaderProgram> debugProgram;

    int bufferWidth;
    float minScreenSize;
    uint32_t triangleBudget;
    std::atomic<uint32_t> pendingSetupTasks;
    std::atomic<uint32_t> pendingBandTasks;
};
