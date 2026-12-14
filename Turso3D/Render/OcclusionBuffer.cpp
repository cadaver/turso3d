// For conditions of distribution and use, see copyright notice in License.txt

#include "Camera.h"
#include "DebugRenderer.h"
#include "Drawable.h"
#include "Geometry.h"
#include "OcclusionBuffer.h"
#include "../Base/Tasks.h"
#include "../Gfx/Gfx.h"
#include "../Gfx/Shader.h"
#include "../Gfx/ShaderProgram.h"
#include "../Gfx/Texture.h"
#include "../Math/Frustum.h"
#include "../Math/Matrix3x4.h"
#include "../Resource/Cache.h"
#include "../Resource/Image.h"

#include <tracy/Tracy.hpp>
#include <algorithm>
#include <cmath>

// SSE2 is always available on x86-64. Other targets (e.g. Emscripten) use the scalar paths
#if defined(_M_X64) || defined(_M_IX86) || defined(__SSE2__)
#define OCCLUSION_SSE2
#include <emmintrin.h>

static inline float HorizontalMin(__m128 v)
{
    v = _mm_min_ps(v, _mm_shuffle_ps(v, v, _MM_SHUFFLE(1, 0, 3, 2)));
    v = _mm_min_ps(v, _mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 3, 0, 1)));
    return _mm_cvtss_f32(v);
}

static inline float HorizontalMax(__m128 v)
{
    v = _mm_max_ps(v, _mm_shuffle_ps(v, v, _MM_SHUFFLE(1, 0, 3, 2)));
    v = _mm_max_ps(v, _mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 3, 0, 1)));
    return _mm_cvtss_f32(v);
}

static inline void BuildHiZPairSSE2(const float* row0, const float* row1, HiZValue* dest)
{
    __m128 a = _mm_loadu_ps(row0);
    __m128 b = _mm_loadu_ps(row1);
    __m128 evenA = _mm_shuffle_ps(a, a, _MM_SHUFFLE(2, 0, 2, 0));
    __m128 oddA = _mm_shuffle_ps(a, a, _MM_SHUFFLE(3, 1, 3, 1));
    __m128 evenB = _mm_shuffle_ps(b, b, _MM_SHUFFLE(2, 0, 2, 0));
    __m128 oddB = _mm_shuffle_ps(b, b, _MM_SHUFFLE(3, 1, 3, 1));
    __m128 minZ = _mm_min_ps(_mm_min_ps(evenA, oddA), _mm_min_ps(evenB, oddB));
    __m128 maxZ = _mm_max_ps(_mm_max_ps(evenA, oddA), _mm_max_ps(evenB, oddB));
    _mm_storeu_ps((float*)dest, _mm_unpacklo_ps(minZ, maxZ));
}

static inline void BuildHiZPairSSE2(const HiZValue* row0, const HiZValue* row1, HiZValue* dest)
{
    __m128 a = _mm_loadu_ps((const float*)row0);
    __m128 b = _mm_loadu_ps((const float*)row1);
    __m128 minA = _mm_shuffle_ps(a, a, _MM_SHUFFLE(2, 0, 2, 0));
    __m128 maxA = _mm_shuffle_ps(a, a, _MM_SHUFFLE(3, 1, 3, 1));
    __m128 minB = _mm_shuffle_ps(b, b, _MM_SHUFFLE(2, 0, 2, 0));
    __m128 maxB = _mm_shuffle_ps(b, b, _MM_SHUFFLE(3, 1, 3, 1));
    __m128 minZ = _mm_min_ps(minA, minB);
    __m128 maxZ = _mm_max_ps(maxA, maxB);
    __m128 swap = _mm_shuffle_ps(minZ, minZ, _MM_SHUFFLE(2, 3, 0, 1));
    minZ = _mm_min_ps(minZ, swap);
    swap = _mm_shuffle_ps(maxZ, maxZ, _MM_SHUFFLE(2, 3, 0, 1));
    maxZ = _mm_max_ps(maxZ, swap);
    _mm_storel_pi((__m64*)dest, _mm_unpacklo_ps(minZ, maxZ));
}
#endif

static const float OCCLUSION_CLEAR_DEPTH = M_MAX_FLOAT; // Uncovered pixels never occlude anything
static const size_t OCCLUSION_SETUP_TASK_TRIANGLES = 2048; // Approximate triangles per setup task
// Triangles are clipped to this multiple of the view's NDC extent. Without it, near plane clipped vertices can land tens of thousands of pixels off-screen,
// and float precision is lost in the depth plane and edge setup
static const float OCCLUSION_GUARD_BAND = 2.0f;
static const int OCCLUSION_NUM_CLIP_PLANES = 5; // Near plane and 4 guard band planes

// Signed distance to a clip plane in clip space; inside when >= 0. The near plane is at z = 0 for both perspective and orthographic projection
static inline float ClipDistance(const Vector4& v, int plane)
{
    switch (plane)
    {
    case 0:
        return v.z;
    case 1:
        return OCCLUSION_GUARD_BAND * v.w - v.x;
    case 2:
        return OCCLUSION_GUARD_BAND * v.w + v.x;
    case 3:
        return OCCLUSION_GUARD_BAND * v.w - v.y;
    default:
        return OCCLUSION_GUARD_BAND * v.w + v.y;
    }
}

/// %Task for splitting up occluder preparation before occlusion rendering.
struct SetupOccludersTask : public Task
{
    void Run(uint32_t threadIndex) override
    {
        buffer->SetupOccluders(threadIndex, startBatch, endBatch);
        buffer->pendingSetupTasks.fetch_sub(1);
    }

    OcclusionBuffer* buffer;
    size_t startBatch;
    size_t endBatch;
};

/// %Task for rasterizing occlusion geometry on the CPU. Split into bands.
struct RasterizeOcclusionBandTask : public Task
{
    void Run(uint32_t /*threadIndex*/) override
    {
        buffer->RasterizeBand(band);
        buffer->pendingBandTasks.fetch_sub(1);
    }

    OcclusionBuffer* buffer;
    uint32_t band;
};

OcclusionBuffer::OcclusionBuffer() :
    width(0),
    height(0),
    flipWinding(false),
    bufferWidth(256),
    minScreenSize(0.1f),
    triangleBudget(20000)
{
    pendingSetupTasks.store(0);
    pendingBandTasks.store(0);
}

OcclusionBuffer::~OcclusionBuffer()
{
}

void OcclusionBuffer::Init(int bufferWidth_, float minScreenSize_, uint32_t triangleBudget_)
{
    bufferWidth = NextPowerOfTwo(bufferWidth_);
    minScreenSize = Clamp(minScreenSize_, 0.0f, 1.0f);
    triangleBudget = triangleBudget_;
}

void OcclusionBuffer::SetView(Camera* camera)
{
    viewProj = camera->ProjectionMatrix(false) * camera->ViewMatrix();
    flipWinding = camera->FlipVertical();
    
    int bufferHeight = Max((int)(bufferWidth / camera->AspectRatio() + 0.5f), 1);
    SetSize(bufferWidth, bufferHeight);

    triangles.resize(Tasks::NumThreads());
    for (auto it = triangles.begin(); it != triangles.end(); ++it)
        it->clear();

    selectedOccluders.clear();
    selectedBatches.clear();
}

uint32_t OcclusionBuffer::SelectOccluders(const std::set<Drawable*>& candidates, Camera* camera, const Frustum& frustum, uint16_t viewMask, uint32_t maxOccluders)
{
    ZoneScoped;

    if (!width || !height || !camera)
        return 0;

    Vector3 cameraPosition = camera->WorldPosition();
    bool orthographic = camera->IsOrthographic();
    float nearClip = Max(camera->NearClip(), M_EPSILON);
    // World-space view height at unit distance (perspective) or in total (orthographic)
    float viewHeight = orthographic ? camera->OrthoSize() / camera->Zoom() : 2.0f * tanf(camera->Fov() * M_DEGTORAD * 0.5f) / camera->Zoom();

    candidateOccluders.clear();

    for (auto it = candidates.begin(); it != candidates.end(); ++it)
    {
        Drawable* drawable = *it;
        if (!(drawable->ViewLayer() & viewMask))
            continue;

        const BoundingBox& bounds = drawable->WorldBounds();
        if (!frustum.IsInsideFast(bounds))
            continue;

        float distance = (bounds.Center() - cameraPosition).Length();
        if (drawable->MaxDistance() > 0.0f && distance > drawable->MaxDistance())
            continue;

        // Estimate the fraction of the view height covered, using the distance to the bounding sphere's surface
        float diagonal = bounds.Size().Length();
        float screenSize = orthographic ? diagonal / viewHeight : diagonal / (Max(distance - 0.5f * diagonal, nearClip) * viewHeight);
        if (screenSize < minScreenSize)
            continue;

        OccluderCandidate candidate;
        candidate.drawable = drawable;
        candidate.screenSize = screenSize;
        candidateOccluders.push_back(candidate);
    }

    std::sort(candidateOccluders.begin(), candidateOccluders.end(), [](const OccluderCandidate& lhs, const OccluderCandidate& rhs) {
        return lhs.screenSize > rhs.screenSize;
    });

    uint32_t totalTriangles = 0;

    for (auto it = candidateOccluders.begin(); it != candidateOccluders.end() && selectedOccluders.size() < maxOccluders; ++it)
    {
        size_t oldNumBatches = selectedBatches.size();
        uint32_t numTriangles = it->drawable->AddOccluderBatches(selectedBatches);

        // If does not fit the remaining budget, skip but continue with smaller occluders
        if (!numTriangles || totalTriangles + numTriangles > triangleBudget)
        {
            selectedBatches.resize(oldNumBatches);
            continue;
        }

        totalTriangles += numTriangles;
        selectedOccluders.push_back(it->drawable);
    }

    return totalTriangles;
}

void OcclusionBuffer::SetupOccluders(uint32_t threadIndex, size_t startBatch, size_t endBatch)
{
    ZoneScoped;

    endBatch = Min(endBatch, selectedBatches.size());
    for (size_t i = startBatch; i < endBatch; ++i)
    {
        const OccluderBatch& batch = selectedBatches[i];
        AddGeometry(threadIndex, *batch.transform, batch.geometry, batch.cullMode);
    }
}

bool OcclusionBuffer::AddGeometry(uint32_t threadIndex, const Matrix3x4& worldTransform, const Geometry* geometry, CullMode cullMode)
{
    if (!geometry || !geometry->cpuPositionData)
        return false;

    AddTriangles(threadIndex, worldTransform, geometry->cpuPositionData, geometry->cpuIndexData, geometry->cpuIndexSize, geometry->cpuDrawStart, geometry->drawCount, cullMode);
    return true;
}

void OcclusionBuffer::AddTriangles(uint32_t threadIndex, const Matrix3x4& worldTransform, const Vector3* positions, const void* indexData, size_t indexSize, size_t drawStart, size_t drawCount, CullMode cullMode)
{
    if (!width || !positions)
        return;

    assert(threadIndex < triangles.size());
    std::vector<OccluderTriangle>& dest = triangles[threadIndex];
    Matrix4 modelViewProj = viewProj * worldTransform;

    const uint16_t* indices16 = indexSize == sizeof(uint16_t) ? (const uint16_t*)indexData : nullptr;
    const uint32_t* indices32 = indexSize == sizeof(uint32_t) ? (const uint32_t*)indexData : nullptr;

    for (size_t i = drawStart; i + 2 < drawStart + drawCount; i += 3)
    {
        Vector4 v[3];
        for (size_t j = 0; j < 3; ++j)
        {
            size_t index = indices16 ? indices16[i + j] : indices32 ? indices32[i + j] : i + j;
            v[j] = modelViewProj * Vector4(positions[index], 1.0f);
        }

        // Trivial reject when all vertices are outside the same frustum plane
        if ((v[0].x > v[0].w && v[1].x > v[1].w && v[2].x > v[2].w) ||
            (v[0].x < -v[0].w && v[1].x < -v[1].w && v[2].x < -v[2].w) ||
            (v[0].y > v[0].w && v[1].y > v[1].w && v[2].y > v[2].w) ||
            (v[0].y < -v[0].w && v[1].y < -v[1].w && v[2].y < -v[2].w) ||
            (v[0].z > v[0].w && v[1].z > v[1].w && v[2].z > v[2].w) ||
            (v[0].z < 0.0f && v[1].z < 0.0f && v[2].z < 0.0f))
            continue;

        AddClipTriangle(dest, v[0], v[1], v[2], cullMode);
    }
}

void OcclusionBuffer::SetSize(int newWidth, int newHeight)
{
    newWidth = Max(newWidth, 1);
    newHeight = Max(newHeight, 1);
    newHeight = (newHeight + OCCLUSION_BAND_HEIGHT - 1) / OCCLUSION_BAND_HEIGHT * OCCLUSION_BAND_HEIGHT;

    if (newWidth == width && newHeight == height)
        return;

    width = newWidth;
    height = newHeight;

    hiZLevels.clear();
    levelSizes.clear();

    IntVector2 size(width, height);
    firstLevel = std::vector<float>(size.x * size.y, OCCLUSION_CLEAR_DEPTH);
    levelSizes.push_back(size);

    for (;;)
    {
        if (size.x == 1 && size.y == 1)
            break;
        size.x = Max((size.x + 1) / 2, 1);
        size.y = Max((size.y + 1) / 2, 1);

        hiZLevels.push_back(std::vector<HiZValue>(size.x * size.y));
        levelSizes.push_back(size);
    }
}

void OcclusionBuffer::AddClipTriangle(std::vector<OccluderTriangle>& dest, const Vector4& v0, const Vector4& v1, const Vector4& v2, CullMode cullMode)
{
    // Fast path: all vertices in front of the near plane and inside the guard band
    if (ClipDistance(v0, 0) >= 0.0f && ClipDistance(v1, 0) >= 0.0f && ClipDistance(v2, 0) >= 0.0f &&
        Abs(v0.x) <= OCCLUSION_GUARD_BAND * v0.w && Abs(v1.x) <= OCCLUSION_GUARD_BAND * v1.w && Abs(v2.x) <= OCCLUSION_GUARD_BAND * v2.w &&
        Abs(v0.y) <= OCCLUSION_GUARD_BAND * v0.w && Abs(v1.y) <= OCCLUSION_GUARD_BAND * v1.w && Abs(v2.y) <= OCCLUSION_GUARD_BAND * v2.w)
    {
        AddScreenTriangle(dest, v0, v1, v2, cullMode);
        return;
    }

    // Clip as a polygon against the near plane first, then the guard band planes. Each plane can add at most one vertex
    Vector4 buffers[2][OCCLUSION_NUM_CLIP_PLANES + 4];
    Vector4* src = buffers[0];
    Vector4* dst = buffers[1];
    size_t numSrc = 3;
    src[0] = v0;
    src[1] = v1;
    src[2] = v2;

    for (int plane = 0; plane < OCCLUSION_NUM_CLIP_PLANES && numSrc >= 3; ++plane)
    {
        // Evaluate on the current polygon, as near plane clipping changes the vertices tested against the guard band
        float distances[OCCLUSION_NUM_CLIP_PLANES + 4];
        bool anyOutside = false;
        for (size_t i = 0; i < numSrc; ++i)
        {
            distances[i] = ClipDistance(src[i], plane);
            anyOutside |= distances[i] < 0.0f;
        }
        if (!anyOutside)
            continue;

        size_t numDst = 0;
        for (size_t i = 0; i < numSrc; ++i)
        {
            size_t j = (i + 1) % numSrc;
            float da = distances[i];
            float db = distances[j];

            if (da >= 0.0f)
                dst[numDst++] = src[i];
            if ((da >= 0.0f) != (db >= 0.0f))
            {
                float t = da / (da - db);
                dst[numDst] = src[i] + (src[j] - src[i]) * t;
                // Place exactly on the near plane, so that the vertex depth is not negative
                if (plane == 0)
                    dst[numDst].z = 0.0f;
                ++numDst;
            }
        }

        std::swap(src, dst);
        numSrc = numDst;
    }

    // Triangulate as a fan, which keeps the original winding
    for (size_t i = 1; i + 1 < numSrc; ++i)
        AddScreenTriangle(dest, src[0], src[i], src[i + 1], cullMode);
}

void OcclusionBuffer::AddScreenTriangle(std::vector<OccluderTriangle>& dest, const Vector4& v0, const Vector4& v1, const Vector4& v2, CullMode cullMode)
{
    const Vector4* in[3] = { &v0, &v1, &v2 };
    OccluderTriangle tri;

    for (size_t i = 0; i < 3; ++i)
    {
        const Vector4& c = *in[i];
        float invW = 1.0f / c.w;
        tri.v[i] = Vector3((c.x * invW * 0.5f + 0.5f) * width, (0.5f - c.y * invW * 0.5f) * height, Max(c.z * invW, 0.0f));
    }

    // Front faces have positive area in screen space (y down)
    float area = (tri.v[1].x - tri.v[0].x) * (tri.v[2].y - tri.v[0].y) - (tri.v[1].y - tri.v[0].y) * (tri.v[2].x - tri.v[0].x);
    if (flipWinding)
        area = -area;

    if (area == 0.0f || (cullMode == CULL_BACK && area < 0.0f) || (cullMode == CULL_FRONT && area > 0.0f))
        return;

    // Rasterizer expects positive area in screen space
    if ((area < 0.0f) != flipWinding)
        std::swap(tri.v[1], tri.v[2]);

    float minX = Min(Min(tri.v[0].x, tri.v[1].x), tri.v[2].x);
    float maxX = Max(Max(tri.v[0].x, tri.v[1].x), tri.v[2].x);
    float minY = Min(Min(tri.v[0].y, tri.v[1].y), tri.v[2].y);
    float maxY = Max(Max(tri.v[0].y, tri.v[1].y), tri.v[2].y);

    // Pixel x is covered when its center x + 0.5 is inside the triangle. Clamp before converting to int to stay in range
    tri.minX = (int)ceilf(Clamp(minX - 0.5f, -1.0f, (float)width));
    tri.maxX = (int)floorf(Clamp(maxX - 0.5f, -1.0f, (float)width));
    tri.minY = (int)ceilf(Clamp(minY - 0.5f, -1.0f, (float)height));
    tri.maxY = (int)floorf(Clamp(maxY - 0.5f, -1.0f, (float)height));
    tri.minX = Max(tri.minX, 0);
    tri.maxX = Min(tri.maxX, width - 1);
    tri.minY = Max(tri.minY, 0);
    tri.maxY = Min(tri.maxY, height - 1);

    if (tri.minX > tri.maxX || tri.minY > tri.maxY)
        return;

    tri.maxZ = Max(Max(tri.v[0].z, tri.v[1].z), tri.v[2].z);
    dest.push_back(tri);
}

void OcclusionBuffer::Rasterize()
{
    ZoneScoped;

    if (!width)
        return;

    // Set up the selected occluders' triangles, split into tasks by triangle count
    if (selectedBatches.size())
    {
        size_t taskIdx = 0;
        size_t startBatch = 0;
        size_t taskTriangles = 0;

        for (size_t i = 0; i < selectedBatches.size(); ++i)
        {
            taskTriangles += selectedBatches[i].geometry->drawCount / 3;
            if (taskTriangles >= OCCLUSION_SETUP_TASK_TRIANGLES || i == selectedBatches.size() - 1)
            {
                SetupOccludersTask* task = GetFreeTask(setupTasks, taskIdx++);
                task->buffer = this;
                task->startBatch = startBatch;
                task->endBatch = i + 1;
                pendingSetupTasks.fetch_add(1);
                Tasks::Queue(task);

                startBatch = i + 1;
                taskTriangles = 0;
            }
        }

        while (pendingSetupTasks.load())
            Tasks::CompleteOne();
    }

    uint32_t numBands = NumBands();
    for (uint32_t i = 0; i < numBands; ++i)
    {
        RasterizeOcclusionBandTask* task = GetFreeTask(bandTasks, i);
        task->buffer = this;
        task->band = i;
        pendingBandTasks.fetch_add(1);
        Tasks::Queue(task);
    }

    while (pendingBandTasks.load())
        Tasks::CompleteOne();

    FinishHiZ();
}

void OcclusionBuffer::RasterizeBand(uint32_t band)
{
    ZoneScoped;

    int startRow = band * OCCLUSION_BAND_HEIGHT;
    int endRow = startRow + OCCLUSION_BAND_HEIGHT - 1;

    float* data = firstLevel.data();
    std::fill(data + startRow * width, data + (endRow + 1) * width, OCCLUSION_CLEAR_DEPTH);

    for (auto it = triangles.begin(); it != triangles.end(); ++it)
    {
        for (auto tIt = it->begin(); tIt != it->end(); ++tIt)
        {
            if (tIt->maxY >= startRow && tIt->minY <= endRow)
                RasterizeTriangle(*tIt, Max(tIt->minY, startRow), Min(tIt->maxY, endRow));
        }
    }

    for (size_t level = 1; level <= OCCLUSION_BAND_LEVELS && level < NumLevels(); ++level)
        BuildHiZLevel(level, startRow >> level, (endRow >> level));
}

void OcclusionBuffer::RasterizeTriangle(const OccluderTriangle& tri, int startRow, int endRow)
{
    const Vector3& v0 = tri.v[0];
    const Vector3& v1 = tri.v[1];
    const Vector3& v2 = tri.v[2];

    // Depth plane gradients
    float area = (v1.x - v0.x) * (v2.y - v0.y) - (v1.y - v0.y) * (v2.x - v0.x);
    float invArea = 1.0f / area;
    float dzdx = ((v1.z - v0.z) * (v2.y - v0.y) - (v2.z - v0.z) * (v1.y - v0.y)) * invArea;
    float dzdy = ((v2.z - v0.z) * (v1.x - v0.x) - (v1.z - v0.z) * (v2.x - v0.x)) * invArea;
    // Store the farthest depth within each pixel to be conservative, but no farther than the triangle itself
    float zBias = 0.5f * (fabsf(dzdx) + fabsf(dzdy));

    // Edge equations: point p is inside when (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) >= 0 for all edges
    struct Edge
    {
        float ax;
        float ay;
        float slope; // dx / dy
        float dx;
        float dy;
    };

    Edge edges[3];
    for (size_t i = 0; i < 3; ++i)
    {
        const Vector3& a = tri.v[i];
        const Vector3& b = tri.v[(i + 1) % 3];
        edges[i].ax = a.x;
        edges[i].ay = a.y;
        edges[i].dx = b.x - a.x;
        edges[i].dy = b.y - a.y;
        edges[i].slope = edges[i].dy != 0.0f ? edges[i].dx / edges[i].dy : 0.0f;
    }

    float* data = firstLevel.data();
    float maxZ = tri.maxZ;

    for (int y = startRow; y <= endRow; ++y)
    {
        float py = (float)y + 0.5f;
        float lo = (float)tri.minX + 0.5f;
        float hi = (float)tri.maxX + 0.5f;
        bool empty = false;

        for (size_t i = 0; i < 3; ++i)
        {
            const Edge& e = edges[i];
            if (e.dy > 0.0f)
                hi = Min(hi, e.ax + e.slope * (py - e.ay));
            else if (e.dy < 0.0f)
                lo = Max(lo, e.ax + e.slope * (py - e.ay));
            else if (e.dx * (py - e.ay) < 0.0f)
                empty = true;
        }

        if (empty || lo > hi)
            continue;

        int x0 = Max((int)ceilf(lo - 0.5f), tri.minX);
        int x1 = Min((int)floorf(hi - 0.5f), tri.maxX);
        if (x0 > x1)
            continue;

        // Evaluate depth as start + dzdx * offset rather than accumulating, so the error does not grow along the span
        float zStart = v0.z + dzdx * ((float)x0 + 0.5f - v0.x) + dzdy * (py - v0.y) + zBias;
        float* row = data + y * width;
        int x = x0;

#ifdef OCCLUSION_SSE2
        if (x + 3 <= x1)
        {
            __m128 zStartV = _mm_set1_ps(zStart);
            __m128 dzdxV = _mm_set1_ps(dzdx);
            __m128 maxZV = _mm_set1_ps(maxZ);
            __m128 offsetV = _mm_setr_ps(0.0f, 1.0f, 2.0f, 3.0f);
            __m128 fourV = _mm_set1_ps(4.0f);

            for (; x + 3 <= x1; x += 4)
            {
                __m128 zV = _mm_min_ps(_mm_add_ps(zStartV, _mm_mul_ps(dzdxV, offsetV)), maxZV);
                _mm_storeu_ps(row + x, _mm_min_ps(_mm_loadu_ps(row + x), zV));
                offsetV = _mm_add_ps(offsetV, fourV);
            }
        }
#endif

        for (; x <= x1; ++x)
        {
            float pixelZ = Min(zStart + dzdx * (float)(x - x0), maxZ);
            if (pixelZ < row[x])
                row[x] = pixelZ;
        }
    }
}

void OcclusionBuffer::BuildHiZLevel(size_t level, int startRow, int endRow)
{
    const IntVector2& srcSize = levelSizes[level - 1];
    const IntVector2& destSize = levelSizes[level];

    endRow = Min(endRow, destSize.y - 1);

    if (level == 1)
    {
        const float* src = firstLevel.data();
        HiZValue* dest = hiZLevels[level - 1].data();

        for (int y = startRow; y <= endRow; ++y)
        {
            const float* srcRow0 = src + (y * 2) * srcSize.x;
            const float* srcRow1 = src + Min(y * 2 + 1, srcSize.y - 1) * srcSize.x;
            HiZValue* destRow = dest + y * destSize.x;
            int x = 0;

#ifdef OCCLUSION_SSE2
            // Two output pixels per iteration; the scalar tail handles odd source widths.
            for (; x + 1 < destSize.x && x * 2 + 3 < srcSize.x; x += 2)
                BuildHiZPairSSE2(srcRow0 + x * 2, srcRow1 + x * 2, destRow + x);
#endif

            for (; x < destSize.x; ++x)
            {
                int sx0 = x * 2;
                int sx1 = Min(sx0 + 1, srcSize.x - 1);
                destRow[x].minZ = Min(Min(srcRow0[sx0], srcRow0[sx1]), Min(srcRow1[sx0], srcRow1[sx1]));
                destRow[x].maxZ = Max(Max(srcRow0[sx0], srcRow0[sx1]), Max(srcRow1[sx0], srcRow1[sx1]));
            }
        }
    }
    else
    {
        const HiZValue* src = hiZLevels[level - 2].data();
        HiZValue* dest = hiZLevels[level - 1].data();

        for (int y = startRow; y <= endRow; ++y)
        {
            const HiZValue* srcRow0 = src + (y * 2) * srcSize.x;
            const HiZValue* srcRow1 = src + Min(y * 2 + 1, srcSize.y - 1) * srcSize.x;
            HiZValue* destRow = dest + y * destSize.x;
            int x = 0;

#ifdef OCCLUSION_SSE2
            // Each load covers two interleaved source values; process two outputs per iteration.
            for (; x + 1 < destSize.x && x * 2 + 3 < srcSize.x; x += 2)
            {
                BuildHiZPairSSE2(srcRow0 + x * 2, srcRow1 + x * 2, destRow + x);
                BuildHiZPairSSE2(srcRow0 + x * 2 + 2, srcRow1 + x * 2 + 2, destRow + x + 1);
            }
#endif

            for (; x < destSize.x; ++x)
            {
                int sx0 = x * 2;
                int sx1 = Min(sx0 + 1, srcSize.x - 1);
                destRow[x].minZ = Min(Min(srcRow0[sx0].minZ, srcRow0[sx1].minZ), Min(srcRow1[sx0].minZ, srcRow1[sx1].minZ));
                destRow[x].maxZ = Max(Max(srcRow0[sx0].maxZ, srcRow0[sx1].maxZ), Max(srcRow1[sx0].maxZ, srcRow1[sx1].maxZ));
            }
        }
    }
}

void OcclusionBuffer::FinishHiZ()
{
    ZoneScoped;

    for (size_t level = OCCLUSION_BAND_LEVELS + 1; level < NumLevels(); ++level)
        BuildHiZLevel(level, 0, levelSizes[level].y - 1);
}

bool OcclusionBuffer::IsVisible(const BoundingBox& worldBox) const
{
    if (!width || !worldBox.IsDefined())
        return true;

#ifdef OCCLUSION_SSE2
    // Project the 8 corners as two groups of 4 (min z and max z), x and y varying within the group
    const Matrix4& m = viewProj;
    __m128 xs = _mm_setr_ps(worldBox.min.x, worldBox.max.x, worldBox.min.x, worldBox.max.x);
    __m128 ys = _mm_setr_ps(worldBox.min.y, worldBox.min.y, worldBox.max.y, worldBox.max.y);
    __m128 xyX = _mm_add_ps(_mm_mul_ps(_mm_set1_ps(m.m00), xs), _mm_mul_ps(_mm_set1_ps(m.m01), ys));
    __m128 xyY = _mm_add_ps(_mm_mul_ps(_mm_set1_ps(m.m10), xs), _mm_mul_ps(_mm_set1_ps(m.m11), ys));
    __m128 xyZ = _mm_add_ps(_mm_mul_ps(_mm_set1_ps(m.m20), xs), _mm_mul_ps(_mm_set1_ps(m.m21), ys));
    __m128 xyW = _mm_add_ps(_mm_mul_ps(_mm_set1_ps(m.m30), xs), _mm_mul_ps(_mm_set1_ps(m.m31), ys));
    __m128 zero = _mm_setzero_ps();
    __m128 half = _mm_set1_ps(0.5f);
    __m128 widthV = _mm_set1_ps((float)width);
    __m128 heightV = _mm_set1_ps((float)height);
    __m128 minXV = _mm_set1_ps(M_MAX_FLOAT);
    __m128 maxXV = _mm_set1_ps(-M_MAX_FLOAT);
    __m128 minYV = minXV;
    __m128 maxYV = maxXV;
    __m128 minZV = minXV;

    for (uint32_t i = 0; i < 2; ++i)
    {
        float z = i ? worldBox.max.z : worldBox.min.z;
        __m128 cx = _mm_add_ps(xyX, _mm_set1_ps(m.m02 * z + m.m03));
        __m128 cy = _mm_add_ps(xyY, _mm_set1_ps(m.m12 * z + m.m13));
        __m128 cz = _mm_add_ps(xyZ, _mm_set1_ps(m.m22 * z + m.m23));
        __m128 cw = _mm_add_ps(xyW, _mm_set1_ps(m.m32 * z + m.m33));

        // If any corner is in front of the near plane, consider visible. Negated comparisons also catch NaNs from huge (e.g. directional light) boxes
        if (_mm_movemask_ps(_mm_or_ps(_mm_cmpnge_ps(cz, zero), _mm_cmpngt_ps(cw, zero))))
            return true;

        __m128 invW = _mm_div_ps(_mm_set1_ps(1.0f), cw);
        __m128 sx = _mm_mul_ps(_mm_add_ps(_mm_mul_ps(_mm_mul_ps(cx, invW), half), half), widthV);
        __m128 sy = _mm_mul_ps(_mm_sub_ps(half, _mm_mul_ps(_mm_mul_ps(cy, invW), half)), heightV);
        minXV = _mm_min_ps(minXV, sx);
        maxXV = _mm_max_ps(maxXV, sx);
        minYV = _mm_min_ps(minYV, sy);
        maxYV = _mm_max_ps(maxYV, sy);
        minZV = _mm_min_ps(minZV, _mm_mul_ps(cz, invW));
    }

    float minX = HorizontalMin(minXV);
    float maxX = HorizontalMax(maxXV);
    float minY = HorizontalMin(minYV);
    float maxY = HorizontalMax(maxYV);
    float minZ = HorizontalMin(minZV);
#else
    float minX = M_MAX_FLOAT;
    float maxX = -M_MAX_FLOAT;
    float minY = M_MAX_FLOAT;
    float maxY = -M_MAX_FLOAT;
    float minZ = M_MAX_FLOAT;

    for (uint32_t i = 0; i < 8; ++i)
    {
        Vector3 corner((i & 1) ? worldBox.max.x : worldBox.min.x, (i & 2) ? worldBox.max.y : worldBox.min.y, (i & 4) ? worldBox.max.z : worldBox.min.z);
        Vector4 c = viewProj * Vector4(corner, 1.0f);

        // If any corner is in front of the near plane, consider visible. Negated comparisons also catch NaNs from huge (e.g. directional light) boxes
        if (!(c.z >= 0.0f) || !(c.w > 0.0f))
            return true;

        float invW = 1.0f / c.w;
        float x = (c.x * invW * 0.5f + 0.5f) * width;
        float y = (0.5f - c.y * invW * 0.5f) * height;
        minX = Min(minX, x);
        maxX = Max(maxX, x);
        minY = Min(minY, y);
        maxY = Max(maxY, y);
        minZ = Min(minZ, c.z * invW);
    }
#endif

    // Off-screen boxes are the frustum test's responsibility
    if (maxX < 0.0f || maxY < 0.0f || minX >= (float)width || minY >= (float)height)
        return true;

    int x0 = Max((int)floorf(minX), 0);
    int x1 = Min((int)floorf(maxX), width - 1);
    int y0 = Max((int)floorf(minY), 0);
    int y1 = Min((int)floorf(maxY), height - 1);

    // Choose the level where the rect spans at most 3x3 texels
    int span = Max(x1 - x0, y1 - y0);
    int level = 0;
    int lastLevel = (int)hiZLevels.size();
    while (level < lastLevel && (span >> level) > 1)
        ++level;

    while (level > 0)
    {
        int lx0 = x0 >> level;
        int lx1 = x1 >> level;
        int ly0 = y0 >> level;
        int ly1 = y1 >> level;

        const IntVector2& size = levelSizes[level];
        const HiZValue* hiZData = hiZLevels[level - 1].data();
        
        for (int y = ly0; y <= ly1; ++y)
        {
            const HiZValue* row = hiZData + y * size.x;
            for (int x = lx0; x <= lx1; ++x)
            {
                if (minZ <= row[x].minZ)
                    return true;
                if (minZ <= row[x].maxZ)
                    goto NOT_BEHIND;
            }
        }

        return false;

        NOT_BEHIND:
        --level;
    }

    // Final test with pixel-level data
    const IntVector2& size = levelSizes[0];
    const float* data = firstLevel.data();

    for (int y = y0; y <= y1; ++y)
    {
        const float* row = data + y * size.x;
        for (int x = x0; x <= x1; ++x)
        {
            if (minZ <= row[x])
                return true;
        }
    }

    return false;
}

void OcclusionBuffer::RenderOccluderDebug(DebugRenderer* debug, const std::vector<const BoundingBox*>& occludedBounds)
{
    for (auto it = selectedOccluders.begin(); it != selectedOccluders.end(); ++it)
        debug->AddBoundingBox((*it)->WorldBounds(), Color::GREEN, false);
    
    for (auto it = occludedBounds.begin(); it != occludedBounds.end(); ++it)
        debug->AddBoundingBox(*(*it), Color::RED, false);
}

void OcclusionBuffer::RenderDebug(const IntRect& viewport, float nearClip, float farClip, bool orthographic)
{
    if (!width)
        return;

    if (!debugProgram)
    {
        Shader* shader = Cache::Load<Shader>("Shaders/DebugOcclusion.glsl");
        if (!shader)
            return;
        debugProgram = shader->CreateProgram();
    }

    if (!debugTexture)
        debugTexture = Texture::Allocate();

    const IntVector2& size = levelSizes[0];
    if (debugTexture->Size2D() != size)
    {
        debugTexture->Define(TEX_2D, size, FMT_R32F);
        debugTexture->DefineSampler(FILTER_POINT, ADDRESS_CLAMP);
    }

    debugTexture->SetData(0, IntRect(0, 0, size.x, size.y), ImageLevel(size, FMT_R32F, firstLevel.data()));

    IntRect savedViewport = Gfx::Viewport();

    Gfx::SetViewport(viewport);
    Gfx::SetRenderState(BLEND_REPLACE, CULL_NONE, CMP_ALWAYS, true, false);
    Gfx::SetProgram(debugProgram);
    // Parameters to convert depth back to linear for visualization: q, near, far, orthographic
    float q = orthographic ? 0.0f : farClip / (farClip - nearClip);
    Gfx::SetUniform(debugProgram, "depthParameters", Vector4(q, nearClip, farClip, orthographic ? 1.0f : 0.0f));
    Gfx::SetTexture(0, debugTexture);
    Gfx::DrawQuad();
    Gfx::SetTexture(0, nullptr);

    Gfx::SetViewport(savedViewport);
}
