# Turso3D

Experimental C++ 3D / game engine technology partially based on the Urho3D codebase. Expected to remain in an immature or "toy" state for the time being.

- OpenGL 3.3 (WebGL2 on web build) / SDL3
- Forward+ rendering, currently up to 255 lights in view
- Hybrid node / component scene model; nodes can contain drawable, physical and logic components, one per category
- Multithreading to speed up view preparation, as well as running physics, animation and threadable logic updates concurrently with rendering
- Caching of static shadow maps
- Software rasterized occlusion that works on both the octree hierarchy and individual drawables
- Skinned instancing (not on WebGL2) and merging of billboard draws with same state
- SSAO
- Library integrations: cgltf for GLB/GLTF loading, Dear ImGui for UI, Jolt for physics, meshoptimizer for occluder model generation and MojoAL for positional audio
- NinjaSnowWar from Urho3D ported as a C++ example game

## Building

Execute one of the provided CMake scripts to generate build files in .build subdirectory (will be created). Execute with command line option -DTURSO3D_TRACY=1
to enable Tracy profiling.

For a web build, have the Emscripten SDK environment prepared before invoking CMake. After building, serve the Turso3DTest.html or NinjaSnowWar.html page from the Bin directory to run.

## Turso3DTest controls

- WSAD + mouse to move & look
- SHIFT move faster
- Left mouse to spawn boxes in the physics scene
- F1-F4 switch scene preset (lights, many cubes, animated models, physics)
- F5 save scene
- F9 load scene
- SPACE toggle scene animation
- TAB toggle debug UI
- 1 toggle shadow modes
- 2 toggle SSAO
- 3 toggle occlusion culling
- 4 toggle renderer debug draw
- 5 toggle physics debug draw
- 6 toggle occlusion debug draw
- 7 toggle shadowmap debug draw
- 8 toggle rendering stats
- F toggle windowed and borderless fullscreen
- M toggle between 4x MSAA and no MSAA
- V toggle vsync
- ESC exit

## NinjaSnowWar controls

- WSAD + mouse to move & look
- Left mouse to attack
- SPACE jump
- F5 save game
- F9 load game
- P pause game
- K end game
- V toggle sync
- F toggle windowed and borderless fullscreen
- ESC exit

## Web test builds

<a href="https://cadaver.github.io/turso3d/Turso3DTest.html">Turso3DTest</a><br>
<a href="https://cadaver.github.io/turso3d/NinjaSnowWar.html">NinjaSnowWar</a><br>
