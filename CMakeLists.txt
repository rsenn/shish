cmake_minimum_required(VERSION 3.10..4.0)

include(cmake/WasiSdk.cmake)

project(shish C)

set(CMAKE_LEGACY_CYGWIN_WIN32 0)

# branding: the binary, the package and the name the shell reports
set(PROGRAM_NAME "shish" CACHE STRING "Name of the shell: binary, messages, environment variable prefix")
if(NOT PROGRAM_NAME MATCHES "^[A-Za-z_][A-Za-z0-9_-]*$")
  message(FATAL_ERROR "PROGRAM_NAME '${PROGRAM_NAME}': letters, digits, _ and - only, not starting with a digit or -")
endif()
string(MAKE_C_IDENTIFIER "${PROGRAM_NAME}" PROGRAM_ENV)
string(TOUPPER "${PROGRAM_ENV}" PROGRAM_ENV)

set(PACKAGE_NAME ${PROGRAM_NAME})
set(PACKAGE_VERSION 0.10)
set(PACKAGE_TARNAME "${PACKAGE_NAME}-${PACKAGE_VERSION}")

# Set a default build type if none was specified
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  message(STATUS "Setting build type to 'MinSizeRel' as none was specified.")
  set(CMAKE_BUILD_TYPE MinSizeRel CACHE STRING "Choose the type of build." FORCE)
endif()

set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release MinSizeRel RelWithDebInfo)

option(WARN_WERROR "Halt the compilation with an error on compiler warnings." OFF)
option(USE_MMAP "Use mmap() for memory-mapped file I/O" ON)
option(USE_UTF8 "Use utf-8 aware string processing" OFF)
option(MINSIZE_STRIP "Strip unneeded sections from a MinSizeRel build" ON)

include(cmake/Functions.cmake)
include(cmake/Checks.cmake)

check_source_definitions(
  ATFILE GNU LARGEFILE LARGE_FILE LARGEFILE64 POSIX POSIX_C
  XOPEN=600 XOPEN_EXTENDED
)

check_no_unused_warn_flags()
check_no_warnings_flags(CMAKE_C_FLAGS_DEBUG)
check_debug_symbols_flags(CMAKE_C_FLAGS_DEBUG)

check_optimize_size_flags(CMAKE_C_FLAGS_MINSIZEREL)
check_falign_flags(CMAKE_C_FLAGS_MINSIZEREL)
check_fno_optim_flags(CMAKE_C_FLAGS_MINSIZEREL)

check_inline()
check_windows_native(WINDOWS_NATIVE)

if(NOT CMAKE_CROSSCOMPILING)
  check_posix_types()
endif()

check_pointer_size()

check_alloca()
check_pw_functions()
check_sig_functions()
check_fork_function()
check_memory_mapping()
check_emscripten()
check_termios_winsize()

check_functions(memrchr memmem memccpy timegm)

check_sys_siglist_declaration(HAVE_SYS_SIGLIST HAVE_SYS_SIGLIST_DECLARATION)
check_socket_library(SOCKET_LIBRARY)

include(cmake/Targets.cmake)

target_cmake_format()

include(cmake/Pedantic.cmake)

detect_pedantic_flags(PEDANTIC_COMPILE_FLAGS)

include(cmake/Options.cmake)

option_debug_mode()
option_trace()
option_posix_2024()
option_link_static()
option_link_time_optimization()
option_build_minimal()
option_subsystems()

include(cmake/Builtins.cmake)

configure_shish_builtins()

option_param_expansions()

include(cmake/Digest.cmake)

if(BUILTIN_DIGEST)
  configure_digest_builtin()
endif()

# "**" in $(( )) needs pow(), whatever builtins are on
check_libmath(MATH_LIBRARY)

check_includes_def(alloca.h fcntl.h glob.h inttypes.h signal.h stdint.h sys/stat.h sys/types.h sys/wait.h unistd.h)

have_includes(CMAKE_EXTRA_INCLUDE_FILES fcntl.h glob.h signal.h sys/stat.h sys/types.h sys/wait.h unistd.h)
have_includes(CMAKE_REQUIRED_INCLUDES signal.h sys/types.h unistd.h)

string(REGEX REPLACE ".*/" "" COMPILER_NAME "${CMAKE_C_COMPILER}")

check_functions(fcntl readlink sethostname lstat getppid glob)

#add_definitions(-D_GNU_SOURCE -D_FILE_OFFSET_BITS=64)
set_add(CMAKE_REQUIRED_DEFINITIONS  
  #-D_GNU_SOURCE
 -D_FILE_OFFSET_BITS=64
)

check_compile(HAVE_GLOB 
  "#include <stdio.h>\n#include <sys/stat.h>\n#include <glob.h>\n\nint\nmain() {\n\tglob_t g = {0};\n\tint result = glob(\"{src,lib}/{*.h,*/*.c}\", 0, 0, &g);\n\n\tprintf(\"result = %d\\n\", result);\n\n\tint c = g.gl_pathc;\n\tchar** v = g.gl_pathv;\n\n\tfor(int i = 0; i < c; i++)\n\t\tprintf(\"entry: %s\\n\", v[i]);\n\n\treturn 0;\n}\n"
  "glob()"
  #COMPILE_DEFINITIONS "-D_GNU_SOURCE;-D_FILE_OFFSET_BITS=64"
)

configure_file("${CMAKE_SOURCE_DIR}/config.h.cmake" "${CMAKE_BINARY_DIR}/config.h")

add_definitions(-DHAVE_CONFIG_H=1)

include_directories(
  "${CMAKE_CURRENT_BINARY_DIR}/src" 
  "${CMAKE_CURRENT_BINARY_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}"
)

include(cmake/libowfat.cmake)

configure_libowfat()

link_directories(${CMAKE_CURRENT_BINARY_DIR}/lib)

# ------------------------------------------------------------------------------
# Build target "libtext" for all sources in text/
# ------------------------------------------------------------------------------
file(GLOB LIBTEXT_SOURCES text/*.h text/*/*.c)

# the engines come back through the builtins that need them (src/builtin/builtins.map)
list(REMOVE_ITEM LIBTEXT_SOURCES ${BUILTIN_MANAGED})
 
# regular-expression backend of grep, find -regex and expr: text/dfa (in-tree, no libc regex dependency) by default,
# or the system's <regex.h> if this is turned on.
option(USE_SYSTEM_REGEX "Use the system's regex.h for grep, find and expr instead of text/dfa" OFF)
if(USE_SYSTEM_REGEX OR (BUILD_MINIMAL AND NOT LINK_STATIC))
  set(USE_REGEX_LIBC TRUE)
  set(USE_SYSTEM_REGEX ON) # for the report
  add_compile_definitions(USE_SYSTEM_REGEX=1)
endif()
 
# ------------------------------------------------------------------------------
# Build target "libshell" for all sources in src/
# ------------------------------------------------------------------------------
file(GLOB LIBSHELL_SOURCES src/*.h src/*/*.c)

# needs third_party/, so only built when the digest builtin is on (BUILTIN_SOURCES)
list(FILTER LIBSHELL_SOURCES EXCLUDE REGEX "builtin_digest\\.c")
list(FILTER LIBSHELL_SOURCES EXCLUDE REGEX "src/debug[\._]")
# the WASM library entry points, compiled into shutil and shish-reactor only
list(FILTER LIBSHELL_SOURCES EXCLUDE REGEX "src/shutil/")

# the archive layer (src/archive/) needs libarchive, which only BUILTIN_TAR pulls in
if(NOT BUILTIN_TAR)
  list(FILTER LIBSHELL_SOURCES EXCLUDE REGEX "src/archive/")
endif()

# sources named in src/builtin/builtins.map are compiled only while their builtin is on
list(REMOVE_ITEM LIBSHELL_SOURCES ${BUILTIN_MANAGED})
list(FILTER LIBSHELL_SOURCES EXCLUDE REGEX "(sh_init\\.c|phalanx_[a-z_]*\\.c)")

option(BUILD_AST_HARNESS "Build the shish --ast-harness mode (parse, block, confirm on stdin, run; see doc/ast-harness.md)" OFF)

# the WASM/WASI library targets call the harness scan
if(BUILD_SHUTIL_WASM OR BUILD_HARNESS_REACTOR)
  set(BUILD_AST_HARNESS ON CACHE BOOL "Build the shish --ast-harness mode" FORCE)
endif()

option(BUILD_BINARY_AST "Binary AST: tree_serialize/tree_deserialize; shish and shformat read a binary AST, shparse -S/-D write and print one" OFF)

if(NOT BUILD_BINARY_AST)
  list(FILTER LIBSHELL_SOURCES EXCLUDE REGEX "(tree_(serialize|deserialize|load|chunk|stream)|sh_binary)\\.c")
endif()

if(NOT BUILD_AST_HARNESS)
  list(FILTER LIBSHELL_SOURCES EXCLUDE REGEX "harness_run\\.c")
endif()

if(ENABLE_TRACE)
  file(GLOB DEBUG_SOURCES src/debug.h src/debug/*.c)
  set_add(LIBSHELL_SOURCES  ${DEBUG_SOURCES})
else()
  list(FILTER LIBSHELL_SOURCES EXCLUDE REGEX "debug_")
endif()

if(NOT ENABLE_JOB_CONTROL)
  list(FILTER LIBSHELL_SOURCES EXCLUDE REGEX "src/job/job_(banner|print|foreground)\\.c")
endif()
if(NOT ENABLE_LINE_EDITING)
  # what is left: terminal detection and modes, the window size, escape sequences
  list(FILTER LIBSHELL_SOURCES EXCLUDE REGEX
       "src/term/term_(ansi|backspace|complete|delete|end|erase|getline|home|insertc|killline|killword|left|newline|overwritec|redraw|right|search|setline|vimode|vi_escape)\\.c")
endif()

#dump_list(LIBSHELL_SOURCES)

set_add(BUILTIN_SOURCES src/builtin/builtin_eager.c src/builtin/builtin_error.c src/builtin/builtin_search.c src/builtin/builtin_table.c)

set_add(LIBSHELL_SOURCES
  "${CMAKE_BINARY_DIR}/src/builtin_config.h"
  ${BUILTIN_SOURCES} 
  ${LIBTEXT_SOURCES}
) 

add_library(libshell STATIC ${LIBSHELL_SOURCES})
set_target_properties(libshell PROPERTIES OUTPUT_NAME shell)

if(BUILD_AST_HARNESS)
  # PUBLIC: sh.c and sh_usage.c are compiled into shish, the rest into libshell
  target_compile_definitions(libshell PUBLIC AST_HARNESS=1)
endif()

if(BUILD_BINARY_AST)
  # PUBLIC: sh.c, shformat.c and shparse.c are compiled outside libshell
  target_compile_definitions(libshell PUBLIC BINARY_AST=1)
endif()

set_add(SHISH_SOURCES src/sh/sh_init.c src/sh.c)
 
set_init(ALL_SOURCES ${SHISH_SOURCES} ${LIBSHELL_SOURCES})

# wasm-ld's default 64 KiB shadow stack traps a few function calls deep
if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
  add_link_options(-Wl,-z,stack-size=1048576)
endif()

add_executable(shish ${SHISH_SOURCES})
set_target_properties(shish PROPERTIES OUTPUT_NAME "${PROGRAM_NAME}")

# a WASI or WASIX module is shish.wasm
if(CMAKE_SYSTEM_NAME STREQUAL "WASI" OR WASIX)
  set_target_properties(shish PROPERTIES SUFFIX ".wasm")
  if(WASI_TTY)
    set_target_properties(shish PROPERTIES OUTPUT_NAME "${PROGRAM_NAME}-web")
  endif()
endif()
target_link_libraries(shish PRIVATE libshell ${LIBOWFAT_LIBRARY} ${MATH_LIBRARY} ${ELECTRICFENCE_LIBRARY})

if(BUILTIN_COMPRESS OR BUILTIN_UNCOMPRESS OR BUILTIN_TAR)
  include(cmake/LibArchive.cmake)

  configure_libarchive_builtin()

  # Link libarchive if the feature is enabled
  target_link_libraries(shish PRIVATE ${LIBARCHIVE_LIBRARIES})
  target_link_libraries(libshell PUBLIC ${LIBARCHIVE_LIBRARIES})

  # libarchive uses CNG (BCryptGenRandom, AES) on native Windows
  if(WIN32 OR MINGW)
    target_link_libraries(libshell PUBLIC bcrypt)
  endif()

  # If you want to support optional compilation blocks in your source files:
  target_compile_definitions(shish PRIVATE HAVE_LIBARCHIVE=1)
  # the builtins (src/builtin/**) are compiled into libshell, so it needs the
  # same macro or their libarchive code is compiled out
  target_compile_definitions(libshell PUBLIC HAVE_LIBARCHIVE=1)

  # builtin_tar.c (compiled into libshell) includes the libarchive headers directly
  if(LIBARCHIVE_INCLUDE_DIRS)
    target_include_directories(libshell PUBLIC ${LIBARCHIVE_INCLUDE_DIRS})
  endif()

  # libarchive has no process-spawning code without fork
  if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
    target_sources(shish PRIVATE src/wasi/archive_fork.c)
  endif()

  # a disabled codec: the builtins that need it are not compiled
  foreach(codec GZIP BZIP2 LZ4 LZMA ZSTD LZO)
    if(NOT LIBARCHIVE_${codec})
      target_compile_definitions(libshell PRIVATE LIBARCHIVE_NO_${codec}=1)
      target_compile_definitions(shish PRIVATE LIBARCHIVE_NO_${codec}=1)
    endif()
  endforeach()
endif()

if(EMSCRIPTEN)
  set_target_properties(shish PROPERTIES SUFFIX ".${EMSCRIPTEN_EXE_SUFFIX}")
endif()

strip_minsize(shish)

option(BUILD_SHFORMAT "Build shformat program" ON)

if(BUILD_SHFORMAT)
  file(GLOB SHFORMAT_SOURCES src/*.h src/debug/*.c src/shformat.c)

  list(FILTER SHFORMAT_SOURCES EXCLUDE REGEX "dump")
  set_add(ALL_SOURCES ${SHFORMAT_SOURCES})

  add_executable(shformat ${SHFORMAT_SOURCES})
  target_link_libraries(shformat PRIVATE libshell ${LIBOWFAT_LIBRARY} ${ELECTRICFENCE_LIBRARY})

  target_compile_definitions(shformat PUBLIC SHFORMAT=1)

  strip_minsize(shformat)
  install(TARGETS shformat DESTINATION bin)
endif()

option(BUILD_SHPARSE "Build shparse program" OFF)

if(BUILD_SHPARSE)
  file(GLOB SHPARSE_SOURCES src/*.h src/debug/*.c src/ast/*.c src/shparse.c)

  list(FILTER SHPARSE_SOURCES EXCLUDE REGEX "dump")
  set_add(ALL_SOURCES ${SHPARSE_SOURCES})

  add_executable(shparse ${SHPARSE_SOURCES})
  # its own PARSE_EXTENDED objects of these, taken instead of libshell's
  target_sources(shparse PRIVATE src/parse/parse_command.c src/parse/parse_unquoted.c src/redir/redir_parse.c)
  target_link_libraries(shparse PRIVATE libshell ${LIBOWFAT_LIBRARY} ${MATH_LIBRARY} ${ELECTRICFENCE_LIBRARY})

  target_compile_definitions(shparse PUBLIC SHPARSE=1 PARSE_EXTENDED=1)

  strip_minsize(shparse)
  install(TARGETS shparse DESTINATION bin)
endif()

option(BUILD_SHUTIL_WASM "Build shutil, a WASM-only library module (format + AST dump, no CLI, no main loop)" OFF)

if(BUILD_SHUTIL_WASM)
  if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "BUILD_SHUTIL_WASM requires an Emscripten toolchain")
  endif()

  file(GLOB SHUTIL_SOURCES src/*.h src/debug/*.c src/ast/*.c src/shutil/*.c)
  list(FILTER SHUTIL_SOURCES EXCLUDE REGEX "dump")
  set_add(ALL_SOURCES ${SHUTIL_SOURCES})

  add_executable(shutil ${SHUTIL_SOURCES})
  target_link_libraries(shutil PRIVATE libshell ${LIBOWFAT_LIBRARY} ${MATH_LIBRARY})

  # SHPARSE=1 gates the JSON debug-tree code in src/debug/*.c on; SHFORMAT=1 keeps parse_simpletok.c's PS2-prompt call site
  # (still dead here regardless, via parse_prompt_hook -- see fixes/219) consistent with the other parser-only tools.
  target_compile_definitions(shutil PUBLIC SHFORMAT=1 SHPARSE=1)

  set_target_properties(shutil PROPERTIES SUFFIX ".js")
  target_link_options(
    shutil
    PRIVATE
    "-sMODULARIZE=1"
    "-sEXPORT_NAME=createShutil"
    "-sEXPORTED_FUNCTIONS=['_shutil_format','_shutil_format_n','_shutil_parse_ast','_shutil_parse_ast_n','_shutil_check','_shutil_check_n','_shutil_error','_shutil_free','_malloc','_free']"
    "-sEXPORTED_RUNTIME_METHODS=['cwrap','UTF8ToString','stringToUTF8','lengthBytesUTF8','HEAPU8']"
    "-sINVOKE_RUN=0")

  strip_minsize(shutil)
endif()

option(BUILD_HARNESS_REACTOR "Build shish-reactor, a WASI preview1 reactor (no main): harness_eval() keeps the shell state between calls" OFF)

if(BUILD_HARNESS_REACTOR)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "WASI")
    message(FATAL_ERROR "BUILD_HARNESS_REACTOR requires the WASI toolchain (cfg-wasi)")
  endif()

  file(GLOB REACTOR_SOURCES src/*.h src/debug/*.c src/ast/*.c src/shutil/*.c src/harness/harness_*.c src/sh/sh_init.c)
  list(FILTER REACTOR_SOURCES EXCLUDE REGEX "dump|harness_run")
  set_add(ALL_SOURCES ${REACTOR_SOURCES})

  add_executable(shish-reactor ${REACTOR_SOURCES})
  set_target_properties(shish-reactor PROPERTIES OUTPUT_NAME "${PROGRAM_NAME}-reactor")
  target_link_libraries(shish-reactor PRIVATE libshell ${LIBOWFAT_LIBRARY} ${MATH_LIBRARY})
  target_compile_definitions(shish-reactor PUBLIC HARNESS_REACTOR=1 SHFORMAT=1 SHPARSE=1)
  set_target_properties(shish-reactor PROPERTIES SUFFIX ".wasm")

  # same libarchive wiring as the shish target above
  if(BUILTIN_COMPRESS OR BUILTIN_UNCOMPRESS OR BUILTIN_TAR)
    target_link_libraries(shish-reactor PRIVATE ${LIBARCHIVE_LIBRARIES})
    target_compile_definitions(shish-reactor PRIVATE HAVE_LIBARCHIVE=1)
    target_sources(shish-reactor PRIVATE src/wasi/archive_fork.c)
  endif()

  # reactor: _initialize instead of _start, no main; exports by name
  target_link_options(
    shish-reactor
    PRIVATE
    -mexec-model=reactor
    -Wl,--export=harness_eval
    -Wl,--export=harness_getenv
    -Wl,--export=harness_cwd
    -Wl,--export=shutil_error
    -Wl,--export=shutil_free
    -Wl,--export=shutil_format_n
    -Wl,--export=shutil_parse_ast_n
    -Wl,--export=shutil_check_n
    -Wl,--export=malloc
    -Wl,--export=free)

  strip_minsize(shish-reactor)
endif()

set_source_files_properties(src/builtin/builtin_table.c PROPERTIES COMPILE_FLAGS "${BUILTIN_FLAGS}")

install(TARGETS shish DESTINATION bin)

# man pages, from doc/man/*.pod (as doc/man/Makefile.in does); skipped without pod2man
find_program(POD2MAN_EXECUTABLE pod2man)

if(POD2MAN_EXECUTABLE)
  foreach(PAGE shish shast)
    set(MANPAGE "${CMAKE_CURRENT_BINARY_DIR}/${PAGE}.1")

    add_custom_command(
      OUTPUT "${MANPAGE}"
      COMMAND "${POD2MAN_EXECUTABLE}" "--release=${PACKAGE_NAME}-${PACKAGE_VERSION}" "--center= " "${CMAKE_CURRENT_SOURCE_DIR}/doc/man/${PAGE}.pod" "${MANPAGE}"
      DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/doc/man/${PAGE}.pod"
      COMMENT "Generating ${PAGE}.1")
    list(APPEND MANPAGES "${MANPAGE}")
  endforeach()

  add_custom_target(man ALL DEPENDS ${MANPAGES})
  install(FILES ${MANPAGES} DESTINATION share/man/man1)
endif()

# shast.js and the library it imports (they must stay in one directory); run with qjsm, node, bun or deno
option(INSTALL_TOOLS "Install tools/shast*.js and tools/ast/ to share/shish/tools" OFF)

if(INSTALL_TOOLS)
  install(FILES tools/shast.js tools/shast-lib.js DESTINATION share/shish/tools)
  install(FILES tools/ast/binary.js tools/ast/json.js tools/ast/printer.js tools/ast/stats.js
                tools/ast/visitor.js
          DESTINATION share/shish/tools/ast)
  install(FILES tools/transform/herestring.js tools/transform/procsubst.js
                tools/transform/append.js tools/transform/dollarquote.js DESTINATION share/shish/tools/transform)
  # qjsm only
  install(PROGRAMS tools/dryrun.js DESTINATION share/shish/tools)
  install(FILES tools/dryrun/run.js tools/dryrun/wasi.js tools/dryrun/overlay.js tools/dryrun/edits.js tools/dryrun/formats.js
          DESTINATION share/shish/tools/dryrun)
  install(PROGRAMS tools/maywrite.js DESTINATION share/shish/tools)
  install(FILES tools/maywrite/analyze.js tools/maywrite/commands.js
          DESTINATION share/shish/tools/maywrite)
endif()

target_clang_format(${ALL_SOURCES})

file(GLOB TESTS tests/*.sh)
list(FILTER TESTS EXCLUDE REGEX "bourne-compat.sh|builtin-matrix.sh|common.sh|run-tst.sh")

# needs shparse -S and the readers of a binary AST
if(NOT (BUILD_BINARY_AST AND BUILD_SHPARSE AND BUILD_SHFORMAT))
  list(FILTER TESTS EXCLUDE REGEX "binary-ast\\.sh")
endif()

# needs $'...'
if(NOT ENABLE_POSIX_2024)
  list(FILTER TESTS EXCLUDE REGEX "dollar-single-quotes\\.sh")
endif()

# needs shparse
if(NOT BUILD_SHPARSE)
  list(FILTER TESTS EXCLUDE REGEX "shparse-ext\\.sh")
endif()

relative_paths(TESTS "${CMAKE_CURRENT_SOURCE_DIR}" ${TESTS})

option(DO_TESTS "Perform tests" ON)

get_target_property(SHISH_SUFFIX shish SUFFIX)
if(NOT SHISH_SUFFIX)
  set(SHISH_SUFFIX "")
endif()
set(SHISH_PATH "${CMAKE_CURRENT_BINARY_DIR}/${PROGRAM_NAME}${SHISH_SUFFIX}")

option(DO_CONFORMANCE_TESTS "Also run the tests/posix conformance suite" ON)
option(DO_YASH_TESTS "Also run the tests/yash conformance suite (off by default -- tests/yash/random-y.tst hangs and eats a 120s TIMEOUT on every run, see BUGS)" OFF)

if(DO_TESTS)
  include(CTest)

  foreach(TEST ${TESTS})
    basename(NAME "${TEST}")
    add_test(
      NAME "${NAME}"
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
      COMMAND "${SHISH_PATH}" "${TEST}")
  endforeach()

  if(BUILD_BINARY_AST AND BUILD_SHPARSE AND BUILD_SHFORMAT)
    set_tests_properties(binary-ast.sh PROPERTIES ENVIRONMENT
      "SHISH_BIN=${SHISH_PATH};SHPARSE_BIN=$<TARGET_FILE:shparse>;SHFORMAT_BIN=$<TARGET_FILE:shformat>")
  endif()

  if(BUILD_SHPARSE)
    set_tests_properties(shparse-ext.sh PROPERTIES ENVIRONMENT
      "SHISH_BIN=${SHISH_PATH};SHPARSE_BIN=$<TARGET_FILE:shparse>")
  endif()

  file(GLOB LIB_TESTS tests/lib/*.c)

  if(NOT BUILD_BINARY_AST)
    list(FILTER LIB_TESTS EXCLUDE REGEX "tree_serialize_test\\.c")
  endif()

  foreach(SRC ${LIB_TESTS})
    basename(NAME "${SRC}" .c)

    # unit test (C, links against the in-tree libowfat)
    add_executable(${NAME} ${SRC})
    target_link_libraries(${NAME} PRIVATE ${LIBOWFAT_LIBRARY})
    add_test(NAME ${NAME} COMMAND ${NAME})
  endforeach()

  # this one tests code in src/, on trees built by the parser
  if(BUILD_BINARY_AST)
    target_link_libraries(tree_serialize_test PRIVATE libshell ${LIBOWFAT_LIBRARY})
  endif()

  # tests/posix/*.tst and tests/yash/*.tst: yash's own POSIX/self conformance suite 
  # yash's run-test.sh harness interprets each *.tst file's test_oE/ test_x/... cases). 
  # 
  # Each file is one CTest case, wrapped by tests/run-tst.sh (which drives the harness under bash -- it needs $LINENO
  # and alias-expansion-in-scripts, neither of which dash has, and bash needs -O expand_aliases explicitly for the latter)
  # and translates its per-case PASSED/FAILED/SKIPPED result file into a single pass/fail for the whole test.
  #
  # Re-enabled (2026-07-23): this was disabled because tests/posix/fnmatch-p.tst hung the testee at 100% CPU, 
  # which made a plain `ctest`/`make test` run that included this suite never return. Fixed by path_fnmatch()'s bracket-class
  # rewrite (fixes/67) -- confirmed the whole suite (239 files across both directories) now completes in about a minute with no
  # hangs. Most individual files still fail (POSIX compliance triage is ongoing, see TODO.md) -- that's expected and is 
  # what CTest is here to report, not a reason to keep this off.
  #
  # tests/yash split into its own DO_YASH_TESTS option, off by default (2026-07-24): unlike the rest of the corpus, 
  # tests/yash/random-y.tst hangs and only terminates via its own 120s TIMEOUT (BUGS: yash-random-y-tst-hangs), so it alone dominates
  # a default `ctest` run's wall time. tests/posix has no such straggler and stays on by default under DO_CONFORMANCE_TESTS.
  set(CONFORMANCE_SUITES)

  if(DO_CONFORMANCE_TESTS)
    set_add(CONFORMANCE_SUITES posix)
  endif()

  if(DO_YASH_TESTS)
    set_add(CONFORMANCE_SUITES yash)
  endif()

  # tests/posix/*.tst files marked "%REQUIRETTY%" gate themselves on "../checkfg" (tests/checkfg.c -- restored from git history, 
  # fixes/213's follow-up: it existed as of commit caa1ea28 but had gone missing from the tree, silently turning every one of these 
  # 44 files into an unconditional skip via "command not found" rather than a real "no controlling terminal" check) and self-skip
  # without a real controlling terminal. DO_PTY_TESTS (off by default -- Linux/POSIX pty ioctls, and it changes timing/behavior for a
  # job-control-sensitive slice of the suite) wraps just those files in tests/pty-run (tests/pty-run.c), which gives the testee a real
  # pty-backed session/controlling terminal instead of letting them opt out. checkfg itself is always built when conformance tests are
  # on, on any POSIX platform, so the self-skip check is a real check rather than a missing-binary error either way.
  if(DO_CONFORMANCE_TESTS AND NOT WINDOWS_NATIVE)
    add_executable(checkfg tests/checkfg.c)

    # tests/posix/run-test.sh's *.tst files reference "../checkfg" from inside a per-run tests/posix/tmp.$$ work directory it creates
    # itself, so the binary has to live at tests/posix/checkfg in the source tree -- same place run-test.sh already leaves its own
    # tmp.NNNNN/.trs artifacts (BUGS: harness-leaves-tmp-dirs).
    set_target_properties(checkfg PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/tests/posix")

    option(DO_PTY_TESTS "Run the tests/posix/*.tst files gated on a real controlling terminal (%REQUIRETTY%) under tests/pty-run instead of letting them self-skip" OFF)

    if(DO_PTY_TESTS)
      add_executable(pty-run tests/pty-run.c)
    endif()
  endif()

  foreach(SUITE ${CONFORMANCE_SUITES})
    file(GLOB CONFORMANCE_TESTS "tests/${SUITE}/*.tst")

    foreach(TEST ${CONFORMANCE_TESTS})
      basename(NAME "${TEST}")

      set(REQUIRETTY_MARK)

      if(SUITE STREQUAL "posix"
         AND DO_PTY_TESTS
         AND NOT WINDOWS_NATIVE)
        file(STRINGS "${TEST}" REQUIRETTY_MARK REGEX "%REQUIRETTY%")
      endif()

      if(REQUIRETTY_MARK)
        add_test(
          NAME "${SUITE}/${NAME}"
          WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
          COMMAND "$<TARGET_FILE:pty-run>" -t 60 -- sh "tests/run-tst.sh" "${SHISH_PATH}" "tests/${SUITE}" "${NAME}")
      else()
        add_test(
          NAME "${SUITE}/${NAME}"
          WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
          COMMAND sh "tests/run-tst.sh" "${SHISH_PATH}" "tests/${SUITE}" "${NAME}")
      endif()

      set_tests_properties("${SUITE}/${NAME}" PROPERTIES TIMEOUT 120)
    endforeach()
  endforeach()
endif()

# cpack: a tarball of the installed files, plus a .deb when dpkg is there
#   cmake --build build/x86_64-linux-gnu && (cd build/x86_64-linux-gnu && cpack)
string(TOLOWER "${CMAKE_SYSTEM_NAME}" PACKAGE_SYSTEM)
set(CPACK_PACKAGE_NAME "${PACKAGE_NAME}")
set(CPACK_PACKAGE_VERSION "${PACKAGE_VERSION}")
set(CPACK_PACKAGE_CONTACT "Roman Senn <roman.l.senn@gmail.com>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "a small POSIX-ish shell in C")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/rsenn/shish")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/COPYING")
# PACKAGE_FLAVOR names what else distinguishes the build: -DPACKAGE_FLAVOR=musl-static, ...
set(PACKAGE_FLAVOR "" CACHE STRING "suffix of the package name (libc, linkage, builtin set)")
set(CPACK_PACKAGE_FILE_NAME "${PACKAGE_NAME}-${PACKAGE_VERSION}-${PACKAGE_SYSTEM}-${CMAKE_SYSTEM_PROCESSOR}")

if(PACKAGE_FLAVOR)
  set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_FILE_NAME}-${PACKAGE_FLAVOR}")
endif()

set(CPACK_GENERATOR TGZ)
set(CPACK_SOURCE_GENERATOR TGZ)

find_program(DPKG_EXECUTABLE dpkg)

# a .deb only for the distribution's own libc and architecture
if(DPKG_EXECUTABLE AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING AND NOT PACKAGE_FLAVOR)
  list(APPEND CPACK_GENERATOR DEB)
  set(CPACK_DEBIAN_PACKAGE_SECTION shells)
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
endif()

include(CPack)

include(cmake/Report.cmake)
print_report()
