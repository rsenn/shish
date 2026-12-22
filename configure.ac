# ===========================================================================
#
# GNU autoconf template for shish
#
# initialize autoconf (require version 2.5x)
# ---------------------------------------------------------------------------
AC_PREREQ([2.50])

dnl "--program-name=NAME" is this project's own option: configure rejects unknown ones, so it gets a
dnl case of its own in autoconf's argument parser, ahead of "--program-prefix"
m4_define([_AC_INIT_PARSE_ARGS], m4_bpatsubst(m4_dquote(m4_defn([_AC_INIT_PARSE_ARGS])),
  [  -program-prefix | --program-prefix | ], [  -program-name | --program-name)
    ac_prev=program_name_arg ;;
  -program-name=* | --program-name=*)
    program_name_arg=$ac_optarg ;;

\&]))
AC_INIT([shish], [0.10])
AC_CONFIG_SRCDIR([src/sh/sh_main.c])
dnl AC_LANG_SOURCE([C])

# check for compiling modes
# ---------------------------------------------------------------------------
AC_CHECK_COLOR

# set some info stuff
# ---------------------------------------------------------------------------
AC_SET_ARGS

# set directories
# ---------------------------------------------------------------------------
AC_CONFIG_HEADERS([config.h])
AC_CONFIG_SRCDIR([src/sh/sh_main.c])
# dnl AC_CONFIG_AUX_DIR([autoconf])

# check host and target
# ---------------------------------------------------------------------------
# dnl AC_CANONICAL_HOST
# dnl AC_CANONICAL_TARGET

# check for programs needed to build shish
# ---------------------------------------------------------------------------
AC_DIETLIBC([/opt/diet /usr/diet])
AC_PROG_CC([cc gcc])
AC_PROG_CC_C99

# quote-only include path for src/ (its features.h must not shadow
# <features.h>): -iquote (gcc, clang), else only the build dir's src/
# (tcc; builtin_config.h lives there, the rest is included relatively)
# ---------------------------------------------------------------------------
AC_MSG_CHECKING([whether $CC supports -iquote])
ac_save_CFLAGS="$CFLAGS"
CFLAGS="$CFLAGS -iquote ."
AC_COMPILE_IFELSE([AC_LANG_PROGRAM([], [])],
  [IQUOTE_SRC='-iquote $(top_srcdir)/src -iquote $(top_builddir)/src'; ac_iquote_ok=yes],
  [IQUOTE_SRC='-I$(top_builddir)/src'; ac_iquote_ok=no])
CFLAGS="$ac_save_CFLAGS"
AC_MSG_RESULT([$ac_iquote_ok])
AC_SUBST(IQUOTE_SRC)
AC_PROG_AR
AC_PROG_RANLIB
AC_PROG_INSTALL

# check for operating system features
# ---------------------------------------------------------------------------
AC_C_INLINE
AC_FUNC_ALLOCA

dnl AX_CHECK_COMPILE_FLAG([-Wl,--no-whole-archive],[AC_SUBST([PREADD],[-Wl,--whole-archive])
dnl AC_SUBST([POSTADD],[-Wl,--no-whole-archive])
dnl ])


dnl AC_CHECK_LIB([owfat], [array_allocate])
dnl AC_CHECK_TERMIOS
AC_CHECK_LIB([m],[powl],[LIBS="$LIBS -lm"])

dnl AC_FUNC_POLL([cp $srcdir/iopause.h2 iopause.h], [cp $srcdir/iopause.h1 iopause.h])
dnl AC_FUNC_EPOLL
dnl AC_FUNC_KQUEUE
dnl AC_FUNC_SELECT([cp $srcdir/select.h2 select.h], [cp $srcdir/select.h1 select.h])
dnl AC_FUNC_SENDFILE
dnl AC_FUNC_DEVPOLL
dnl AC_TYPE_SOCKLEN
dnl AC_TYPE_UINT8_T
dnl AC_TYPE_UINT16_T
dnl AC_TYPE_UINT32_T
dnl AC_TYPE_UINT64_T
AC_DEFUN([STDINT_INCLUDES],[
#include <inttypes.h>
#include <stdint.h>
])
AC_CHECK_SIZEOF([uint8_t], [], [STDINT_INCLUDES])
AC_CHECK_SIZEOF([uint16_t], [], [STDINT_INCLUDES])
AC_CHECK_SIZEOF([uint32_t], [], [STDINT_INCLUDES])
AC_CHECK_SIZEOF([uint64_t], [], [STDINT_INCLUDES])

dnl AC_CHECK_TYPE([uint8_t], [], [AC_TYPE_UINT8_T], [STDINT_INCLUDES])
dnl AC_CHECK_TYPE([uint16_t], [], [AC_TYPE_UINT16_T], [STDINT_INCLUDES])
dnl AC_CHECK_TYPE([uint32_t], [], [AC_TYPE_UINT32_T], [STDINT_INCLUDES])
dnl AC_CHECK_TYPE([uint64_t], [], [AC_TYPE_UINT64_T], [STDINT_INCLUDES])

dnl AC_IPV6
dnl AC_SCOPE_ID
dnl AC_CHECK_N2I
AC_CHECK_HEADERS([unistd.h io.h pwd.h grp.h signal.h sys/types.h sys/signal.h alloca.h],,,[])
AC_CHECK_TYPES([pid_t],[AC_DEFINE([HAVE_PID_T],[1],[Define to 1 if you have the 'pid_t' type])])
AC_CHECK_FUNC([glob],AC_DEFINE_UNQUOTED([HAVE_GLOB],[1],[Define to 1 if you have the 'glob' function]))
AC_CHECK_FUNC([globfree],AC_DEFINE_UNQUOTED([HAVE_GLOBFREE],[1],[Define to 1 if you have the 'globfree' function]))

dnl USE_MMAP: map files read by the shell instead of read(2) (the USE_MMAP option of the CMake build)
AC_ARG_ENABLE([mmap],[AC_HELP_STRING([--disable-mmap], [read files with read(2) instead of mmap(2)])],[],[enable_mmap=yes])
AS_IF([test "x$enable_mmap" = xyes],[AC_CHECK_FUNC([mmap],[AC_DEFINE([USE_MMAP],[1],[Define to 1 to read files through mmap()])])])

AC_CHECK_FUNC([issetugid],AC_DEFINE_UNQUOTED([HAVE_ISSETUGID],[1],[Define to 1 if you have the 'issetugid' function]))

dnl AM_CONDITIONAL([HAVE_GLOB],[test x$ac_cv_func_glob = xyes])
dnl AM_CONDITIONAL([HAVE_GLOBFREE],[test x$ac_cv_func_globfree = xyes])

if test x$ac_cv_func_globfree = xyes; then
	NO_GLOB="#"
else
	NO_GLOB=""
fi
AC_SUBST([NO_GLOB])

AC_CHECK_FUNC([gethostname],[],[dnl

	AC_MSG_CHECKING(for gethostname in -lws2_32)
	old_LIBS="$LIBS"
	LIBS="$LIBS -lws2_32"

	AC_LINK_IFELSE([AC_LANG_PROGRAM([[
		/*int __stdcall gethostname(char *, int);*/
		#include <winsock2.h>
		]], [[
		gethostname(0,0);
		]])],[
		AC_DEFINE_UNQUOTED([HAVE_GETHOSTNAME],[1],[Define this if you have the 'gethostname' function])
		AC_MSG_RESULT([yes])
		],[
			AC_MSG_RESULT([no])
			LIBS="$old_LIBS"
		])
		
])
AC_CHECK_FUNCS([sethostname sys_siglist lstat readlink getpwuid_r getpwuid getgrgid_r getgrgid getpwnam getgrnam getppid timegm])

dnl fork() needs a hardcoded result on two platform families, the same
dnl as the CMake build (see cmake/Checks.cmake for the full
dnl reasoning): native Windows has no libc fork() for AC_CHECK_FUNC to
dnl find, but lib/unix/fork.c supplies one (via RtlCloneUserProcess);
dnl Emscripten/WASI's musl libc provides a real, linkable fork()
dnl symbol that AC_CHECK_FUNC would happily find, but the underlying
dnl syscall has no implementation in a single-threaded wasm module and
dnl fails at runtime (ENOSYS). Cygwin and MSYS both provide a real
dnl POSIX fork() of their own, so they fall through to the plain check
dnl below like every other POSIX target.
AC_EGREP_CPP([shish_yes_windows_native],[
#if (defined(_WIN32) || defined(_WIN64) || defined(__MINGW32__) || \
     defined(__MINGW64__) || defined(MSVC)) && \
    !defined(__CYGWIN__) && !defined(__MSYS__)
shish_yes_windows_native
#endif
],[shish_windows_native=yes],[shish_windows_native=no])

AC_EGREP_CPP([shish_yes_forkless_wasm],[
#if defined(__EMSCRIPTEN__) || defined(__wasi__)
shish_yes_forkless_wasm
#endif
],[shish_forkless_wasm=yes],[shish_forkless_wasm=no])

if test "x$shish_windows_native" = xyes; then
	AC_DEFINE_UNQUOTED([HAVE_FORK],[1],[Define this if you have a working fork() -- see cmake/Checks.cmake for why this isn't a plain existence check on every platform])
elif test "x$shish_forkless_wasm" = xyes; then
	: # leave HAVE_FORK undefined
else
	AC_CHECK_FUNC([fork],AC_DEFINE_UNQUOTED([HAVE_FORK],[1],[Define this if you have a working fork() -- see cmake/Checks.cmake for why this isn't a plain existence check on every platform]))
fi
AC_CHECK_TYPE([ssize_t],AC_DEFINE_UNQUOTED([HAVE_SSIZE_T],[1],[Define this if you have the 'ssize_t' type]),[],[
#ifdef HAVE_UNISTD_H
#include <unistd.h>
#endif
#ifdef HAVE_IO_H
#include <io.h>
#endif
#ifdef HAVE_SYS_TYPES_H
#include <sys/types.h>
#endif
])

AC_CHECK_TYPE([uid_t],AC_DEFINE_UNQUOTED([HAVE_UID_T],[1],[Define this if you have the 'uid_t' type]),[],[
#ifdef HAVE_SYS_TYPES_H
#include <sys/types.h>
#endif
#ifdef HAVE_PWD_H
#include <pwd.h>
#endif
])

AC_CHECK_TYPE([sigset_t],AC_DEFINE_UNQUOTED([HAVE_SIGSET_T],[1],[Define this if you have the 'sigset_t' type]),[],[
#ifdef HAVE_SIGNAL_H
#include <signal.h>
#endif
#ifdef HAVE_SYS_SIGNAL_H
#include <sys/signal.h>
#endif
])

dnl AC_CHECK_TERMIOS


AC_CHECK_HEADER([sys/wait.h],[AC_DEFINE_UNQUOTED([HAVE_SYS_WAIT_H],[1],[Define this if you have the `sys/wait.h' header file])])
AC_CHECK_HEADER([termios.h],[AC_DEFINE_UNQUOTED([HAVE_TERMIOS_H],[1],[Define this if you have the `termios.h' header file])])

AC_CHECK_HEADER([glob.h],[AC_DEFINE_UNQUOTED([HAVE_GLOB_H],[1],[Define this if you have the `glob.h' header file])])
AC_CHECK_FUNC([glob],[AC_DEFINE_UNQUOTED([HAVE_GLOB],[1],[Define this if you have the `glob' function])])

AC_CHECK_HEADER([fcntl.h],[AC_DEFINE_UNQUOTED([HAVE_FCNTL_H],[1],[Define this if you have the `fcntl.h' header file])])
AC_CHECK_FUNC([fcntl],[AC_DEFINE_UNQUOTED([HAVE_FCNTL],[1],[Define this if you have the `fcntl' function])])

# set debugging stuff after compiler test (-Werror could fuck it up)
# ---------------------------------------------------------------------------
AC_CHECK_DEP
AC_CHECK_DEBUG
AC_CHECK_MAINTAINER

CPPFLAGS="$CPPFLAGS -DHAVE_CONFIG_H=1"

AC_SUBST([CPPFLAGS])
dnl 
dnl AC_SUBST([PIC],[#])
dnl AC_SUBST([DLM_TRUE],[#])
dnl AC_SUBST([A_LIB],[#])
dnl AC_SUBST([DLM_TRUE],[#])
dnl AC_SUBST([NO_A_LIB],[#])
dnl AC_SUBST([NO_PIE_LIB],[#])
dnl AC_SUBST([PIE_LIB],[#])
AC_SUBST([WIN32_TRUE],[#])

# check for needed types
# ---------------------------------------------------------------------------

dnl ALL_BUILTINS: every BUILTIN_<name> switch; DEFAULT_BUILTINS: the minimal and
dnl default tier. Both come from src/builtin/builtins.map (read through
dnl builtins.awk) when this file is turned into ./configure, so re-run
dnl autogen.sh after adding a builtin.
m4_define([ALL_BUILTINS],
  m4_normalize(m4_esyscmd([awk -v mode=names -f src/builtin/builtins.awk src/builtin/builtins.map])))

m4_define([DEFAULT_BUILTINS],
  m4_normalize(m4_esyscmd([awk -v mode=tier -v tiers=md -f src/builtin/builtins.awk src/builtin/builtins.map])))

#echo "ALL_BUILTINS: m4_defn([ALL_BUILTINS])" 1>&2

dnl "all" leaves out digest (needs third_party/Hash-Algorithms, fetched by the
dnl CMake build only) and fetch (browser WASI build only).
m4_define([ALL_BUILTINS_NO_DIGEST],
  m4_normalize(m4_foreach_w([BUILTIN], m4_defn([ALL_BUILTINS]),
    [m4_case(BUILTIN, [digest], [], [fetch], [], [BUILTIN ])])))

if test -z "${enabled_builtins}"; then
  enabled_builtins="m4_defn([DEFAULT_BUILTINS])"
fi
dnl base sets replace the default tiers, like ENABLE_POSIX_BUILTINS / ENABLE_MINIMAL_BUILTINS in CMake
dnl (same lists as cmake/BuiltinGroups.cmake, tests/builtin-map.sh compares them)
m4_define([BASE_POSIX], [alias break cd command continue eval exec exit export false fc getopts hash jobs kill pwd read readonly return set shift source times trap true type ulimit umask unset wait])
m4_define([BASE_MINIMAL], [alias break cd command continue eval exec exit export fc getopts hash jobs read readonly return set shift source times trap type ulimit umask unset wait])
AC_ARG_ENABLE([posix-builtins], [AC_HELP_STRING([--enable-posix-builtins], [build only the POSIX shell builtins (plus any group)])], [
  if test "x$enableval" = xyes; then enabled_builtins="BASE_POSIX"; fi])
AC_ARG_ENABLE([minimal-builtins], [AC_HELP_STRING([--enable-minimal-builtins], [the POSIX shell builtins without a /bin program (wins over --enable-posix-builtins)])], [
  if test "x$enableval" = xyes; then enabled_builtins="BASE_MINIMAL"; fi])
AC_MSG_CHECKING([for builtins])
AC_ARG_ENABLE([builtins],[AC_HELP_STRING([--enable-builtins=LIST], [also enable these builtins (space or comma separated; "all" or "*" = every builtin)])],[
  for b in `echo "$enableval" | tr ',' ' '`; do
    case "$b" in
      all|'*') enabled_builtins="m4_defn([ALL_BUILTINS_NO_DIGEST])" ;;
      yes|no) ;;
      *) case " $enabled_builtins " in
           *" $b "*) ;;
           *) enabled_builtins="$enabled_builtins $b" ;;
         esac ;;
    esac
  done])
dnl group templates, same lists as cmake/BuiltinGroups.cmake (tests/builtin-map.sh compares them)
m4_define([GROUP_COREUTILS], [basename cat chgrp chmod chown cp cut date dirname env find head hostname id link ln ls mkdir mktemp mv nl paste readlink realpath rm rmdir seq sleep sort split stat tail tee timeout touch tr uname uniq unlink wc which xargs])
m4_define([GROUP_TEXTUTILS], [awk grep sed])
m4_define([GROUP_PROCPS], [free pgrep pkill ps skill snice uptime vmstat])
m4_define([GROUP_COMPRESS], [compress uncompress])
m4_define([GROUP_ARCHIVER], [tar])
m4_define([GROUP_HARNESS], GROUP_COREUTILS GROUP_TEXTUTILS GROUP_PROCPS digest)

m4_define([BUILTIN_GROUP_SWITCH], [AC_ARG_ENABLE([$1-builtins], [AC_HELP_STRING([--enable-$1-builtins], [also enable the $1 group of builtins])], [
  if test "x$enableval" = xyes; then
    enabled_builtins="$enabled_builtins m4_defn([GROUP_$2])"
  fi])])
BUILTIN_GROUP_SWITCH([coreutils], [COREUTILS])
BUILTIN_GROUP_SWITCH([textutils], [TEXTUTILS])
BUILTIN_GROUP_SWITCH([procps], [PROCPS])
BUILTIN_GROUP_SWITCH([harness], [HARNESS])
BUILTIN_GROUP_SWITCH([compress], [COMPRESS])
BUILTIN_GROUP_SWITCH([archiver], [ARCHIVER])
AC_ARG_ENABLE([all-builtins], [AC_HELP_STRING([--enable-all-builtins], [enable every builtin (wins over the group switches; digest needs the CMake build)])], [
  if test "x$enableval" = xyes; then
    enabled_builtins="m4_defn([ALL_BUILTINS_NO_DIGEST])"
  fi])
dnl without libarchive there is no compress, uncompress or tar
AC_ARG_WITH([libarchive], [AC_HELP_STRING([--without-libarchive], [leave out compress, uncompress and tar])], [], [with_libarchive=yes])
if test "x$with_libarchive" = xno; then
  disabled_builtins="compress uncompress tar"
fi
AC_ARG_WITH([disabled-builtins], [AC_HELP_STRING([--with-disabled-builtins=LIST], [leave these builtins out (space or comma separated)])], [
  disabled_builtins="$disabled_builtins `echo "$withval" | tr ',' ' '`"])
AC_ARG_ENABLE([job-control], [AC_HELP_STRING([--disable-job-control], [no monitor mode, jobs, fg, bg])], [], [enable_job_control=yes])
AC_ARG_ENABLE([line-editing], [AC_HELP_STRING([--disable-line-editing], [no interactive line editor])], [], [enable_line_editing=yes])
AC_ARG_ENABLE([history], [AC_HELP_STRING([--disable-history], [no command history])], [], [enable_history=yes])
test "x$enable_job_control" = xno && disabled_builtins="$disabled_builtins jobs"
test "x$enable_history" = xno && disabled_builtins="$disabled_builtins history"
for b in $disabled_builtins; do
  enabled_builtins=`for e in $enabled_builtins; do test "x$e" = "x$b" || printf '%s ' "$e"; done`
done
if test -n "${enabled_builtins}"; then
  enabled_builtins=`set -- ${enabled_builtins}; IFS=" "; echo $* | tr ' ' '\n' | awk '!seen[[$0]]++' | tr '\n' ' '`
  enabled_builtins=`echo $enabled_builtins`
fi
AC_MSG_RESULT([${enabled_builtins}])

m4_foreach_w([BUILTIN], m4_defn([ALL_BUILTINS]), [
case " ${enabled_builtins} " in
 *" BUILTIN "*)
AC_DEFINE_UNQUOTED([BUILTIN_]m4_toupper(BUILTIN),[1],[Build the ]BUILTIN[ builtin])
  ;;
esac
])

# ===========================================================================
# Optional library checks: libarchive (for compress/uncompress builtins)
# ---------------------------------------------------------------------------

# Ensure autoconf doesn't error if pkg.m4 isn't installed when running autogen.sh
m4_pattern_allow([PKG_CHECK_MODULES])

AC_MSG_CHECKING([whether compress or uncompress builtins are enabled])

# We use AS_IF here because enabled_builtins is determined at configure time via m4_esyscmd
# and cannot be used with standard AM_CONDITIONALs.
has_archive_builtin=no
case " $enabled_builtins " in
  *" compress "*|*" uncompress "*)
    has_archive_builtin=yes
    ;;
esac

AC_MSG_RESULT([$has_archive_builtin])

AS_IF([test "x$has_archive_builtin" = xyes], [
  PKG_CHECK_MODULES([LIBARCHIVE], [libarchive],
    [
      AC_DEFINE([HAVE_LIBARCHIVE], [1], [Define to 1 if libarchive is available])
      # Add necessary CFLAGS and LIBS to the global variables
      CFLAGS="$CFLAGS $LIBARCHIVE_CFLAGS"
      LIBS="$LIBS $LIBARCHIVE_LIBS"
    ],
    [
      # Failure case: libarchive not found, but requested.
      # We treat this as a hard error because the user explicitly requested the feature.
      AC_MSG_ERROR([libarchive not found, but required by 'compress'/'uncompress' builtins. Install libarchive development packages or disable these builtins via --disable-builtins.])
    ]
  )
])

AC_DEFINE([HAVE_BUILTIN_CONFIG_H],[1],[builtin_table.c includes src/builtin_config.h])

dnl src/builtin_config.h: BUILTIN_<NAME> 1 or 0 for every builtin, what
dnl builtin_table.c and the eval/job/sh/term sources are compiled against
dnl (the CMake build writes the same file, see cmake/Builtins.cmake).
AC_CONFIG_COMMANDS([src/builtin_config.sh],
[
 # Ensure the target directory exists in the build tree
 AS_MKDIR_P([src])

 for b in $all_builtins; do
   ub=`echo $b | tr a-z A-Z`
   case " $enabled_builtins " in
     *" $b "*) echo "#define BUILTIN_$ub 1" ;;
     *) echo "#define BUILTIN_$ub 0" ;;
   esac
 done > src/builtin_config.h
],
[all_builtins="m4_defn([ALL_BUILTINS])"
enabled_builtins="$enabled_builtins"])

AC_SUBST([BUILTINS],[$enabled_builtins])

dnl sources named in builtins.map that no enabled builtin needs: the Makefile.in
dnl of their directory leaves them out of MODULES
builtin_off=`awk -v mode=off -v top=$srcdir -v enabled="$enabled_builtins" -f $srcdir/src/builtin/builtins.awk $srcdir/src/builtin/builtins.map | tr '\n' ' '`
AC_SUBST([BUILTIN_OFF],[$builtin_off])

# library subdirectories
# ---------------------------------------------------------------------------
dnl AC_CONFIG_LIBRARIES([lib/libowfat])
dnl AC_CONFIG_PROGRAMS([src/shish], [lib/libowfat.a])

dnl shparse2ast, the AST dumper: off by default like BUILD_SHPARSE2AST in CMake
AC_ARG_ENABLE([shparse2ast],[AC_HELP_STRING([--enable-shparse2ast], [also build the shparse2ast AST dumper])],[],[enable_shparse2ast=no])
AS_IF([test "x$enable_shparse2ast" = xyes],[SHPARSE2AST_PROGRAM='shparse2ast$(EXEEXT)'],[SHPARSE2AST_PROGRAM=])
AC_SUBST([SHPARSE2AST_PROGRAM])

# ---------------------------------------------------------------------------
# the switches of the CMake build (cmake/Options.cmake, CMakeLists.txt); off unless said otherwise
# ---------------------------------------------------------------------------
AC_DEFUN([SHISH_ENABLE], [AC_ARG_ENABLE([$1], [AC_HELP_STRING([--$4-$1], [$3])], [], [enable_[]m4_translit([$1], [-], [_])=$2])])

SHISH_ENABLE([minimal], [no], [optimize for size: libc regex, -fno-builtin, LTO], [enable])
SHISH_ENABLE([static], [no], [link the executables statically], [enable])
AC_ARG_ENABLE([lto], [AC_HELP_STRING([--enable-lto], [link-time optimization])], [], [enable_lto=$enable_minimal])
SHISH_ENABLE([strip], [no], [strip the executables], [enable])
SHISH_ENABLE([trace], [no], [compile in the SHISH_TRACE evaluator trace], [enable])
SHISH_ENABLE([werror], [no], [treat warnings as errors], [enable])
SHISH_ENABLE([utf8], [no], [utf-8 aware string processing], [enable])
SHISH_ENABLE([system-regex], [no], [use the libc regex.h for grep, find and expr], [enable])
SHISH_ENABLE([ast-harness], [no], [build the shish --ast-harness mode], [enable])
SHISH_ENABLE([shformat], [yes], [do not build shformat], [disable])
AC_ARG_WITH([efence], [AC_HELP_STRING([--with-efence], [link with Electric Fence])], [], [with_efence=no])

AS_IF([test "x$enable_static" = xyes], [CPPFLAGS="$CPPFLAGS -DLINK_STATIC=1"; LDFLAGS="$LDFLAGS -static"])
AS_IF([test "x$enable_minimal" = xyes], [CFLAGS="$CFLAGS -fno-builtin"; test "x$enable_static" = xyes || enable_system_regex=yes])
AS_IF([test "x$enable_lto" = xyes], [AX_CHECK_LINK_FLAG([-flto], [CFLAGS="$CFLAGS -flto"; LDFLAGS="$LDFLAGS -flto"])])
AS_IF([test "x$enable_strip" = xyes], [LDFLAGS="$LDFLAGS -s"])
AS_IF([test "x$enable_trace" = xyes], [CPPFLAGS="$CPPFLAGS -DENABLE_TRACE=1"])
AS_IF([test "x$enable_werror" = xyes], [CFLAGS="$CFLAGS -Werror"])
AS_IF([test "x$enable_utf8" = xyes], [CPPFLAGS="$CPPFLAGS -DUSE_UTF8=1"])
AS_IF([test "x$enable_system_regex" = xyes], [CPPFLAGS="$CPPFLAGS -DUSE_SYSTEM_REGEX=1"])
AS_IF([test "x$with_efence" = xyes], [AC_CHECK_LIB([efence], [malloc], [LIBS="$LIBS -lefence"], [AC_MSG_ERROR([--with-efence: libefence not found])])])

dnl branding, like PROGRAM_NAME in CMake (--program-name, parsed at the top of this file)
m4_divert_once([HELP_WITH], [  --program-name=NAME     name of the shell instead of shish])
test -n "$program_name_arg" || program_name_arg=shish
case "$program_name_arg" in
  [[!A-Za-z_]]* | *[[!A-Za-z0-9_-]]*) AC_MSG_ERROR([--program-name: letters, digits, _ and - only, not starting with a digit or -]) ;;
esac
program_env=`echo "$program_name_arg" | tr 'abcdefghijklmnopqrstuvwxyz-' 'ABCDEFGHIJKLMNOPQRSTUVWXYZ_'`
AC_DEFINE_UNQUOTED([PROGRAM_NAME], ["$program_name_arg"], [Name of the shell])
AC_DEFINE_UNQUOTED([PROGRAM_ENV], ["$program_env"], [Prefix of the shell's environment variables])
AC_SUBST([PROGRAM_NAME], [$program_name_arg])

JOB_OFF=
TERM_OFF=
AS_IF([test "x$enable_job_control" = xno], [CPPFLAGS="$CPPFLAGS -DNO_JOB_CONTROL=1"; JOB_OFF="job_banner job_print job_foreground"])
AS_IF([test "x$enable_line_editing" = xno], [CPPFLAGS="$CPPFLAGS -DNO_LINE_EDITING=1"
  TERM_OFF="term_ansi term_backspace term_complete term_delete term_end term_erase term_getline term_home term_insertc term_left term_newline term_overwritec term_redraw term_right term_search term_setline term_vimode term_vi_escape"])
AC_SUBST([JOB_OFF])
AC_SUBST([TERM_OFF])

dnl the sources of the harness are only compiled with --enable-ast-harness
AS_IF([test "x$enable_ast_harness" = xyes],
  [CPPFLAGS="$CPPFLAGS -DAST_HARNESS=1"; HARNESS_OFF=],
  [HARNESS_OFF="harness_run sh_splice sh_format sh_parse"])
AC_SUBST([HARNESS_OFF])
AS_IF([test "x$enable_shformat" = xyes], [SHFORMAT_PROGRAM='shformat$(EXEEXT)'], [SHFORMAT_PROGRAM=])
AC_SUBST([SHFORMAT_PROGRAM])

dnl compression codecs (LIBARCHIVE_<codec> in CMake): a codec that is off takes its builtin names with it
m4_foreach_w([CODEC], [zlib:GZIP bzip2:BZIP2 lz4:LZ4 lzma:LZMA zstd:ZSTD lzo2:LZO], [
  m4_define([CODEC_LIB], m4_substr(CODEC, 0, m4_index(CODEC, [:])))
  AC_ARG_WITH(CODEC_LIB, [AC_HELP_STRING([--without-]CODEC_LIB, [no ]CODEC_LIB[ in compress/uncompress])], [
    test "x$withval" = xno && CPPFLAGS="$CPPFLAGS -DLIBARCHIVE_NO_]m4_substr(CODEC, m4_incr(m4_index(CODEC, [:])))[=1"])
])
AC_SUBST([CPPFLAGS])

AC_CONFIG_FILES([
Makefile
config.mk
build.mk
doc/Makefile
doc/posix/Makefile
doc/man/Makefile
lib/Makefile
lib/alloc/Makefile
lib/arena/Makefile
lib/buffer/Makefile
lib/byte/Makefile
lib/date/Makefile
lib/fmt/Makefile
lib/hashmap/Makefile
lib/mmap/Makefile
lib/open/Makefile
lib/path/Makefile
lib/scan/Makefile
lib/shell/Makefile
lib/sig/Makefile
lib/str/Makefile
lib/stralloc/Makefile
lib/uint32/Makefile
lib/uint64/Makefile
lib/unix/Makefile
lib/utf8/Makefile
lib/byteset/Makefile
lib/dirlist/Makefile
lib/walk/Makefile
lib/wait/Makefile
text/Makefile
text/dfa/Makefile
text/sed/Makefile
text/awk/Makefile
scripts/Makefile
src/Makefile
src/ast/Makefile
src/builtin/Makefile
src/builtin/core/Makefile
src/builtin/extra/Makefile
src/builtin/filter/Makefile
src/eval/Makefile
src/exec/Makefile
src/expr/Makefile
src/expand/Makefile
src/wordlist/Makefile
src/fd/Makefile
src/fdstack/Makefile
src/fdtable/Makefile
src/filter/Makefile
src/history/Makefile
  src/harness/Makefile
  src/interrupt/Makefile
src/job/Makefile
src/parse/Makefile
src/prompt/Makefile
src/redir/Makefile
src/sh/Makefile
src/source/Makefile
src/term/Makefile
src/trace/Makefile
src/tree/Makefile
src/var/Makefile
src/vartab/Makefile])

AC_CONFIG_STATUS

# be verbose :)
# ---------------------------------------------------------------------------
AC_SUMMARIZE([prefix bindir sysconfdir],
             [COLOR DEPS_TRUE DEBUG | CC CPPFLAGS CFLAGS LDFLAGS LIBS],
             "%20s: %s")

AC_MSG_NOTICE([Enabled builtins: ${enabled_builtins}])

