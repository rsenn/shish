# CMAKE_PROJECT_INCLUDE hook for the zstd ExternalProject: a toolchain file that sets
# CMAKE_MODULE_PATH (mingw64.cmake) replaces zstd's own entry at project(); put it back.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/CMakeModules")
