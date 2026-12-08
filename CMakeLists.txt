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

file(GLOB SOURCES ${CMAKE_SOURCE_DIR}/cpp/*.cpp)
add_executable(martian_seas ${SOURCES})
find_package(OpenGL REQUIRED)
target_link_libraries(martian_seas PRIVATE raylib OpenGL::GL)
target_compile_definitions(martian_seas PRIVATE MARTIAN_SEAS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets")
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
