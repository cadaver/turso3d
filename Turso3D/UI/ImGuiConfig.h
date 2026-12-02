// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>

// Dear ImGui user configuration, included by imgui.h through IMGUI_USER_CONFIG.

// File access is routed through the engine: reads use Cache::Open() to respect the resource search paths, writes use File.
// The implementations are in UI.cpp.
#define IMGUI_DISABLE_DEFAULT_FILE_FUNCTIONS

typedef void* ImFileHandle;
ImFileHandle ImFileOpen(const char* filename, const char* mode);
bool ImFileClose(ImFileHandle file);
uint64_t ImFileGetSize(ImFileHandle file);
uint64_t ImFileRead(void* data, uint64_t size, uint64_t count, ImFileHandle file);
uint64_t ImFileWrite(const void* data, uint64_t size, uint64_t count, ImFileHandle file);
