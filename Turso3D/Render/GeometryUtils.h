 // For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "../Base/RefPtr.h"

#include <cstddef>
#include <cstdint>

class Model;

// Do not move vertices that are located on the topological border (vertices on triangle edges that don't have a paired triangle). Useful for simplifying portions of the larger mesh.
static const uint16_t GEN_LOCKBORDER = 0x1;
// Improve simplification performance assuming input indices are a sparse subset of the mesh. Note that error becomes relative to subset extents.
static const uint16_t GEN_SPARSE = 0x2;
// Treat error limit and resulting error as absolute instead of relative to mesh extents.
static const uint16_t GEN_ERRORABSOLUTE = 0x4;
// Remove disconnected parts of the mesh during simplification incrementally, regardless of the topological restrictions inside components.
static const uint16_t GEN_PRUNE = 0x8;
// Produce more regular triangle sizes and shapes during simplification, at some cost to geometric and attribute quality.
static const uint16_t GEN_REGULARIZE = 0x10;
// Allow collapses across attribute discontinuities, except for vertices that are tagged with meshopt_SimplifyVertex_Protect in vertex_lock.
static const uint16_t GEN_PERMISSIVE = 0x20;
// Produce more regular triangle sizes and shapes during simplification, at a small cost to geometric and attribute quality.
static const uint16_t GEN_REGULARIZELIGHT = 0x40;
// Experimental: Try to preserve fold lines between opposite-facing triangles, at a small performance cost.
static const uint16_t GEN_PRESERVEFOLDS = 0x80;
// Experimental: Clamp attribute error to match position error scale and avoid extreme error values in areas with high attribute variance.
static const uint16_t GEN_ERRORCLAMPED = 0x100;

/// Adjust index data by a delta.
void AdjustIndices(void* dest, size_t numIndices, uint32_t indexSize, int delta);
/// Convert index data from format to another and apply optional delta.
void ConvertIndices(void* dest, uint32_t destIndexSize, const void* src, uint32_t srcIndexSize, size_t numIndices, int delta = 0);
/// Find vertex range referenced in index da ta.
uint32_t FindNumVertices(void* src, size_t numIndices, uint32_t indexSize);
/// Generate an occluder model with MeshOptimizer's Simplify operation from a model with requested target index count, included geometries (bitmask), allowed relative error and options. Mask highest bit tells whether to include geometries beyond 64.
RefPtr<Model> GenerateOccluderModel(Model* src, uint32_t targetNumIndices, uint64_t geometryMask = 0xffffffffffffffffULL, float relativeError = 0.01f, uint16_t options = 0);
