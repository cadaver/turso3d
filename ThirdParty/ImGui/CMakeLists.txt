set (TARGET_NAME ImGui)

file (GLOB SOURCE_FILES *.h *.cpp)

add_library (${TARGET_NAME} ${SOURCE_FILES})
target_include_directories (${TARGET_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Use the engine's ImGui configuration, which routes file access through the engine (implemented in Turso3D/UI/UI.cpp)
target_compile_definitions (${TARGET_NAME} PUBLIC "IMGUI_USER_CONFIG=\"${PROJECT_SOURCE_DIR}/Turso3D/UI/ImGuiConfig.h\"")
