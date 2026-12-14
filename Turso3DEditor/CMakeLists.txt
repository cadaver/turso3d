# For conditions of distribution and use, see copyright notice in License.txt

set (TARGET_NAME Turso3DEditor)

file (GLOB SOURCE_FILES *.h *.cpp)

add_library (${TARGET_NAME} STATIC ${SOURCE_FILES})

target_include_directories (${TARGET_NAME} PUBLIC .)
target_link_libraries (${TARGET_NAME} PUBLIC Turso3D)
