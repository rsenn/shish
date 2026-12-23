# Included before project(): -DCMAKE_SYSTEM_NAME=WASI alone builds with the wasi-sdk's toolchain file, which
# takes clang, llvm-ar, ranlib and the sysroot from the SDK.
#
# The SDK is WASI_SDK_PREFIX (variable or environment), else /opt/wasi-sdk, else the newest /opt/wasi-sdk-NN.

# A wasi-sdk clang chosen by CC or -DCMAKE_C_COMPILER means a WASI build too: without the toolchain file CMake
# takes it for a Linux compiler and the WASI defines are missing.
if(NOT CMAKE_TOOLCHAIN_FILE AND NOT CMAKE_SYSTEM_NAME)
  set(CC_PATH "${CMAKE_C_COMPILER}")
  if(NOT CC_PATH)
    string(REGEX REPLACE " .*" "" CC_PATH "$ENV{CC}")
  endif()
  get_filename_component(CC_DIR "${CC_PATH}" DIRECTORY)
  if(CC_DIR AND EXISTS "${CC_DIR}/../share/cmake/wasi-sdk-p1.cmake")
    # the system of an already configured directory cannot be changed
    file(GLOB CONFIGURED "${CMAKE_BINARY_DIR}/CMakeFiles/*/CMakeSystem.cmake")
    if(CONFIGURED)
      message(FATAL_ERROR "${CMAKE_BINARY_DIR} was configured for ${CMAKE_HOST_SYSTEM_NAME} with the wasi-sdk compiler "
                          "${CC_PATH}. Delete its CMakeCache.txt and CMakeFiles/ and configure again.")
    endif()
    get_filename_component(WASI_SDK_PREFIX "${CC_DIR}" DIRECTORY)
    set(CMAKE_SYSTEM_NAME WASI)
  endif()
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "WASI" AND NOT CMAKE_TOOLCHAIN_FILE)
  set(CANDIDATES "${WASI_SDK_PREFIX}" "$ENV{WASI_SDK_PREFIX}")
  if(NOT WASI_SDK_PREFIX AND NOT DEFINED ENV{WASI_SDK_PREFIX})
    set(NEWEST "")
    set(NEWEST_VERSION 0)
    file(GLOB VERSIONED /opt/wasi-sdk-[0-9]*)
    foreach(DIR ${VERSIONED})
      string(REGEX REPLACE "^.*/wasi-sdk-([0-9.]+).*$" "\\1" VERSION "${DIR}")
      if(VERSION VERSION_GREATER NEWEST_VERSION AND EXISTS "${DIR}/share/cmake/wasi-sdk-p1.cmake")
        set(NEWEST "${DIR}")
        set(NEWEST_VERSION "${VERSION}")
      endif()
    endforeach()
    set(CANDIDATES /opt/wasi-sdk "${NEWEST}")
  endif()

  foreach(DIR ${CANDIDATES})
    if(EXISTS "${DIR}/share/cmake/wasi-sdk-p1.cmake")
      set(CMAKE_TOOLCHAIN_FILE "${DIR}/share/cmake/wasi-sdk-p1.cmake" CACHE FILEPATH "wasi-sdk toolchain file")
      break()
    endif()
  endforeach()

  if(NOT CMAKE_TOOLCHAIN_FILE)
    message(FATAL_ERROR "No wasi-sdk found (looked in: ${CANDIDATES}); set -DWASI_SDK_PREFIX=<dir>")
  endif()
  message(STATUS "Using ${CMAKE_TOOLCHAIN_FILE}")
endif()
