# The NDK provides the Vulkan headers, loader stub and a host shader compiler.
if(NOT ANDROID_ABI STREQUAL "arm64-v8a")
    message(FATAL_ERROR "The standalone APK targets arm64-v8a")
endif()
find_library(vulkan_lib vulkan REQUIRED)
add_library(Vulkan::Vulkan SHARED IMPORTED)
set_target_properties(Vulkan::Vulkan PROPERTIES IMPORTED_LOCATION "${vulkan_lib}")
find_program(host_glslc glslc HINTS "${CMAKE_ANDROID_NDK}/shader-tools/linux-x86_64"
             NO_CMAKE_FIND_ROOT_PATH REQUIRED)
add_executable(Vulkan::glslc IMPORTED)
set_target_properties(Vulkan::glslc PROPERTIES IMPORTED_LOCATION "${host_glslc}")

# Both packages are unpacked by android/build.sh, outside the source tree.
add_library(glm::glm-header-only INTERFACE IMPORTED)
target_include_directories(glm::glm-header-only SYSTEM INTERFACE "${WORLDS_DEPS}/glm-1.0.1")
find_package(OpenXR CONFIG REQUIRED PATHS "${WORLDS_DEPS}/openxr"
             NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
