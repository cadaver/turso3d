# For conditions of distribution and use, see copyright notice in License.txt

set (TARGET_NAME Turso3D)

# Macro to add files from a directory grouped to the solution file
macro (add_engine_directory DIRECTORY)
    file (GLOB DIR_FILES ${DIRECTORY}/*.h ${DIRECTORY}/*.c ${DIRECTORY}/*.cpp)
    get_filename_component (GROUP ${DIRECTORY} NAME)
    source_group ("${GROUP}" FILES ${DIR_FILES})
    list (APPEND SOURCE_FILES ${DIR_FILES})
endmacro ()

macro (add_engine_directory_group DIRECTORY GROUP)
    file (GLOB DIR_FILES ${DIRECTORY}/*.h ${DIRECTORY}/*.c ${DIRECTORY}/*.cpp)
    source_group ("${GROUP}" FILES ${DIR_FILES})
    list (APPEND SOURCE_FILES ${DIR_FILES})
endmacro ()

add_engine_directory (Audio)
add_engine_directory (Base)
add_engine_directory (Gfx)
add_engine_directory (Input)
add_engine_directory (IO)
add_engine_directory (Math)
add_engine_directory (Physics)
add_engine_directory (Render)
add_engine_directory (Resource)
add_engine_directory (Scene)
add_engine_directory (UI)
add_engine_directory_group (. "")

add_library (${TARGET_NAME} ${SOURCE_FILES})

# Define global preprocessor defines
target_compile_definitions(${TARGET_NAME} PUBLIC SDL_MAIN_HANDLED)
if (TURSO3D_EDITOR)
    target_compile_definitions(${TARGET_NAME} PUBLIC TURSO3D_EDITOR)
endif ()
if (TURSO3D_GLTF)
    target_compile_definitions(${TARGET_NAME} PUBLIC TURSO3D_GLTF)
endif ()

target_include_directories (${TARGET_NAME} PUBLIC .)

if (NOT EMSCRIPTEN)
    target_link_libraries (${TARGET_NAME} PUBLIC GLEW)
else ()
    # The default 64KB stack is too small for Jolt, as physics jobs run nested on the main thread without worker threads
    target_link_options (${TARGET_NAME} PUBLIC -sSTACK_SIZE=1048576)
endif ()
if (TURSO3D_GLTF)
    target_link_libraries (${TARGET_NAME} PUBLIC Cgltf)
endif ()

target_link_libraries (${TARGET_NAME} PUBLIC ImGui Jolt MeshOptimizer MojoAL SDL3-static STB Tracy)

if (WIN32)
    target_link_libraries (${TARGET_NAME} PUBLIC winmm opengl32)
elseif (APPLE)
    target_link_libraries (${TARGET_NAME} PUBLIC "-framework Carbon" "-framework Cocoa" "-framework OpenGL" "-framework AudioToolbox" "-framework AVFoundation" "-framework CoreAudio")
else ()
    target_link_libraries (${TARGET_NAME} PUBLIC -lGL -lpthread)
endif ()

