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

add_definitions (-DSDL_MAIN_HANDLED)

if (TURSO3D_TRACY)
    add_definitions (-DTRACY_ENABLE)
endif ()

add_library (${TARGET_NAME} ${SOURCE_FILES})

target_include_directories (${TARGET_NAME} PUBLIC .)

if (NOT EMSCRIPTEN)
    target_link_libraries (${TARGET_NAME} PUBLIC GLEW)
endif ()

target_link_libraries (${TARGET_NAME} PUBLIC Cgltf ImGui Jolt MeshOptimizer MojoAL SDL3-static STB Tracy)
