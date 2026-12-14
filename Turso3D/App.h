// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Base/DebugNew.h"
#include "IO/Args.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#endif

/// Helper base class for implementing a simple application lifecycle.
class App
{
public:
    virtual ~App() {}

    /// Perform application and subsystem initialization. Command line arguments are supplied. Return true on success and false on a fatal error that should not proceed to the main loop.
    virtual bool Init(const std::vector<std::string>& /*args*/) { return true; }
    /// Execute one frame of the main loop; should end in a call to Gfx::Present(). Return true if should continue to run.
    virtual bool RunFrame() { return false; }
    /// Perform application and subsystem uninitialization.
    virtual void Uninit() {}
};

#if defined(_DEBUG) && defined(_MSC_VER)
#define SetMemoryDebug() _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF)
#else
#define SetMemoryDebug()
#endif

#ifdef __EMSCRIPTEN__
#define IMPLEMENT_RUNMAINLOOP(App) \
void FrameCallback() \
{ \
    App->RunFrame(); \
} \
\
int RunMainLoop() \
{ \
    emscripten_set_main_loop(FrameCallback, 0, 0); \
    return 0; \
}
#else
#define IMPLEMENT_RUNMAINLOOP(App) \
int RunMainLoop() \
{ \
    while (App->RunFrame()) {} \
    App->Uninit(); \
    delete App; \
    return 0; \
}
#endif

#ifdef __EMSCRIPTEN__
#define IMPLEMENT_MAIN(AppClass) \
App* app = nullptr; \
\
void FrameCallback() \
{ \
    app->RunFrame(); \
} \
\
int main(int argc, char** argv) \
{ \
    app = new AppClass(); \
    if (!app->Init(Args::Parse(argc, argv))) \
        return 1; \
    emscripten_set_main_loop(FrameCallback, 0, 0); \
    return 0; \
}
#else
#define IMPLEMENT_MAIN(AppClass) \
App* app = nullptr; \
\
int main(int argc, char** argv) \
{ \
    SetMemoryDebug(); \
    app = new AppClass(); \
    if (!app->Init(Args::Parse(argc, argv))) \
        return 1; \
    while (app->RunFrame()) {} \
    app->Uninit(); \
    delete app; \
    return 0; \
}
#endif
