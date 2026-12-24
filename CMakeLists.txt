cmake_minimum_required(VERSION 3.16)
project(MakoRealm LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(MR_BUILD_TESTS "Build standalone C++ gameplay unit tests" ON)
option(MR_USE_WEB_HUD "Use sleek HTML5/Web overlay HUD on Emscripten" ON)

# Core gameplay logic (headless-safe, zero GL/SDL dependency for unit tests & server/engine reuse)
add_library(makorealm_core STATIC
    src/game/WorldTerrain.cpp
    src/game/GameState.cpp
)
target_include_directories(makorealm_core PUBLIC src)
target_compile_options(makorealm_core PRIVATE -Wall -Wextra -Wno-unused-parameter)

# Render + Engine + UI sources
set(MR_APP_SOURCES
    src/main.cpp
    src/render/Shader.cpp
    src/render/Texture.cpp
    src/render/Mesh.cpp
    src/render/Renderer.cpp
    src/audio/AudioSynth.cpp
    src/ui/HudRenderer.cpp
)

if(EMSCRIPTEN)
    set(MR_WASM_SOURCES
        src/main.cpp
        src/render/Shader.cpp
        src/render/Texture.cpp
        src/render/Mesh.cpp
        src/render/Renderer.cpp
        src/ui/HudRenderer.cpp
    )
    add_executable(makorealm ${MR_WASM_SOURCES})
    target_link_libraries(makorealm PRIVATE makorealm_core)
    target_include_directories(makorealm PRIVATE src)
    if(MR_USE_WEB_HUD)
        target_compile_definitions(makorealm PRIVATE MR_USE_WEB_HUD=1)
    endif()
    set_target_properties(makorealm PROPERTIES
        OUTPUT_NAME "makorealm"
        SUFFIX ".js"
    )
    target_compile_options(makorealm PRIVATE -O2)
    target_link_options(makorealm PRIVATE
        -O2
        -sUSE_WEBGL2=1
        -sFULL_ES3=1
        -sALLOW_MEMORY_GROWTH=1
        -sINITIAL_MEMORY=67108864
        -sEXPORTED_FUNCTIONS=['_mr_init','_mr_upload_sprite','_malloc','_free','_mr_set_joystick','_mr_tap_screen','_mr_camera_drag','_mr_camera_zoom','_mr_cast_ability','_mr_use_limit_break','_mr_use_item','_mr_craft_item','_mr_interact_nearest','_mr_accept_quests','_mr_toggle_auto_combat','_mr_set_combat_style','_mr_preview_character','_mr_create_character','_mr_open_creator','_mr_get_state_json','_mr_load_save_string','_mr_get_save_string','_mr_set_viewport']
        -sEXPORTED_RUNTIME_METHODS=['ccall','cwrap','UTF8ToString','stringToUTF8','lengthBytesUTF8','HEAPU8']
    )
elseif(ANDROID)
    # Built as a shared library loaded by SDL2 Android GameActivity
    add_library(makorealm SHARED ${MR_APP_SOURCES})
    target_link_libraries(makorealm PRIVATE makorealm_core SDL2 GLESv3 EGL log android)
    target_include_directories(makorealm PRIVATE src)
elseif(IOS)
    add_executable(makorealm MACOSX_BUNDLE ${MR_APP_SOURCES})
    target_link_libraries(makorealm PRIVATE makorealm_core SDL2::SDL2 "-framework OpenGLES" "-framework QuartzCore" "-framework UIKit" "-framework AudioToolbox" "-framework CoreAudio")
    target_include_directories(makorealm PRIVATE src)
else()
    # Native Desktop (Linux / macOS / Windows) with SDL2 + OpenGL ES 3.0
    find_package(SDL2 REQUIRED)
    add_executable(makorealm ${MR_APP_SOURCES})
    target_link_libraries(makorealm PRIVATE makorealm_core ${SDL2_LIBRARIES} GLESv2 EGL m)
    target_include_directories(makorealm PRIVATE src ${SDL2_INCLUDE_DIRS})
endif()

if(MR_BUILD_TESTS AND NOT EMSCRIPTEN AND NOT ANDROID AND NOT IOS)
    enable_testing()
    add_executable(makorealm_tests tests/test_gameplay.cpp)
    target_link_libraries(makorealm_tests PRIVATE makorealm_core m)
    target_include_directories(makorealm_tests PRIVATE src)
    add_test(NAME GameplayTests COMMAND makorealm_tests)
endif()
