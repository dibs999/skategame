cmake_minimum_required(VERSION 3.16)
project(skategame CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(SKATEGAME_SOURCES
    src/main.cpp
    src/renderer.cpp
    src/texgen.cpp
    src/skater_model.cpp
    src/world_props.cpp
    src/world.cpp
    src/world_downtown_uni.cpp
    src/world_park_mega.cpp
    src/world_waterfront_hill.cpp
    src/world_dam_suburbs.cpp
    src/world_harbor_island.cpp
    src/world_northside.cpp
    src/world_spots.cpp
    src/world_harbor_dress.cpp
    src/boats.cpp
    src/shore.cpp
    src/living_world.cpp
    src/crowd.cpp
    src/replay.cpp
    src/model_asset.cpp
    src/prop_models.cpp
    src/facade.cpp
    src/trees.cpp
    src/loose_props.cpp
    src/vehicle_mesh.cpp
    src/input.cpp
    src/flick_input.cpp
    src/tricks.cpp
    src/ragdoll.cpp
    src/camera.cpp
    src/game.cpp
    src/font.cpp
    src/hud.cpp
    src/menu.cpp
    src/audio.cpp
)

set(SKATEGAME_RESOURCES "")
if(WIN32)
    list(APPEND SKATEGAME_RESOURCES assets/win/skategame.rc)
endif()

add_executable(skategame ${SKATEGAME_SOURCES} ${SKATEGAME_RESOURCES})
target_include_directories(skategame PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

if(EMSCRIPTEN)
    set_target_properties(skategame PROPERTIES
        OUTPUT_NAME "skategame"
        SUFFIX ".js"
    )
    target_compile_options(skategame PRIVATE
        -O3
        -flto
        -Wall
        -sUSE_SDL=2
    )
    target_link_options(skategame PRIVATE
        -O3
        -flto
        -sUSE_SDL=2
        -sUSE_WEBGL2=1
        -sMIN_WEBGL_VERSION=2
        -sMAX_WEBGL_VERSION=2
        -sASSERTIONS=0
        -sMALLOC=emmalloc
        -sALLOW_MEMORY_GROWTH=1
        -sINITIAL_MEMORY=67108864
        -sEXPORTED_FUNCTIONS=_main,_skategame_resize,_skategame_toggle_menu,_skategame_toggle_guide
        -sEXPORTED_RUNTIME_METHODS=ccall
        "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/assets/textures@assets/textures"
        "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/assets/models@assets/models"
        "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts@assets/fonts"
    )
elseif(WIN32)
    option(SKATEGAME_STATIC_MINGW "Statically link MinGW runtime & GLEW into skategame.exe" OFF)

    set_target_properties(skategame PROPERTIES WIN32_EXECUTABLE TRUE)

    if(DEFINED SKATEGAME_WIN_SDL2_DIR AND DEFINED SKATEGAME_WIN_GLEW_DIR)
        target_include_directories(skategame PRIVATE
            "${SKATEGAME_WIN_SDL2_DIR}/include"
            "${SKATEGAME_WIN_SDL2_DIR}/include/SDL2"
            "${SKATEGAME_WIN_GLEW_DIR}/include"
        )
        target_compile_definitions(skategame PRIVATE GLEW_STATIC SDL_MAIN_HANDLED)
        target_link_libraries(skategame PRIVATE
            "${SKATEGAME_WIN_SDL2_DIR}/lib/libSDL2.dll.a"
            "${SKATEGAME_WIN_GLEW_DIR}/lib/libglew32s.a"
            opengl32
            gdi32
            user32
            shell32
            winmm
            imm32
            ole32
            oleaut32
            version
            uuid
            setupapi
        )
    else()
        find_package(SDL2 CONFIG REQUIRED)
        find_package(OpenGL REQUIRED)
        find_package(GLEW REQUIRED)
        target_compile_definitions(skategame PRIVATE SDL_MAIN_HANDLED)
        target_link_libraries(skategame PRIVATE
            $<IF:$<TARGET_EXISTS:SDL2::SDL2>,SDL2::SDL2,SDL2::SDL2-static>
            GLEW::GLEW
            OpenGL::GL
        )
    endif()

    if(MSVC)
        target_compile_definitions(skategame PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
        target_compile_options(skategame PRIVATE /O2 /W3 /MP)
        target_link_options(skategame PRIVATE /ENTRY:mainCRTStartup /MANIFEST:NO)
    else()
        target_compile_options(skategame PRIVATE -O3 -flto -Wall)
        target_link_options(skategame PRIVATE -O3 -flto -mwindows)
        if(SKATEGAME_STATIC_MINGW)
            target_link_options(skategame PRIVATE -static-libgcc -static-libstdc++)
        endif()
    endif()

    add_custom_command(TARGET skategame POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/textures"
            "$<TARGET_FILE_DIR:skategame>/assets/textures"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts"
            "$<TARGET_FILE_DIR:skategame>/assets/fonts"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/models"
            "$<TARGET_FILE_DIR:skategame>/assets/models"
    )
else()
    find_package(SDL2 REQUIRED)
    find_package(OpenGL REQUIRED)
    find_package(GLEW REQUIRED)

    target_include_directories(skategame PRIVATE
        ${SDL2_INCLUDE_DIRS}
        ${GLEW_INCLUDE_DIRS}
    )
    target_link_libraries(skategame PRIVATE
        ${SDL2_LIBRARIES}
        GLEW::GLEW
        OpenGL::GL
    )
    option(SKATEGAME_LTO "Link-time optimization (switch off for quick development builds)" ON)
    target_compile_options(skategame PRIVATE -O3 -Wall)
    if(SKATEGAME_LTO)
        target_compile_options(skategame PRIVATE -flto=auto)
        target_link_options(skategame PRIVATE -O3 -flto=auto)
    endif()

    option(SKATEGAME_TESTS "Build the headless gesture test" OFF)
    if(SKATEGAME_TESTS)
        enable_testing()
        add_executable(flick_test tests/flick_test.cpp src/flick_input.cpp)
        target_include_directories(flick_test PRIVATE src ${SDL2_INCLUDE_DIRS})
        target_link_libraries(flick_test PRIVATE ${SDL2_LIBRARIES})
        add_test(NAME flick_gestures COMMAND flick_test)
    endif()
endif()
