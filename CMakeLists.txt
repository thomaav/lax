cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

# The compiler and dependency toolchain are chosen by CMakePresets.json (or the command line), not here.
project(lax LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE INTERNAL "")

# The editor loads assets from "bin/assets/..." relative to the working directory, so run it from the build
# directory: ./bin/editor
set(LAX_OUTPUT_DIR ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${LAX_OUTPUT_DIR})
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

find_package(glfw3 REQUIRED)
find_package(glm REQUIRED)
find_package(assimp REQUIRED)
add_subdirectory("${CMAKE_SOURCE_DIR}/third_party/volk" volk)
add_subdirectory("${CMAKE_SOURCE_DIR}/third_party/SPIRV-Cross" spirv_cross)

set(imgui_SOURCE_DIR ${CMAKE_SOURCE_DIR}/third_party/imgui/)
add_library(imgui
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/imgui_demo.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp
)
target_compile_definitions(imgui PUBLIC IMGUI_IMPL_VULKAN_USE_VOLK=1)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR})
target_link_libraries(imgui PUBLIC volk glfw)

file(GLOB EDITOR_SOURCES "${PROJECT_SOURCE_DIR}/editor/*.cpp")
file(GLOB ASSETS_SOURCES "${PROJECT_SOURCE_DIR}/assets/*.cpp")
file(GLOB RENDERER_SOURCES "${PROJECT_SOURCE_DIR}/renderer/*.cpp")
file(GLOB UTILS_SOURCES "${PROJECT_SOURCE_DIR}/utils/*.cpp")
file(GLOB PLATFORM_SOURCES "${PROJECT_SOURCE_DIR}/platform/*.cpp")
file(GLOB VULKAN_BACKEND_SOURCES "${PROJECT_SOURCE_DIR}/renderer/vulkan/*.cpp")

add_executable(editor
  ${EDITOR_SOURCES}
  ${ASSETS_SOURCES}
  ${RENDERER_SOURCES}
  ${UTILS_SOURCES}
  ${PLATFORM_SOURCES}
  ${VULKAN_BACKEND_SOURCES}
)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(editor PRIVATE -Wall -Wextra)
endif()
target_link_libraries(editor
  glfw
  glm::glm
  volk
  assimp::assimp
  spirv-cross-core
  imgui
)
target_include_directories(editor PUBLIC ${CMAKE_SOURCE_DIR})

# Image decoding is far too slow unoptimized; always optimize stb, even in Debug builds.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  set_source_files_properties(${CMAKE_SOURCE_DIR}/assets/stb_impl.cpp PROPERTIES COMPILE_OPTIONS "-O2")
endif()

# Assets: copy everything except shader sources, which are compiled into the same tree below.
add_custom_target(copy_assets
  COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
          ${CMAKE_SOURCE_DIR}/assets/images ${LAX_OUTPUT_DIR}/assets/images
  COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
          ${CMAKE_SOURCE_DIR}/assets/models ${LAX_OUTPUT_DIR}/assets/models
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${CMAKE_SOURCE_DIR}/assets/shaders/metal_library.metal ${LAX_OUTPUT_DIR}/assets/shaders/metal_library.metal
)

# Shaders: compile each GLSL source to SPIR-V; only changed shaders are rebuilt.
find_program(GLSLANG_VALIDATOR glslangValidator HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin" REQUIRED)
file(GLOB SHADER_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/assets/shaders/*.vert"
  "${CMAKE_SOURCE_DIR}/assets/shaders/*.frag"
  "${CMAKE_SOURCE_DIR}/assets/shaders/*.comp"
)
set(SHADER_OUTPUTS)
foreach(shader ${SHADER_SOURCES})
  get_filename_component(shader_name ${shader} NAME)
  set(spirv ${LAX_OUTPUT_DIR}/assets/shaders/${shader_name}.spv)
  add_custom_command(
    OUTPUT ${spirv}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${LAX_OUTPUT_DIR}/assets/shaders
    COMMAND ${GLSLANG_VALIDATOR} -V ${shader} -o ${spirv}
    DEPENDS ${shader}
    COMMENT "Compiling shader ${shader_name}"
    VERBATIM
  )
  list(APPEND SHADER_OUTPUTS ${spirv})
endforeach()
add_custom_target(shaders DEPENDS ${SHADER_OUTPUTS})

add_dependencies(editor copy_assets shaders)
