set (TARGET_NAME Tracy)

file (GLOB SOURCE_FILES *.cpp)

add_library (${TARGET_NAME} ${SOURCE_FILES})

if (TURSO3D_TRACY)
    target_compile_definitions(${TARGET_NAME} PUBLIC TRACY_ENABLE)
endif ()

target_include_directories (${TARGET_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_property(TARGET ${TARGET_NAME} PROPERTY FOLDER "ThirdParty")