include(${CMAKE_CURRENT_LIST_DIR}/Functions.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/BuiltinGroups.cmake)

# the source tree this file belongs to (not CMAKE_SOURCE_DIR: tests/cmake-builtins.sh includes it from a scratch project)
get_filename_component(BUILTINS_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

#
# apply_builtin_list <ENABLE_BUILTINS|DISABLE_BUILTINS> <ON|OFF>
#
# A list of builtin and group names (separated by ";", "," or blanks) sets BUILTIN_<NAME> for each, then the
# list itself is dropped from the cache: it acts in this run only, the switches stay.
# "+name" turns on and "-name" off whichever list it is in; entries apply left to right.
# A group name wins over the builtin of the same name ("compress").
#
macro(apply_builtin_list VAR VALUE)
  string(REGEX REPLACE "[ \t,]+" ";" LIST_ITEMS "${${VAR}}")
  foreach(ENTRY ${LIST_ITEMS})
    set(ITEM "${ENTRY}")
    set(STATE ${VALUE})
    if("${ENTRY}" MATCHES "^([+-])(.+)$")
      set(ITEM "${CMAKE_MATCH_2}")
      if("${CMAKE_MATCH_1}" STREQUAL "+")
        set(STATE ON)
      else()
        set(STATE OFF)
      endif()
    endif()
    string(TOUPPER "${ITEM}" UITEM)
    string(TOLOWER "${ITEM}" LITEM)
    if(UITEM STREQUAL "ALL")
      set(NAMES ${ALL_BUILTINS})
    elseif(DEFINED BUILTIN_GROUP_${UITEM})
      set(NAMES ${BUILTIN_GROUP_${UITEM}})
    elseif(DEFINED BUILTIN_BASE_${UITEM})
      set(NAMES ${BUILTIN_BASE_${UITEM}})
    elseif(LITEM IN_LIST ALL_BUILTINS)
      set(NAMES ${LITEM})
    else()
      message(FATAL_ERROR "${VAR}: '${ITEM}' is neither a builtin nor a group")
    endif()
    foreach(B ${NAMES})
      string(TOUPPER ${B} NAME)
      set(BUILTIN_${NAME} ${STATE} CACHE STRING "Build the ${B} builtin: ON, OFF or AUTO" FORCE)
    endforeach()
  endforeach()
  unset(${VAR} CACHE)
  unset(${VAR})
endmacro()

#
# configure_shish_builtins
#
macro(configure_shish_builtins)
  # src/builtin/builtins.map is the one list of builtins: name, source, tier, extra sources
  file(STRINGS "${BUILTINS_SOURCE_DIR}/src/builtin/builtins.map" BUILTIN_MAP REGEX "^[^#]")
  # a "[" in a list element groups the following elements; the "[" row has macro=, so its name is never used
  string(REPLACE "[" "<LB>" BUILTIN_MAP "${BUILTIN_MAP}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${BUILTINS_SOURCE_DIR}/src/builtin/builtins.map")

  set(ALL_BUILTINS "")
  set(MAP_MINIMAL "")
  set(MAP_DEFAULT "")
  set(MAP_EXTRA "")
  set(BUILTIN_MANAGED "")

  foreach(LINE ${BUILTIN_MAP})
    string(REGEX REPLACE "[ \t]+" ";" FIELDS "${LINE}")
    list(LENGTH FIELDS NFIELDS)
    if(NFIELDS LESS 4 OR NFIELDS GREATER 6)
      message(FATAL_ERROR "src/builtin/builtins.map: expected 'name file tier needs [keep] [macro=NAME]': ${LINE}")
    endif()
    list(GET FIELDS 0 MAP_NAME)
    set(MAP_KEEP FALSE)
    if(NFIELDS GREATER 4)
      list(SUBLIST FIELDS 4 -1 MAP_FLAGS)
      foreach(FLAG ${MAP_FLAGS})
        if("${FLAG}" STREQUAL "keep")
          set(MAP_KEEP TRUE)
        elseif("${FLAG}" MATCHES "^macro=(.+)$")
          # the switch is BUILTIN_<macro>; the name column is what the shell calls it ("[")
          string(TOLOWER "${CMAKE_MATCH_1}" MAP_NAME)
        else()
          message(FATAL_ERROR "src/builtin/builtins.map: unknown flag '${FLAG}': ${LINE}")
        endif()
      endforeach()
    endif()
    list(GET FIELDS 1 MAP_FILE)
    list(GET FIELDS 2 MAP_TIER)
    list(GET FIELDS 3 MAP_NEEDS)
    string(TOUPPER ${MAP_NAME} MAP_UNAME)

    # every source of the line, as an absolute path (what file(GLOB) returns)
    set(MAP_FILES "")
    string(REPLACE "," ";" MAP_NEEDS "${MAP_NEEDS}")
    foreach(REL ${MAP_FILE} ${MAP_NEEDS})
      if("${REL}" MATCHES "/$")
        # a directory: every .c in it
        get_filename_component(ABS "${BUILTINS_SOURCE_DIR}/src/builtin/${REL}" ABSOLUTE)
        file(GLOB DIR_SOURCES "${ABS}/*.c")
        list(APPEND MAP_FILES ${DIR_SOURCES})
      elseif(NOT "${REL}" STREQUAL "-")
        get_filename_component(ABS "${BUILTINS_SOURCE_DIR}/src/builtin/${REL}" ABSOLUTE)
        list(APPEND MAP_FILES "${ABS}")
      endif()
    endforeach()
    set(BUILTIN_FILES_${MAP_UNAME} "${MAP_FILES}")
    if(MAP_KEEP)
      set(BUILTIN_FILES_${MAP_UNAME} "") # "keep": compiled whatever the switch says
    else()
      list(APPEND BUILTIN_MANAGED ${MAP_FILES})
    endif()
    list(APPEND ALL_BUILTINS ${MAP_NAME})

    if("${MAP_TIER}" STREQUAL "m")
      list(APPEND MAP_MINIMAL ${MAP_NAME})
    elseif("${MAP_TIER}" STREQUAL "d")
      list(APPEND MAP_DEFAULT ${MAP_NAME})
    elseif("${MAP_TIER}" STREQUAL "x")
      list(APPEND MAP_EXTRA ${MAP_NAME})
    else()
      message(FATAL_ERROR "src/builtin/builtins.map: tier must be m, d or x: ${LINE}")
    endif()
  endforeach()

  list(REMOVE_DUPLICATES BUILTIN_MANAGED)

  set_init(MINIMAL_BUILTINS ${MAP_MINIMAL})
  set_init(EXTRA_BUILTINS ${MAP_EXTRA})
  set_init(DEFAULT_BUILTINS ${MINIMAL_BUILTINS} ${MAP_DEFAULT})
  list(SORT ALL_BUILTINS)

  unset(BUILTINS_ENABLED)
  unset(BUILTINS_DISABLED)

  # Which builtins get built -- one switch per builtin, one for all:
  #
  # -DBUILTIN_<NAME>=ON|OFF     that builtin; permanent (it stays in the cache)
  # -DENABLE_ALL_BUILTINS=ON    every builtin that has no BUILTIN_<NAME> of its
  # own; permanent, -DENABLE_ALL_BUILTINS=OFF undoes it neither DEFAULT_BUILTINS
  # (dump: also in debug builds)
  #
  # BUILTIN_<NAME> is AUTO until somebody sets it, which is what tells an answer
  # from a default -- the computed result is kept in a plain variable of the same
  # name and never written back to the cache, so a later configure (also the one
  # cmake starts by itself when a CMake file changes) reaches the same decision.
  option(ENABLE_ALL_BUILTINS "Build every builtin (BUILTIN_<NAME>=OFF still wins)" OFF)

  # group templates (cmake/BuiltinGroups.cmake): additive with the default tiers and each other;
  # ENABLE_ALL_BUILTINS covers them all
  option(ENABLE_COREUTILS_BUILTINS "Build the coreutils builtins" OFF)
  option(ENABLE_TEXTUTILS_BUILTINS "Build awk, grep and sed" OFF)
  option(ENABLE_PROCPS_BUILTINS "Build the procps builtins" OFF)
  option(ENABLE_HARNESS_BUILTINS "Build coreutils + textutils + procps" OFF)
  option(ENABLE_COMPRESS_BUILTINS "Build compress and uncompress" OFF)
  option(ENABLE_ARCHIVER_BUILTINS "Build tar" OFF)

  option(ENABLE_POSIX_BUILTINS "Build only the POSIX shell builtins (plus any group)" OFF)
  option(ENABLE_MINIMAL_BUILTINS "Build only the POSIX shell builtins without a /bin program" OFF)

  set(BASE "")
  if(ENABLE_MINIMAL_BUILTINS)
    set(BASE MINIMAL)
  elseif(ENABLE_POSIX_BUILTINS)
    set(BASE POSIX)
  endif()

  if(ENABLE_ALL_BUILTINS AND BASE)
    message(WARNING "ENABLE_ALL_BUILTINS=ON overrides ENABLE_${BASE}_BUILTINS")
  elseif(ENABLE_MINIMAL_BUILTINS AND ENABLE_POSIX_BUILTINS)
    message(WARNING "ENABLE_MINIMAL_BUILTINS=ON overrides ENABLE_POSIX_BUILTINS")
  endif()

  set(GROUP_BUILTINS "")
  set(GROUPS_ON "")
  foreach(GROUP ${BUILTIN_GROUPS})
    if(ENABLE_${GROUP}_BUILTINS)
      list(APPEND GROUPS_ON ENABLE_${GROUP}_BUILTINS)
      set_add(GROUP_BUILTINS ${BUILTIN_GROUP_${GROUP}})
    endif()
  endforeach()

  if(ENABLE_ALL_BUILTINS AND GROUPS_ON)
    message(WARNING "ENABLE_ALL_BUILTINS=ON covers ${GROUPS_ON}; the group switches change nothing")
  endif()

  # Build directories from before this scheme cached the *computed* answer in
  # BUILTIN_<NAME>; those are not choices, so forget them once. The
  # BUILD_BUILTIN_* entries are written by every configure, old or new.
  if(NOT BUILTINS_MODEL AND DEFINED BUILD_BUILTIN_ALIAS)
    get_cmake_property(CACHED_VARIABLES CACHE_VARIABLES)
    foreach(VAR ${CACHED_VARIABLES})
      if(VAR MATCHES "^BUILTIN_")
        unset(${VAR} CACHE)
      endif()
    endforeach()
  endif()

  # one-shot lists; a name in both ends up off
  apply_builtin_list(ENABLE_BUILTINS ON)
  apply_builtin_list(DISABLE_BUILTINS OFF)

  foreach(BUILTIN ${ALL_BUILTINS})
    string(TOUPPER ${BUILTIN} NAME)

    # no FORCE: an existing (or -D given) value is kept
    set(BUILTIN_${NAME} "AUTO" CACHE STRING "Build the ${BUILTIN} builtin: ON, OFF or AUTO")
    set_property(CACHE BUILTIN_${NAME} PROPERTY STRINGS AUTO ON OFF)

    if(NOT "${BUILTIN_${NAME}}" STREQUAL "AUTO")
      set(WANT_BUILTIN ${BUILTIN_${NAME}})
    elseif(ENABLE_ALL_BUILTINS)
      set(WANT_BUILTIN ON)
    elseif(BUILTIN IN_LIST GROUP_BUILTINS)
      set(WANT_BUILTIN ON)
    elseif(BUILD_DEBUG AND "${BUILTIN}" STREQUAL "dump")
      set(WANT_BUILTIN ON)
    elseif(BASE)
      isin_var(WANT_BUILTIN ${BUILTIN} BUILTIN_BASE_${BASE})
    else()
      #isin_list(WANT_BUILTIN ${BUILTIN} ${DEFAULT_BUILTINS})
      isin_var(WANT_BUILTIN ${BUILTIN} DEFAULT_BUILTINS)
    endif()

    # a subsystem that is off takes its builtins with it
    if((DEFINED ENABLE_JOB_CONTROL AND NOT ENABLE_JOB_CONTROL AND "${BUILTIN}" STREQUAL "jobs") OR
       (DEFINED ENABLE_HISTORY AND NOT ENABLE_HISTORY AND "${BUILTIN}" STREQUAL "history"))
      set(WANT_BUILTIN OFF)
    endif()

    # POSIX-only: ownership, process table, utmp and interval timers have no native Windows counterpart
    if(WANT_BUILTIN AND WINDOWS_NATIVE AND "${BUILTIN}" MATCHES "^(chown|chgrp|ps|skill|snice|timeout|uptime)$")
      message(STATUS "Excluding ${BUILTIN} builtin for native Windows")
      set(WANT_BUILTIN OFF)
    endif()

    # the answer, for this configure only (shadows the cache entry)
    if(WANT_BUILTIN)
      set(BUILTIN_${NAME} ON)
    else()
      set(BUILTIN_${NAME} OFF)
    endif()
  endforeach()

  set(BUILTINS_MODEL 2 CACHE INTERNAL "builtin switch scheme (see above)")

  foreach(BUILTIN ${ALL_BUILTINS})
    string(TOUPPER ${BUILTIN} NAME)

    # a plain truth test: isin_{list,var}() answers TRUE/FALSE and an option() answers
    # ON/OFF, and "TRUE STREQUAL ON" is false
    if(BUILTIN_${NAME})
      set_add(BUILTINS_ENABLED ${BUILTIN})
    else()
      set_add(BUILTINS_DISABLED ${BUILTIN})
    endif()
  endforeach()

  # The sources of the enabled switches: each line's file plus its "needs". Every source the map
  # names is dropped from the src/*/*.c glob in CMakeLists.txt and comes back only from here.
  foreach(ENABLED ${BUILTINS_ENABLED})
    string(TOUPPER "${ENABLED}" NAME)

    # The date builtin uses timegm()/gmtime_r() which causes missing JS imports
    # (__timegm_js) in the browser WASI build. Exclude it for Emscripten/WASI.
    if("${NAME}" STREQUAL "DATE" AND (EMSCRIPTEN OR CMAKE_SYSTEM_NAME STREQUAL "WASI"))
      message(STATUS "Excluding ${ENABLED} builtin for WASI/Emscripten target")
    elseif("${NAME}" STREQUAL "FETCH" AND NOT WASI_TTY)
      # the request is made by the browser host (wasi_net imports); native builds have curl and wget
      message(STATUS "Excluding ${ENABLED} builtin: only for -DWASI_TTY=ON")
    else()
      set_add(BUILTIN_SOURCES ${BUILTIN_FILES_${NAME}})
      set(BUILTIN_FLAGS "${BUILTIN_FLAGS} -DBUILTIN_${NAME}=1")
      set(BUILD_BUILTIN_${NAME} "1" CACHE INTERNAL "Build the ${ENABLED} builtin")
    endif()
  endforeach()

  # NAME has to come from ${DISABLED}: without it the loop reuses whatever NAME
  # the previous foreach left behind, so a builtin that was enabled in an earlier
  # configure of this build directory kept its cached BUILD_BUILTIN_<NAME>=1 and
  # stayed in builtin_config.h.
  foreach(DISABLED ${BUILTINS_DISABLED})
    string(TOUPPER "${DISABLED}" NAME)
    set(BUILD_BUILTIN_${NAME} "0" CACHE INTERNAL "Build the ${DISABLED} builtin")
  endforeach()

  set(BUILTIN_CONFIG "")
  foreach(BUILTIN ${ALL_BUILTINS})
    string(TOUPPER ${BUILTIN} NAME)

    # The date builtin uses timegm()/gmtime_r() which causes missing JS imports
    # (__timegm_js) in the browser WASI build. Force it off for Emscripten/WASI.
    if("${NAME}" STREQUAL "DATE" AND (EMSCRIPTEN OR CMAKE_SYSTEM_NAME STREQUAL "WASI"))
      set(BUILTIN_CONFIG "${BUILTIN_CONFIG}\n#define BUILTIN_${NAME} 0")
    elseif("${NAME}" STREQUAL "FETCH" AND NOT WASI_TTY)
      set(BUILTIN_CONFIG "${BUILTIN_CONFIG}\n#define BUILTIN_${NAME} 0")
    elseif(${BUILD_BUILTIN_${NAME}})
      set(BUILTIN_CONFIG "${BUILTIN_CONFIG}\n#define BUILTIN_${NAME} 1")
    else()
      set(BUILTIN_CONFIG "${BUILTIN_CONFIG}\n#define BUILTIN_${NAME} 0")
    endif()
  endforeach()

  file(WRITE "${CMAKE_BINARY_DIR}/src/builtin_config.h" "${BUILTIN_CONFIG}\n\n")

  set_source_files_properties(src/builtin/builtin_table.c 
    PROPERTIES 
    COMPILE_DEFINITIONS HAVE_BUILTIN_CONFIG_H
  )
endmacro()
