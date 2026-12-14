# For conditions of distribution and use, see copyright notice in License.txt

set (TARGET_NAME Editor)

file (GLOB SOURCE_FILES *.h *.cpp)

add_executable (${TARGET_NAME} ${SOURCE_FILES})

target_link_libraries (${TARGET_NAME} Turso3DEditor)

if (WIN32)
    target_link_libraries (${TARGET_NAME} winmm opengl32)
elseif (APPLE)
    target_link_libraries (${TARGET_NAME} "-framework Carbon" "-framework Cocoa" "-framework OpenGL")
else ()
    target_link_libraries (${TARGET_NAME} -lGL -lpthread)
endif ()
