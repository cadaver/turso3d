set (TARGET_NAME MojoAL)

file (GLOB SOURCE_FILES *.h *.c)

add_library (${TARGET_NAME} ${SOURCE_FILES})

target_include_directories (${TARGET_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories (${TARGET_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/AL)
# Linked statically: prevents mojoal.c from marking the API dllexport, and al.h / alc.h in users from marking it dllimport
target_compile_definitions (${TARGET_NAME} PUBLIC AL_LIBTYPE_STATIC)
target_link_libraries (${TARGET_NAME} PRIVATE SDL3-static)
