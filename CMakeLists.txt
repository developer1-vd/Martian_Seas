cmake_minimum_required(VERSION 3.16)
project(martian_seas VERSION 1.3.0 LANGUAGES CXX C)
# Shown on the start screen; players must have the same version to play together.
add_compile_definitions(MARTIAN_SEAS_VERSION="${PROJECT_VERSION}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# The match server (cpp/server/main.cpp): no window, no graphics, no sound.
# It is built with the game, or on its own (on a server, see server/README.md):
#   cmake -B build -DMARTIAN_SEAS_SERVER_ONLY=ON && cmake --build build
option(MARTIAN_SEAS_SERVER_ONLY "Build only martian_seas_server" OFF)
set(SERVER_SOURCES addons space world vehicles helpers i18n accounts json censor net emotes body clip gunlook)
list(TRANSFORM SERVER_SOURCES PREPEND ${CMAKE_SOURCE_DIR}/cpp/)
list(TRANSFORM SERVER_SOURCES APPEND .cpp)
function(martian_seas_server)
  add_executable(martian_seas_server ${CMAKE_SOURCE_DIR}/cpp/server/main.cpp ${SERVER_SOURCES})
  target_include_directories(martian_seas_server PRIVATE ${CMAKE_SOURCE_DIR}/cpp)
  find_package(Threads REQUIRED)
  target_link_libraries(martian_seas_server PRIVATE Threads::Threads)
  if(WIN32)
    target_link_libraries(martian_seas_server PRIVATE ws2_32)
  endif()
  if(APPLE)
    target_link_libraries(martian_seas_server PRIVATE "-framework CoreFoundation")
  endif()
  if(MSVC)
    target_compile_definitions(martian_seas_server PRIVATE _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
  endif()
endfunction()
if(MARTIAN_SEAS_SERVER_ONLY)
  martian_seas_server()
  return()
endif()
if(NOT EMSCRIPTEN)
  martian_seas_server()
endif()

# The browser demo (GitHub Pages) is built with Emscripten: emcmake cmake ...
if(EMSCRIPTEN)
  set(PLATFORM "Web" CACHE STRING "" FORCE)
  set(OPENGL_VERSION "ES 3.0" CACHE STRING "" FORCE)
  set(MARTIAN_SEAS_VULKAN OFF CACHE BOOL "" FORCE)
endif()

# raylib: use an installed copy if there is one, otherwise download it.
if(NOT EMSCRIPTEN)
  find_package(raylib 5.0 QUIET)
endif()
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

# miniaudio, for voice chat: raylib's copy, or a download when raylib is installed.
if(EMSCRIPTEN)
  # no voice chat in the browser demo
elseif(DEFINED raylib_SOURCE_DIR AND EXISTS ${raylib_SOURCE_DIR}/src/external/miniaudio.h)
  set(MINIAUDIO_DIR ${raylib_SOURCE_DIR}/src/external)
else()
  include(FetchContent)
  FetchContent_Declare(miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG 0.11.21
    GIT_SHALLOW TRUE)
  FetchContent_Populate(miniaudio)
  set(MINIAUDIO_DIR ${miniaudio_SOURCE_DIR})
endif()

# mbedTLS, for HTTPS to an online-accounts server outside the home network.
if(NOT EMSCRIPTEN)
  include(FetchContent)
  set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
  set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
  set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
  set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)
  FetchContent_Declare(mbedtls
    URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.2/mbedtls-3.6.2.tar.bz2
    URL_HASH SHA256=8b54fb9bcf4d5a7078028e0520acddefb7900b3e66fec7f7175bb5b7d85ccdca)
  FetchContent_MakeAvailable(mbedtls)
endif()

# Downloadable builds start the game itself (main.cpp's BLACKHOLE flag stays as
# it is in the source) and, on Windows, open without a console window.
option(MARTIAN_SEAS_FORCE_GAME "Always start the game, whatever BLACKHOLE says in main.cpp" OFF)

# The app icon (made by tools/make_icon.py) and how each system is given it:
# Windows a resource in the .exe, macOS an .app bundle, Linux the window icon
# (set by the game) plus the .desktop entry in packaging/linux.
set(MS_ICON_DIR ${CMAKE_SOURCE_DIR}/assets/icon)
if(WIN32)
  enable_language(RC)
endif()

function(martian_seas_platform target display_name)
  if(EMSCRIPTEN)
    return()
  endif()
  # voice chat
  target_sources(${target} PRIVATE ${CMAKE_SOURCE_DIR}/cpp/miniaudio_impl.c)
  set_source_files_properties(${CMAKE_SOURCE_DIR}/cpp/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
  target_include_directories(${target} SYSTEM PRIVATE ${MINIAUDIO_DIR})
  target_compile_definitions(${target} PRIVATE MA_NO_ENCODING MA_NO_DECODING MA_NO_GENERATION MA_NO_RESOURCE_MANAGER
                             MA_NO_NODE_GRAPH MA_NO_ENGINE)
  if(APPLE)
    target_link_libraries(${target} PRIVATE "-framework CoreAudio" "-framework AudioToolbox")
  endif()
  if(WIN32)
    set(MS_ICON ${MS_ICON_DIR}/martian_seas.ico)
    set(MS_DISPLAY_NAME "${display_name}")
    set(MS_TARGET ${target})
    configure_file(${CMAKE_SOURCE_DIR}/packaging/windows/martian_seas.rc.in ${CMAKE_BINARY_DIR}/${target}.rc @ONLY)
    target_sources(${target} PRIVATE ${CMAKE_BINARY_DIR}/${target}.rc)
  endif()
  if(APPLE)
    # An .app bundle: the Finder and the Dock show the icon, and the game finds
    # its assets in Contents/Resources.
    set(icns ${MS_ICON_DIR}/martian_seas.icns)
    string(REPLACE "_" "-" bundle_id ${target})  # bundle ids may not contain "_"
    target_sources(${target} PRIVATE ${icns})
    set_source_files_properties(${icns} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(${target} PROPERTIES
      MACOSX_BUNDLE ON
      MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/packaging/macos/Info.plist.in
      MACOSX_BUNDLE_BUNDLE_NAME "${display_name}"
      MACOSX_BUNDLE_EXECUTABLE_NAME ${target}
      MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.martianseas.${bundle_id}"
      MACOSX_BUNDLE_ICON_FILE martian_seas.icns
      MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
      MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
  endif()
  if(MARTIAN_SEAS_FORCE_GAME)
    target_compile_definitions(${target} PRIVATE MARTIAN_SEAS_FORCE_GAME)
    if(WIN32)
      set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE ON)
      if(MSVC)
        target_link_options(${target} PRIVATE /ENTRY:mainCRTStartup)
      endif()
    endif()
  endif()
  target_link_libraries(${target} PRIVATE mbedtls mbedx509 mbedcrypto)
  if(WIN32)
    target_link_libraries(${target} PRIVATE ws2_32 crypt32 bcrypt)
  endif()
  if(MSVC)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
  endif()
  if(APPLE)
    # Look for libraries shipped in the bundle's Frameworks folder or next to the
    # program (the macOS download's Vulkan loader).
    set_target_properties(${target} PROPERTIES
      BUILD_RPATH "@executable_path/../Frameworks;@executable_path"
      INSTALL_RPATH "@executable_path/../Frameworks;@executable_path")
    target_link_libraries(${target} PRIVATE "-framework CoreFoundation")  # the system language
  endif()
endfunction()

# PROTECTED: the tamper check (cpp/protected/README.md). The code's fingerprint is
# worked out again at every build, and the game is built with it.
set(MS_GEN_DIR ${CMAKE_BINARY_DIR}/gen)
add_custom_target(ms_fingerprint ALL
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${MS_GEN_DIR}/ms_fingerprint.hpp -P ${CMAKE_SOURCE_DIR}/cmake/fingerprint.cmake
  BYPRODUCTS ${MS_GEN_DIR}/ms_fingerprint.hpp
  COMMENT "Fingerprint of the code"
  VERBATIM)
function(martian_seas_protect target)
  target_sources(${target} PRIVATE ${CMAKE_SOURCE_DIR}/cpp/protected/integrity.cpp ${CMAKE_SOURCE_DIR}/cpp/protected/tweetnacl.c)
  set_source_files_properties(${CMAKE_SOURCE_DIR}/cpp/protected/tweetnacl.c PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
  target_include_directories(${target} PRIVATE ${MS_GEN_DIR})
  add_dependencies(${target} ms_fingerprint)
endfunction()

# The game code is shared; each renderer adds its own files.
file(GLOB GAME_SOURCES ${CMAKE_SOURCE_DIR}/cpp/*.cpp)
file(GLOB GL_SOURCES ${CMAKE_SOURCE_DIR}/cpp/gl/*.cpp)
add_executable(martian_seas ${GAME_SOURCES} ${GL_SOURCES})
target_include_directories(martian_seas PRIVATE ${CMAKE_SOURCE_DIR}/cpp)
if(EMSCRIPTEN)
  # A web page: martian_seas.html/.js/.wasm/.data, the assets packed into the .data file.
  target_link_libraries(martian_seas PRIVATE raylib)
  target_compile_definitions(martian_seas PRIVATE MARTIAN_SEAS_FORCE_GAME)
  set_target_properties(martian_seas PROPERTIES SUFFIX ".html")
  target_link_options(martian_seas PRIVATE
    -sUSE_GLFW=3 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sASYNCIFY -sASYNCIFY_STACK_SIZE=65536
    -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=134217728 -sSTACK_SIZE=1048576 -sFORCE_FILESYSTEM=1 -lidbfs.js
    -sEXPORTED_RUNTIME_METHODS=[FS,ENV,IDBFS]
    "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/assets/textures@/assets/textures"
    "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/assets/fonts@/assets/fonts"
    "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/assets/addons@/assets/addons"
    "SHELL:--shell-file ${CMAKE_SOURCE_DIR}/web/shell.html")
  set_property(TARGET martian_seas APPEND PROPERTY LINK_DEPENDS ${CMAKE_SOURCE_DIR}/web/shell.html)
else()
  find_package(OpenGL REQUIRED)
  target_link_libraries(martian_seas PRIVATE raylib OpenGL::GL)
endif()
target_compile_definitions(martian_seas PRIVATE MARTIAN_SEAS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets")
martian_seas_platform(martian_seas "Martian Seas")
martian_seas_protect(martian_seas)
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

# Copy the textures and fonts next to the program (into the bundle on macOS).
function(martian_seas_copy_assets target)
  if(APPLE)
    set(dest $<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/assets)
  else()
    set(dest $<TARGET_FILE_DIR:${target}>/assets)
  endif()
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets ${dest})
endfunction()
if(NOT EMSCRIPTEN)
  martian_seas_copy_assets(martian_seas)
endif()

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
    foreach(shader mesh.vert depth.vert batch.vert quad.vert batch.frag lit.frag sky.frag planet.frag down.frag up.frag post.frag reflect.frag)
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
    martian_seas_platform(martian_seas_vk "Martian Seas (Vulkan)")
    martian_seas_protect(martian_seas_vk)
    if(MSVC)
      target_compile_options(martian_seas_vk PRIVATE /W3)
    else()
      target_compile_options(martian_seas_vk PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
    endif()
    if(UNIX AND NOT APPLE)
      target_link_libraries(martian_seas_vk PRIVATE m pthread dl)
    endif()
    martian_seas_copy_assets(martian_seas_vk)
  endif()
endif()
