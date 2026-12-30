#
# option_link_static
#
macro(option_link_static)
  option(LINK_STATIC "Link executables statically" OFF)

  if(LINK_STATIC)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static")

    add_definitions(-DLINK_STATIC=1)

    set(ENABLE_SHARED OFF)
    set(BUILD_SHARED_LIBS FALSE)
  endif()
endmacro()

#
# option_link_time_optimization
#
# AUTO: on for MinSizeRel, Release, RelWithDebInfo and BUILD_MINIMAL, where an LTO build links.
# The check links a static library into a program, as the build itself does.
#
macro(option_link_time_optimization)
  set(ENABLE_LTO "AUTO" CACHE STRING "Link-time optimization: ON, OFF or AUTO (optimized build types)")
  set_property(CACHE ENABLE_LTO PROPERTY STRINGS AUTO ON OFF)

  set(USE_LTO ${ENABLE_LTO})
  if("${ENABLE_LTO}" STREQUAL "AUTO")
    if(BUILD_MINIMAL OR "${CMAKE_BUILD_TYPE}" MATCHES "^(MinSizeRel|Release|RelWithDebInfo)$")
      set(USE_LTO ON)
    else()
      set(USE_LTO OFF)
    endif()
  endif()

  if(USE_LTO)
    cmake_policy(SET CMP0069 NEW)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT LTO_SUPPORTED OUTPUT LTO_ERROR LANGUAGES C)

    if(LTO_SUPPORTED)
      set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    else()
      message(STATUS "Link-time optimization does not link with this toolchain")
      set(USE_LTO OFF)
    endif()
  endif()
endmacro()

#
# option_build_minimal
#
# Smallest dynamically linked binary: libc where it has the function, no compiler builtins (LTO: see above).
# Which builtins are compiled in is chosen separately (BUILTINS=minimal).
#
macro(option_build_minimal)
  option(BUILD_MINIMAL "Optimize for size: use libc, no compiler builtins, LTO" OFF)

  if(BUILD_MINIMAL)
    if(LINK_STATIC)
      message(WARNING "BUILD_MINIMAL uses the shared libc: LINK_STATIC=ON works against it")
    endif()

    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fno-builtin")
  endif()
endmacro()

#
# option_subsystems
#
# Parts of the shell that can be left out to make it smaller.
#
macro(option_subsystems)
  option(ENABLE_JOB_CONTROL "Job control: monitor mode, jobs, fg, bg (the process table stays)" ON)
  option(ENABLE_LINE_EDITING "Interactive line editor: keys, completion, history browsing" ON)
  option(ENABLE_HISTORY "Command history and the history builtin" ON)

  if(NOT ENABLE_JOB_CONTROL)
    add_definitions(-DNO_JOB_CONTROL=1)
  endif()
  if(NOT ENABLE_LINE_EDITING)
    add_definitions(-DNO_LINE_EDITING=1)
  endif()
endmacro()

#
# option_debug_mode
#
#
#
macro(option_debug_mode)
  option(BUILD_DEBUG "Build in debug mode" OFF)

  if("${CMAKE_BUILD_TYPE}" MATCHES ".*Deb.*")
    set(BUILD_DEBUG TRUE)
  endif()

  if(BUILD_DEBUG)
    add_definitions(-D_DEBUG)
  else()
    add_definitions(-DNDEBUG=1)
  endif()

  if(BUILD_DEBUG)
    option(USE_EFENCE "Enable electric fence" OFF)
    check_library_exists(efence malloc /usr/lib HAVE_EFENCE)
  endif()

  if(HAVE_EFENCE)
    if(USE_EFENCE)
      set(ELECTRICFENCE_LIBRARY efence)
    endif()
  endif()
endmacro()

#
# option_trace
#
# The SHISH_TRACE evaluator trace (doc/debug-output.md), in any build type.
#
macro(option_trace)
  option(ENABLE_TRACE "Compile in the SHISH_TRACE evaluator trace" OFF)

  if(ENABLE_TRACE)
    add_definitions(-DENABLE_TRACE=1)
  endif()
endmacro()
#
# option_posix_2024
#
# What POSIX.1-2024 added to the shell language: $'...' and ";&" in case.
#
macro(option_posix_2024)
  option(ENABLE_POSIX_2024 "POSIX.1-2024 features of the shell language: $'...', ;& in case" ON)

  if(NOT ENABLE_POSIX_2024)
    add_definitions(-DWITH_POSIX_2024=0)
  endif()
endmacro()

#
# option_param_expansions
#
# The non-POSIX ${v:off:len} and ${v/pat/rep}. AUTO: off with BUILTINS=posix or minimal, so it has
# to come after configure_shish_builtins().
#
macro(option_param_expansions)
  set(ENABLE_PARAM_RANGE "AUTO" CACHE STRING "\${v:off:len}: ON, OFF or AUTO (off for a POSIX-only shell)")
  set(ENABLE_PARAM_REPLACE "AUTO" CACHE STRING "\${v/pat/rep}: ON, OFF or AUTO (off for a POSIX-only shell)")

  foreach(NAME IN ITEMS RANGE REPLACE)
    set_property(CACHE ENABLE_PARAM_${NAME} PROPERTY STRINGS AUTO ON OFF)

    set(USE_PARAM_${NAME} ${ENABLE_PARAM_${NAME}})
    if("${ENABLE_PARAM_${NAME}}" STREQUAL "AUTO")
      if(BUILTINS_BASE)
        set(USE_PARAM_${NAME} OFF)
      else()
        set(USE_PARAM_${NAME} ON)
      endif()
    endif()

    if(NOT USE_PARAM_${NAME})
      add_definitions(-DWITH_PARAM_${NAME}=0)
    endif()
  endforeach()
endmacro()
