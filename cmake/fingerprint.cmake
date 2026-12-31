# PROTECTED - part of the game's tamper check (see cpp/protected/README.md).
#
# The fingerprint of the game's code: a SHA-256 over every source file, so any
# change to the code changes it. Not counted: the BLACKHOLE switch in main.cpp
# and the black hole itself (cpp/blackhole.*), the vendored Vulkan headers,
# and the list of signatures.
#
#   cmake -DSRC=<repo> -DOUT=<header> -P cmake/fingerprint.cmake   writes the header the game is built with
#   cmake -DSRC=<repo> -DPRINT=1 -P cmake/fingerprint.cmake        prints the fingerprint (for signing)
cmake_minimum_required(VERSION 3.16)
file(GLOB_RECURSE files RELATIVE "${SRC}"
  "${SRC}/cpp/*.cpp" "${SRC}/cpp/*.hpp" "${SRC}/cpp/*.c" "${SRC}/cpp/*.h"
  "${SRC}/cpp/*.frag" "${SRC}/cpp/*.vert" "${SRC}/cpp/*.glsl")
list(FILTER files EXCLUDE REGEX "^cpp/blackhole\\.(cpp|hpp)$")
list(FILTER files EXCLUDE REGEX "^cpp/vk/third_party/")
list(APPEND files "CMakeLists.txt" "cmake/fingerprint.cmake")
list(SORT files)
set(all "")
foreach(f IN LISTS files)
  file(READ "${SRC}/${f}" body)
  string(REPLACE "\r" "" body "${body}")  # the same on Windows, whatever git does to line ends
  if(f STREQUAL "cpp/main.cpp")
    string(REGEX REPLACE "static constexpr bool BLACKHOLE = [a-z]+;" "static constexpr bool BLACKHOLE = _;" body "${body}")
  endif()
  string(SHA256 h "${body}")
  string(APPEND all "${f} ${h}\n")
endforeach()
string(SHA256 fp "${all}")

if(PRINT)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${fp}")
  return()
endif()

# the owner's signature of this fingerprint, if there is one
set(sig "")
if(EXISTS "${SRC}/cpp/protected/signatures.txt")
  file(STRINGS "${SRC}/cpp/protected/signatures.txt" lines)
  foreach(line IN LISTS lines)
    if(line MATCHES "^${fp} ([0-9a-f]+)$")
      set(sig "${CMAKE_MATCH_1}")
    endif()
  endforeach()
endif()
set(text "// Made by cmake/fingerprint.cmake at build time. Do not edit.\n#pragma once\n#define MS_FINGERPRINT \"${fp}\"\n#define MS_SIGNATURE \"${sig}\"\n")
set(old "")
if(EXISTS "${OUT}")
  file(READ "${OUT}" old)
endif()
if(NOT old STREQUAL text)  # only when it changed, so nothing rebuilds for nothing
  file(WRITE "${OUT}" "${text}")
endif()
