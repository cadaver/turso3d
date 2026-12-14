add_subdirectory (NinjaSnowWar)
add_subdirectory (Turso3DTest)

set_property(TARGET NinjaSnowWar PROPERTY FOLDER "Examples")
set_property(TARGET Turso3DTest PROPERTY FOLDER "Examples")

if (TURSO3D_EDITOR)
    add_subdirectory (Editor)
    set_property(TARGET Editor PROPERTY FOLDER "Examples")
endif ()
