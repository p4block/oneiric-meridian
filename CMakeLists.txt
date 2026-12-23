cmake_minimum_required(VERSION 3.24)
project(worlds VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
find_package(Vulkan 1.1 REQUIRED COMPONENTS glslc)
find_package(SDL3 3.2 REQUIRED CONFIG)
find_package(glm CONFIG REQUIRED)
find_package(PNG REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(CAIRO REQUIRED IMPORTED_TARGET cairo)
find_package(Threads REQUIRED)
option(WORLDS_OPENXR "Enable PC VR when the OpenXR loader is available" ON)
if(WORLDS_OPENXR)
    find_package(OpenXR CONFIG QUIET)
endif()

add_library(landscape src/world.cpp src/terrain.cpp src/traveller.cpp src/long_quiet.cpp src/afterimage.cpp
                      src/painted_quarter.cpp src/pigments.cpp src/white_meridian.cpp src/vespers.cpp src/pilot.cpp src/vr.cpp)
target_link_libraries(landscape PUBLIC glm::glm-header-only Threads::Threads)
target_include_directories(landscape PUBLIC src)
target_compile_definitions(landscape PUBLIC GLM_FORCE_RADIANS GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_XYZW_ONLY)
target_compile_options(landscape PRIVATE -Wall -Wextra -Wpedantic)

add_library(worlds_runtime src/renderer.cpp src/audio.cpp src/interface.cpp)
target_include_directories(worlds_runtime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(worlds_runtime PUBLIC landscape SDL3::SDL3 Vulkan::Vulkan PNG::PNG PkgConfig::CAIRO)
target_compile_options(worlds_runtime PRIVATE -Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
add_executable(worlds src/main.cpp)
target_link_libraries(worlds PRIVATE worlds_runtime)
target_compile_options(worlds PRIVATE -Wall -Wextra -Wpedantic)
if(WORLDS_OPENXR AND TARGET OpenXR::openxr_loader)
    target_sources(worlds PRIVATE src/openxr.cpp src/vr_mode.cpp)
    set_source_files_properties(src/openxr.cpp PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
    target_link_libraries(worlds PRIVATE OpenXR::openxr_loader)
    target_compile_definitions(worlds PRIVATE WORLDS_OPENXR=1)
    message(STATUS "Worlds PC VR enabled (OpenXR + Vulkan)")
elseif(WORLDS_OPENXR)
    message(STATUS "OpenXR loader not found, building desktop only")
endif()

# Embed the shaders so the executable can be run from any working directory.
foreach(shader shadow.vert solid.vert solid.frag ground.vert ground.frag glow.vert glow.frag
               flora.vert flora.frag screen.vert atmosphere.frag finish.frag
               afterimage.vert afterimage.frag floodplain.frag
               festival.vert festival.frag powder.frag meridian.vert meridian.frag azure.frag
               vespers.vert vespers.frag waste.vert tempest.frag)
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}")
    set(generated "${CMAKE_CURRENT_BINARY_DIR}/${shader}.inc")
    add_custom_command(OUTPUT "${generated}"
        COMMAND Vulkan::glslc --target-env=vulkan1.1 --target-spv=spv1.3 -O -mfmt=c "${source}" -o "${generated}"
        DEPENDS "${source}" shaders/common.glsl shaders/land.glsl shaders/resolve.glsl shaders/ink.glsl shaders/vespers.glsl
        VERBATIM)
    target_sources(worlds_runtime PRIVATE "${generated}")
endforeach()
include(CTest)
if(BUILD_TESTING)
    add_executable(check_world tests/check_world.cpp)
    target_link_libraries(check_world PRIVATE landscape)
    add_test(NAME world COMMAND check_world)
    add_executable(check_vr tests/check_vr.cpp)
    target_link_libraries(check_vr PRIVATE landscape)
    add_test(NAME vr COMMAND check_vr)
endif()
