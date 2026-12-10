cmake_minimum_required(VERSION 3.16)
project(martian_seas CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# raylib: use an installed copy if there is one, otherwise download it.
find_package(raylib 5.0 QUIET)
if(NOT raylib_FOUND)
  include(FetchContent)
  set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG 5.5
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(raylib)
endif()

# Downloadable builds start the game itself (main.cpp's BLACKHOLE flag stays as
# it is in the source) and, on Windows, open without a console window.
option(MARTIAN_SEAS_FORCE_GAME "Always start the game, whatever BLACKHOLE says in main.cpp" OFF)

function(martian_seas_platform target)
  if(MARTIAN_SEAS_FORCE_GAME)
    target_compile_definitions(${target} PRIVATE MARTIAN_SEAS_FORCE_GAME)
    if(WIN32)
      set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE ON)
      if(MSVC)
        target_link_options(${target} PRIVATE /ENTRY:mainCRTStartup)
      endif()
    endif()
  endif()
  if(WIN32)
    target_link_libraries(${target} PRIVATE ws2_32)
  endif()
  if(MSVC)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
  endif()
  if(APPLE)
    # Look for libraries shipped next to the program (the macOS download's Vulkan loader).
    set_target_properties(${target} PROPERTIES BUILD_RPATH "@executable_path" INSTALL_RPATH "@executable_path")
    target_link_libraries(${target} PRIVATE "-framework CoreFoundation")  # the system language
  endif()
endfunction()

# The game code is shared; each renderer adds its own files.
file(GLOB GAME_SOURCES ${CMAKE_SOURCE_DIR}/cpp/*.cpp)
file(GLOB GL_SOURCES ${CMAKE_SOURCE_DIR}/cpp/gl/*.cpp)
add_executable(martian_seas ${GAME_SOURCES} ${GL_SOURCES})
target_include_directories(martian_seas PRIVATE ${CMAKE_SOURCE_DIR}/cpp)
find_package(OpenGL REQUIRED)
target_link_libraries(martian_seas PRIVATE raylib OpenGL::GL)
target_compile_definitions(martian_seas PRIVATE MARTIAN_SEAS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets")
martian_seas_platform(martian_seas)
if(MSVC)
  target_compile_options(martian_seas PRIVATE /W3)
else()
  target_compile_options(martian_seas PRIVATE -Wall -Wextra)
endif()
if(UNIX AND NOT APPLE)
  target_link_libraries(martian_seas PRIVATE m pthread dl)
endif()
if(APPLE)
  target_link_libraries(martian_seas PRIVATE "-framework OpenGL" "-framework Cocoa" "-framework IOKit" "-framework CoreVideo")
endif()

# Copy the textures and fonts next to the program.
add_custom_command(TARGET martian_seas POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:martian_seas>/assets)

# ---------------------------------------------------------------------------
# martian_seas_vk: the same game drawn with Vulkan 1.3. It needs the Vulkan
# headers and loader, glslangValidator (both come with the Vulkan SDK) and GLFW.
# raylib's headers are still used for its types and maths, not its renderer.
option(MARTIAN_SEAS_VULKAN "Also build martian_seas_vk, the Vulkan version" ON)
if(MARTIAN_SEAS_VULKAN)
  find_package(Vulkan QUIET)
  find_program(GLSLANG_VALIDATOR glslangValidator HINTS $ENV{VULKAN_SDK}/bin $ENV{VULKAN_SDK}/Bin)
  if(NOT Vulkan_FOUND OR NOT GLSLANG_VALIDATOR)
    message(STATUS "Martian Seas: skipping the Vulkan version (install the Vulkan SDK: headers, loader and glslangValidator)")
  else()
    # GLFW: the one built inside raylib, an installed copy, or a download.
    if(NOT TARGET glfw)
      find_package(glfw3 3.3 QUIET)
    endif()
    if(NOT TARGET glfw)
      include(FetchContent)
      set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
      set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
      set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
      FetchContent_Declare(glfw
        GIT_REPOSITORY https://github.com/glfw/glfw.git
        GIT_TAG 3.4
        GIT_SHALLOW TRUE)
      FetchContent_MakeAvailable(glfw)
    endif()

    # Shaders: GLSL 450 compiled to SPIR-V headers at build time.
    set(VK_SHADER_DIR ${CMAKE_SOURCE_DIR}/cpp/vk/shaders)
    set(VK_SHADER_OUT ${CMAKE_BINARY_DIR}/vk_shaders)
    file(MAKE_DIRECTORY ${VK_SHADER_OUT})
    set(VK_SHADER_HEADERS "")
    foreach(shader mesh.vert depth.vert batch.vert quad.vert batch.frag lit.frag sky.frag planet.frag down.frag up.frag post.frag)
      string(REPLACE "." "_" stem ${shader})
      add_custom_command(
        OUTPUT ${VK_SHADER_OUT}/${stem}.h
        COMMAND ${GLSLANG_VALIDATOR} -V --target-env vulkan1.3 --vn spv_${stem} -o ${VK_SHADER_OUT}/${stem}.h ${VK_SHADER_DIR}/${shader}
        DEPENDS ${VK_SHADER_DIR}/${shader} ${VK_SHADER_DIR}/common.glsl
        COMMENT "SPIR-V ${shader}"
        VERBATIM)
      list(APPEND VK_SHADER_HEADERS ${VK_SHADER_OUT}/${stem}.h)
    endforeach()

    file(GLOB VK_SOURCES ${CMAKE_SOURCE_DIR}/cpp/vk/*.cpp)
    add_executable(martian_seas_vk ${GAME_SOURCES} ${VK_SOURCES} ${VK_SHADER_HEADERS})
    target_include_directories(martian_seas_vk PRIVATE ${CMAKE_SOURCE_DIR}/cpp ${CMAKE_SOURCE_DIR}/cpp/vk ${VK_SHADER_OUT})
    target_include_directories(martian_seas_vk SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/cpp/vk/third_party
                               $<TARGET_PROPERTY:raylib,INTERFACE_INCLUDE_DIRECTORIES>)
    target_compile_definitions(martian_seas_vk PRIVATE MARTIAN_SEAS_VULKAN MARTIAN_SEAS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets")
    target_link_libraries(martian_seas_vk PRIVATE Vulkan::Vulkan glfw)
    martian_seas_platform(martian_seas_vk)
    if(MSVC)
      target_compile_options(martian_seas_vk PRIVATE /W3)
    else()
      target_compile_options(martian_seas_vk PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
    endif()
    if(UNIX AND NOT APPLE)
      target_link_libraries(martian_seas_vk PRIVATE m pthread dl)
    endif()
    add_custom_command(TARGET martian_seas_vk POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:martian_seas_vk>/assets)
  endif()
endif()
