cmake_minimum_required(VERSION 3.24)
project(f1_replay LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(EMSCRIPTEN)
  add_compile_options(-fwasm-exceptions)
  add_link_options(-fwasm-exceptions -sALLOW_MEMORY_GROWTH)
endif()

include(FetchContent)
FetchContent_Declare(json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa)
FetchContent_Declare(cgltf
  URL https://github.com/jkuhlmann/cgltf/archive/refs/tags/v1.15.tar.gz
  URL_HASH SHA256=84e352092e5cd6aab7f66de62ddb66beb5e6f18d412ca9d12950d7a55bfef25a)
FetchContent_MakeAvailable(json cgltf)

# Calculations only: no graphics, no platform code
add_library(f1core STATIC
  core/audio_mix.cpp core/hdri_sky.cpp core/soft_shadows.cpp core/surface_noise.cpp core/surface_recipes.cpp
  core/suspension.cpp core/terrain_deformation.cpp core/track_layout.cpp core/venues.cpp core/weather.cpp)
target_include_directories(f1core PUBLIC core)
if(NOT MSVC)
  target_compile_options(f1core PUBLIC -Wall -Wextra -Wno-missing-field-initializers)
  # Fused multiply-adds would make results drift from the JavaScript version
  target_compile_options(f1core PRIVATE -ffp-contract=off)
endif()

# Drawing: the same code for WebGL 2 and desktop OpenGL 4.1
add_library(f1gfx STATIC
  gfx/canvas.cpp gfx/color.cpp gfx/geometry.cpp gfx/linalg.cpp gfx/node.cpp gfx/orbit_controls.cpp gfx/renderer.cpp
  gfx/shader.cpp gfx/shader_library.cpp gfx/shapes.cpp gfx/sky_lighting.cpp gfx/texture.cpp)
target_include_directories(f1gfx PUBLIC gfx)
target_link_libraries(f1gfx PUBLIC f1core)
if(APPLE)
  target_link_libraries(f1gfx PUBLIC "-framework OpenGL")
elseif(NOT EMSCRIPTEN)
  find_package(OpenGL REQUIRED)
  target_link_libraries(f1gfx PUBLIC OpenGL::GL)
endif()

add_library(f1effects STATIC effects/cinematic.cpp effects/composite_shaders.cpp effects/effect_shaders.cpp effects/screen_effects.cpp)
target_include_directories(f1effects PUBLIC effects)
target_link_libraries(f1effects PUBLIC f1gfx)

add_library(f1scene STATIC
  scene/barriers.cpp scene/camera_rig.cpp scene/car_field.cpp scene/car_model.cpp scene/cars.cpp scene/circuit_replay.cpp scene/hdri_dome.cpp
  scene/landmarks.cpp scene/particles.cpp scene/replay_scene.cpp scene/scatter.cpp scene/scene_report.cpp scene/scenery.cpp
  scene/scenery_props.cpp scene/session.cpp scene/surface_library.cpp scene/terrain.cpp scene/track_mesh.cpp
  scene/track_objects.cpp scene/trackside.cpp scene/weather_fx.cpp)
target_include_directories(f1scene PUBLIC scene)
target_include_directories(f1scene SYSTEM PRIVATE ${cgltf_SOURCE_DIR})
target_link_libraries(f1scene PUBLIC f1effects nlohmann_json::nlohmann_json)

# Playback, the timing tower's numbers and sound, shared by the desktop app and the tests
add_library(f1player STATIC player/race_scenarios.cpp player/replay.cpp player/sound_bank.cpp player/sound_player.cpp player/sound_snapshot.cpp)
target_include_directories(f1player PUBLIC player)
target_link_libraries(f1player PUBLIC f1scene)

if(EMSCRIPTEN)
  # The browser page loads the result as it is, so it is kept in git next to the page
  add_executable(f1-replay web/bindings.cpp)
  target_link_libraries(f1-replay PRIVATE f1scene)
  target_link_options(f1-replay PRIVATE
    -sMODULARIZE -sEXPORT_ES6 -sENVIRONMENT=web -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sFILESYSTEM=0
    -sINITIAL_MEMORY=64MB -sSTACK_SIZE=1MB -sGL_ENABLE_GET_PROC_ADDRESS=0
    -sEXPORTED_FUNCTIONS=_malloc,_free
    -sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToNewUTF8,HEAPU8,HEAPF32,specialHTMLTargets)
  # The calculations alone, for the page's sound and for the Three.js scene
  add_executable(f1-maths web/maths_bindings.cpp)
  target_link_libraries(f1-maths PRIVATE f1core)
  target_link_options(f1-maths PRIVATE -lembind -sMODULARIZE -sEXPORT_ES6 -sENVIRONMENT=web,node -sFILESYSTEM=0)
  set_target_properties(f1-replay f1-maths PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../src/web/static/cpp)
endif()

# The desktop app needs SDL 3 and libcurl, and is left out when they are missing
if(NOT EMSCRIPTEN)
  find_package(SDL3 CONFIG QUIET)
  find_package(CURL QUIET)
endif()
if(SDL3_FOUND AND CURL_FOUND)
  FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1.tar.gz
    URL_HASH SHA256=ab054563b427b32d3096a1bd975813d355aaabecfeb537f13cfda9d1dedfe2af)
  FetchContent_MakeAvailable(imgui)
  add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp)
  target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR})
  target_link_libraries(imgui PUBLIC SDL3::SDL3)

  add_library(f1native STATIC
    native/app.cpp native/audio_output.cpp native/http_client.cpp native/hud.cpp native/hud_bars.cpp
    native/hud_dialogs.cpp native/hud_left.cpp native/hud_style.cpp native/hud_telemetry.cpp native/input.cpp
    native/replay_service.cpp native/weather_icon.cpp native/window.cpp)
  target_include_directories(f1native PUBLIC native)
  target_link_libraries(f1native PUBLIC f1player imgui CURL::libcurl)
  target_compile_definitions(f1native PUBLIC
    F1_CAR_MODEL="${CMAKE_CURRENT_SOURCE_DIR}/../src/web/static/models/f1-car.glb"
    F1_SOUNDS="${CMAKE_CURRENT_SOURCE_DIR}/../src/web/static/sounds")

  add_executable(f1-replay-desktop native/main.cpp)
  target_link_libraries(f1-replay-desktop PRIVATE f1native)
  # Needs a running replay server, so it is not part of ctest: app_test http://127.0.0.1:8765
  add_executable(app_test tests/app_test.cpp)
  target_link_libraries(app_test PRIVATE f1native)
elseif(NOT EMSCRIPTEN)
  message(STATUS "SDL3 or libcurl was not found, so the desktop app will not be built")
endif()

enable_testing()
if(NOT EMSCRIPTEN)
  add_subdirectory(track_engine)
  add_executable(circuit_replay_test tests/circuit_replay_test.cpp)
  target_link_libraries(circuit_replay_test PRIVATE f1scene)
  file(GLOB REPLAY_CIRCUITS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/track_engine/tracks/*.csv")
  add_test(NAME circuit_replay COMMAND circuit_replay_test ${REPLAY_CIRCUITS})
  add_executable(rendering_test tests/rendering_test.cpp)
  target_link_libraries(rendering_test PRIVATE f1scene)
  add_test(NAME rendering COMMAND rendering_test)
endif()
find_program(NODE node)
if(NODE)
  add_executable(parity_test tests/parity_test.cpp)
  target_link_libraries(parity_test PRIVATE f1core nlohmann_json::nlohmann_json)
  if(EMSCRIPTEN)
    target_link_options(parity_test PRIVATE -sNODERAWFS)
  endif()
  set(FIXTURES ${CMAKE_CURRENT_BINARY_DIR}/fixtures.json)
  add_test(NAME make_fixtures COMMAND ${NODE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/make_fixtures.mjs ${FIXTURES})
  add_test(NAME parity COMMAND parity_test ${FIXTURES})
  if(NOT EMSCRIPTEN)
    add_executable(player_test tests/player_test.cpp)
    target_link_libraries(player_test PRIVATE f1player)
    add_test(NAME player COMMAND player_test ${FIXTURES} ${CMAKE_CURRENT_SOURCE_DIR}/../src/web/static/sounds)
    set_tests_properties(player PROPERTIES FIXTURES_REQUIRED js_outputs)
  endif()
  set_tests_properties(make_fixtures PROPERTIES FIXTURES_SETUP js_outputs)
  set_tests_properties(parity PROPERTIES FIXTURES_REQUIRED js_outputs)
endif()
