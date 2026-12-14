# For conditions of distribution and use, see copyright notice in License.txt

set (TARGET_NAME NinjaSnowWar)

file (GLOB SOURCE_FILES *.h *.cpp)
file (GLOB EDITOR_SOURCE_FILES Editor/*.h Editor/*.cpp)

if (EMSCRIPTEN)
    set (CMAKE_EXE_LINKER_FLAGS "-s USE_WEBGL2=1 -s ALLOW_MEMORY_GROWTH --preload-file ${PROJECT_SOURCE_DIR}/Bin/Data@Data")
    set (CMAKE_EXECUTABLE_SUFFIX ".html")
endif ()

# If editor enabled, compile the game-specific editor app (-editor command line option)
if (TURSO3D_EDITOR)
    list(APPEND SOURCE_FILES ${EDITOR_SOURCE_FILES})
    source_group ("Editor" FILES ${EDITOR_SOURCE_FILES})
endif ()

add_executable (${TARGET_NAME} ${SOURCE_FILES})

target_link_libraries (${TARGET_NAME} Turso3D)
# If editor enabled, link it with the game
if (TURSO3D_EDITOR)
    target_link_libraries (${TARGET_NAME} Turso3DEditor)
endif ()

if (WIN32)
    target_link_libraries (${TARGET_NAME} winmm opengl32)
elseif (APPLE)
    target_link_libraries (${TARGET_NAME} "-framework Carbon" "-framework Cocoa" "-framework OpenGL")
else ()
    target_link_libraries (${TARGET_NAME} -lGL -lpthread)
endif ()
