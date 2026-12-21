cmake_minimum_required(VERSION 3.25)

project(gloomvault LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(GV_BUILD_TESTS "Build unit tests" ON)

if(MSVC)
    set(GV_WARNINGS /W4 /permissive-)
else()
    set(GV_WARNINGS -Wall -Wextra -Wpedantic -Wshadow)
endif()

# Engine core + software renderer: no SDL dependency, unit-testable headlessly.
add_library(gv_core
    src/core/palette.cpp
    src/core/console.cpp
    src/core/png.cpp
    src/core/map_parser.cpp
    src/render/texture.cpp
    src/render/world.cpp
    src/render/renderer.cpp
    src/render/test_room.cpp
    src/render/level.cpp
    src/render/icons.cpp
    src/render/hud.cpp
    src/render/mesh.cpp
    src/game/trace.cpp
    src/game/pmove.cpp
    src/game/game.cpp
    src/game/combat.cpp
    src/game/monsters.cpp
    src/game/scene.cpp
    src/render/models.cpp
    src/audio/mixer.cpp
    src/audio/synth.cpp
)
target_include_directories(gv_core PUBLIC src)
target_compile_options(gv_core PRIVATE ${GV_WARNINGS})

# Level compiler: .map -> .lvl (CSG, BSP, portals, leak check, lightmaps).
add_library(gv_compiler
    src/compiler/winding.cpp
    src/compiler/compiler.cpp
    src/compiler/light.cpp
)
target_link_libraries(gv_compiler PUBLIC gv_core)
target_compile_options(gv_compiler PRIVATE ${GV_WARNINGS})

add_executable(mapc tools/mapc/main.cpp)
target_link_libraries(mapc PRIVATE gv_compiler)
target_compile_options(mapc PRIVATE ${GV_WARNINGS})

# Recompile maps/*.map into maps/*.lvl whenever the map or the compiler changes.
file(GLOB GV_MAPS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/maps/*.map)
set(GV_LEVELS)
foreach(map ${GV_MAPS})
    get_filename_component(name ${map} NAME_WE)
    set(lvl ${CMAKE_SOURCE_DIR}/maps/${name}.lvl)
    add_custom_command(
        OUTPUT ${lvl}
        COMMAND mapc ${map} ${lvl}
        DEPENDS mapc ${map}
        COMMENT "Compiling map ${name}"
        VERBATIM)
    list(APPEND GV_LEVELS ${lvl})
endforeach()
add_custom_target(maps ALL DEPENDS ${GV_LEVELS})

find_package(SDL3 CONFIG REQUIRED)

add_executable(gloomvault
    src/main.cpp
    src/platform/video.cpp
    src/platform/audio.cpp
)
target_link_libraries(gloomvault PRIVATE gv_core SDL3::SDL3)
target_compile_options(gloomvault PRIVATE ${GV_WARNINGS})

if(GV_BUILD_TESTS)
    enable_testing()
    add_executable(gv_tests
        tests/test_main.cpp
        tests/test_palette.cpp
        tests/test_console.cpp
        tests/test_render.cpp
        tests/test_compiler.cpp
        tests/test_movement.cpp
        tests/test_entities.cpp
        tests/test_combat.cpp
        tests/test_level.cpp
    )
    target_link_libraries(gv_tests PRIVATE gv_compiler)
    target_compile_definitions(gv_tests PRIVATE GV_TEST_MAPS="${CMAKE_SOURCE_DIR}/tests/maps")
    target_compile_options(gv_tests PRIVATE ${GV_WARNINGS})
    add_test(NAME gv_tests COMMAND gv_tests)
endif()
