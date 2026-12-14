# For conditions of distribution and use, see copyright notice in License.txt

set (TARGET_NAME Editor)

file (GLOB SOURCE_FILES *.h *.cpp)

add_executable (${TARGET_NAME} ${SOURCE_FILES})

target_link_libraries (${TARGET_NAME} Turso3D Turso3DEditor)

