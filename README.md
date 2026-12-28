# Turso3D

Experimental C++ 3D / game engine technology partially based on the Urho3D codebase. Expected to remain in an immature or "toy" state for the time being. Development including some library integrations and editor assisted by Claude Opus 5.5.

- OpenGL 3.3 (WebGL2 on web build) / SDL3
- Forward+ rendering, currently up to 255 lights in view
- Hybrid node / component scene model; nodes can contain drawable, physical and logic components, one per category
- Multithreading to speed up view preparation, as well as running physics, animation and threadable logic updates concurrently with rendering
- Caching of static shadow maps
- Software rasterized occlusion that works on both the octree hierarchy and individual drawables
- Automatic static instancing (both opaque and alpha), skinned instancing (not on WebGL2) and merging of billboard draws with same state
- Rendering of linked sub-views like reflections
- SSAO
- Library integrations: cgltf for GLB/GLTF loading, Dear ImGui for UI, Jolt for physics, meshoptimizer for occluder model generation and MojoAL for positional audio
- NinjaSnowWar from Urho3D ported as a C++ example game
- Basic scene editor

## Building

Execute one of the provided CMake scripts to generate build files in .build subdirectory (will be created).

For a web build, have the Emscripten SDK environment prepared before invoking CMake. After building, serve the Turso3DTest.html or NinjaSnowWar.html page from the Bin directory to run.

### CMake build options

- TURSO3D_TRACY compiles in Tracy profiling. Default is disabled.
- TURSO3D_EDITOR compiles the editor & includes it in NinjaSnowWar (-editor command line option to run.) Default is enabled, except for Web builds.
- TURSO3D_GLTF compiles in GLTF loading support. Default is enabled.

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

## Scene editor

The Turso3DEditor static library contains the editor. When enabled, it is built both as standalone example (which can only edit Turso3D built-in components), and as an integration example inside NinjaSnowWar (start with -editor command line option). This allows playing the game from inside the editor and editing also the game-specific components.

Click a node in the hierarchy or the viewport to select. Ctrl+click adds or removes a selection, and Shift+click in the hierarchy selects a range. Deleting, duplicating and dragging to another parent in the hierarchy apply to all selected nodes. The inspector shows a single selected node only. Select the Scene from the hierarchy top to edit the scene-global settings.

Selected nodes can be moved, rotated and scaled with the gizmo handles. If multiselected, they are transformed around their average position. W, E and R select the mode and X toggles between world and local axes. Snapping can be enabled from the toolbar, or temporarily by holding Ctrl. Escape cancels dragging.

Use Ctrl+Z to undo and Ctrl+Y to redo. If an editor subclass modifies the scene directly, call BeginEdit() and CommitEdit() of SceneDocument around the modification to make it an undo step.

The asset browser at the bottom shows the contents of the resource directories, with previews of models, materials and textures. Double-click a directory or a GLTF file to see inside. Models, GLTF and node files can be dragged to the viewport or to the hierarchy, materials to an object in either, and assets to matching fields in the inspector. The right mouse button shows more actions. Use Refresh after files have changed on disk; resources that are already loaded are not reloaded.

F5 plays the scene inside the editor, pressing it again stops. F6 pauses and F7 runs a single frame. Playing happens in a copy of the scene, so whatever the game or you change in it is discarded. By default only physics, animation and logic components run. To run a whole game, override BeginPlay(), EndPlay(), UpdatePlay(), PlayCamera() and DrawPlayUI() in the EditorApp subclass. The game then receives the keyboard and mouse until Esc is pressed, and again after clicking in the viewport. F8 switches between the game's camera and the editor's camera, with which the running scene can be examined and modified.

By default the inspector lists the attributes of each object, using the ranges, descriptions and enum names given when registering them. To customize this, override RegisterEditors() in the EditorApp subclass.

The Tools menu has two asset operations. Create occluder model simplifies the selected static model's model into an occluder model with chosen triangle count, error limit, geometries and options, saves it next to the model's file with an _Occluder suffix, and assigns it. Save GLTF resources saves the models, materials, textures and animations inside a GLTF file as separate files: textures in their original format, and materials referring to the saved textures.

A logic component's Init() runs both when it is created and when it is loaded. If Init() creates other components or nodes, it should create only the missing ones, as loaded components already have their saved, possibly edited settings. The NinjaSnowWar actors are examples.

## Web test builds

<a href="https://cadaver.github.io/turso3d/Turso3DTest.html">Turso3DTest</a><br>
<a href="https://cadaver.github.io/turso3d/NinjaSnowWar.html">NinjaSnowWar</a><br>
