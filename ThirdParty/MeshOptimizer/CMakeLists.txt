set (TARGET_NAME MeshOptimizer)

file (GLOB SOURCE_FILES *.h *.cpp)

add_library (${TARGET_NAME} ${SOURCE_FILES})
target_include_directories (${TARGET_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
