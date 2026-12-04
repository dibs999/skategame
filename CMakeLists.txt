cmake_minimum_required(VERSION 3.16)
project(skategame CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(SKATE_BUILD_GAME  "Build the game executable (needs SDL2, GLEW, OpenGL)" ON)
option(SKATE_BUILD_TESTS "Build CPU-only tests (needs only the GLEW headers)" ON)

if(MSVC)
    set(SKATE_WARN /W3)
else()
    set(SKATE_WARN -Wall -Wextra)
endif()

# World collision logic and the camera placement have no GL calls; shared by game and tests.
add_library(skate_world STATIC src/world_query.cpp src/world_layout.cpp src/camera.cpp)
target_include_directories(skate_world PUBLIC src)

# Skater simulation, Stick-Flick recognizer, Spot Challenges, Spot Builder, replay and
# ambient life (pedestrians, pigeons), also GL-free (only GL types from the GLEW header
# via game.h); shared by game and tests.
add_library(skate_sim STATIC src/game_sim.cpp src/flick.cpp src/challenge.cpp src/builder.cpp src/replay.cpp src/ambient.cpp)
target_link_libraries(skate_sim PUBLIC skate_world)

# Procedural sound synthesizer (no SDL, no GL); main.cpp feeds it to SDL audio.
add_library(skate_audio STATIC src/audio.cpp)
target_include_directories(skate_audio PUBLIC src)

if(SKATE_BUILD_GAME)
    find_package(SDL2 REQUIRED)
    find_package(OpenGL REQUIRED)
    find_package(GLEW REQUIRED)

    add_executable(skategame
        src/main.cpp
        src/world.cpp
        src/game.cpp
        src/texgen.cpp
    )
    target_include_directories(skategame PRIVATE ${SDL2_INCLUDE_DIRS} ${GLEW_INCLUDE_DIRS})
    target_link_libraries(skategame PRIVATE skate_sim skate_world skate_audio ${SDL2_LIBRARIES} GLEW::GLEW OpenGL::GL)
    target_compile_options(skategame PRIVATE -O2 ${SKATE_WARN})
    target_include_directories(skate_world PRIVATE ${GLEW_INCLUDE_DIRS})
    target_include_directories(skate_sim PRIVATE ${GLEW_INCLUDE_DIRS})
endif()

if(SKATE_BUILD_TESTS)
    # Only the GLEW headers are needed (types and declarations, no linking).
    if(NOT SKATE_BUILD_GAME)
        find_package(GLEW QUIET)
        if(GLEW_FOUND)
            target_include_directories(skate_world PRIVATE ${GLEW_INCLUDE_DIRS})
            target_include_directories(skate_sim PRIVATE ${GLEW_INCLUDE_DIRS})
        else()
            message(WARNING "GLEW headers not found: tests need GL/glew.h "
                            "(set GLEW_INCLUDE_DIR or see scripts/run_tests.sh)")
        endif()
    endif()
    enable_testing()
    add_executable(skategame_tests tests/test_world.cpp)
    target_link_libraries(skategame_tests PRIVATE skate_world)
    if(GLEW_FOUND)
        target_include_directories(skategame_tests PRIVATE ${GLEW_INCLUDE_DIRS})
    endif()
    target_compile_options(skategame_tests PRIVATE ${SKATE_WARN})
    add_test(NAME world COMMAND skategame_tests)

    add_executable(skategame_game_tests tests/test_game.cpp)
    target_link_libraries(skategame_game_tests PRIVATE skate_sim)
    if(GLEW_FOUND)
        target_include_directories(skategame_game_tests PRIVATE ${GLEW_INCLUDE_DIRS})
        target_link_libraries(skategame_game_tests PRIVATE GLEW::GLEW)
    endif()
    target_compile_options(skategame_game_tests PRIVATE ${SKATE_WARN})
    add_test(NAME game COMMAND skategame_game_tests)

    add_executable(skategame_systems_tests tests/test_systems.cpp)
    target_link_libraries(skategame_systems_tests PRIVATE skate_sim skate_audio)
    if(GLEW_FOUND)
        target_include_directories(skategame_systems_tests PRIVATE ${GLEW_INCLUDE_DIRS})
        target_link_libraries(skategame_systems_tests PRIVATE GLEW::GLEW)
    endif()
    target_compile_options(skategame_systems_tests PRIVATE ${SKATE_WARN})
    add_test(NAME systems COMMAND skategame_systems_tests)
endif()
