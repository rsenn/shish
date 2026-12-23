# cfg-lock DIR
#   Serialise configures of one build dir. Call only from inside ( ).
#
# Mechanism    opens "DIR.lock" (a sibling of the build dir, never deleted)
#              on fd 9 and takes flock(1) on it
#
#              the lock lives until the calling subshell exits
#
#              tries without blocking first, says "waiting for DIR.lock" on
#              stderr, then blocks until the other configure is done
#
# Why          two configures of one dir at once leave a cache without the
#              toolchain file: the Linux build then fails on missing
#              sys/wait.h, termios.h and sigaction
#
# Returns      0 at once when flock(1) is missing (no lock, no error)
#
#              0 at once when this subshell already holds DIR
#              (CFG_LOCKED == DIR)
#
#              1 if the lock file cannot be opened
#
# Also         creates the parent directory of DIR if needed
#
#              delete DIR.lock together with DIR when you remove a build dir
#              by hand
#
cfg-lock() {
  [ "$CFG_LOCKED" = "$1" ] && return 0
  command -v flock >/dev/null 2>&1 || return 0
  mkdir -p "$(dirname "$1")"
  exec 9>"$1.lock" || return 1
  flock -n 9 || { echo "cfg: waiting for $1.lock (another configure is running)" 1>&2; flock 9; }
  CFG_LOCKED=$1
}

# cfg [CMAKE-ARGS...]
#   Configure the source tree in the current directory with cmake.
#   The base every cfg-* below is built on; used bare it is a native build.
#
# Target       the machine running it, unless TOOLCHAIN or the caller's
#              CC/CXX say otherwise
#
# Compiler     gcc/g++, else clang/clang++
#
#              ignored when a TOOLCHAIN file is given and CC is unset
#              (the file names its own compiler)
#
# Generator    $generator, default "CodeLite - Unix Makefiles"
#
# Build dir    $builddir, default build/<host>
#
#              host = "gcc -dumpmachine" with "-pc-" dropped, e.g.
#              x86_64-linux-gnu (MSYS hosts keep the "-pc-")
#
#              with a TOOLCHAIN file: build/<toolchain name>
#
# Log          NAME.log in the current directory
#
#              NAME = last component of the caller's $builddir; empty
#              (".log") when cfg derives builddir itself
#
#              the pipe into tee makes the exit status tee's, not cmake's
#
# Environment (all optional)
#
#   CC CXX         compilers
#
#   TYPE           CMAKE_BUILD_TYPE, default Debug (the project default is
#                  MinSizeRel: pass TYPE=MinSizeRel to measure size)
#
#   STATIC TYPE    STATIC=yes|1|on, or a TYPE containing "static",
#                  adds -DENABLE_PIC=OFF
#
#   TOOLCHAIN      -DCMAKE_TOOLCHAIN_FILE=...
#
#   prefix         install prefix, default /usr/local
#                  (/mingw64, /mingw32 or /usr for a native x86_64/i686 host)
#
#   libdir         default $prefix/lib, plus "/$host" when that exists
#
#   PKG_CONFIG     made absolute with which(1) when it has no "/"
#
#   VERBOSE        verbose makefiles
#
#   MAKE CMAKE     make program, cmake executable
#
# Quirks
#   - Runs in a subshell: nothing it sets leaks into your shell.
#
#   - Arguments passed by a wrapper come after cfg's own -D options, so
#     they win (cmake keeps the last -D of a name).
#
#   - Takes cfg-lock for the build dir.
#
#   - Always writes compile_commands.json.
#
cfg() {
 (# a toolchain file names its own compiler: only a CC from the caller may override it
  [ -e "$TOOLCHAIN" ] && [ -z "$CC" ] && toolchain_cc=
  if type gcc 2>/dev/null >/dev/null && type g++ 2>/dev/null >/dev/null; then
    : ${CC:=gcc} ${CXX:=g++}
  elif type clang 2>/dev/null >/dev/null && type clang++ 2>/dev/null >/dev/null; then
    : ${CC:=clang} ${CXX:=clang++}
  fi

  : ${build:=`$CC -dumpmachine | sed 's|-pc-|-|g'`}

  if [ -z "$host" -a -z "$builddir" ]; then
    host=$build
    case "$host" in
      x86_64-w64-mingw32) host="$host"; : ${builddir=build/$host}; : ${prefix=/mingw64} ;;
      i686-w64-mingw32) host="$host"; : ${builddir=build/$host}; : ${prefix=/mingw32} ;;
      x86_64-pc-*) host="$host"; : ${builddir=build/$host}; : ${prefix=/usr} ;;
      i686-pc-*) host="$host"; : ${builddir=build/$host}; : ${prefix=/usr} ;;
    esac
  fi

  : ${prefix:=/usr/local}
  : ${libdir:=$prefix/lib}
  [ -d "$libdir/$host" ] && libdir=$libdir/$host

  if [ -e "$TOOLCHAIN" ]; then
    cmakebuild=$(basename "$TOOLCHAIN" .cmake)
    cmakebuild=${cmakebuild%.toolchain}
    cmakebuild=${cmakebuild#toolchain-}
    : ${builddir=build/$cmakebuild}
  else
   : ${builddir=build/$host}
  fi
  case "$host" in
    *msys*) ;;
    *) test -n "$builddir" && builddir=`echo $builddir | sed 's|-pc-|-|g'` ;;
  esac
  
  case $(uname -o) in
   # MSys|MSYS|Msys) SYSTEM="MSYS" ;;
    *) SYSTEM="Unix" ;;
  esac

  case "$STATIC:$TYPE" in
    YES:*|yes:*|y:*|1:*|ON:*|on:* | *:*[Ss]tatic*) set -- "$@" \
      -DENABLE_PIC=OFF ;;
  esac

  [ -n "$PKG_CONFIG_PATH" ] && echo "PKG_CONFIG_PATH=$PKG_CONFIG_PATH" 1>&2
  [ -n "$PKG_CONFIG" ] && case "$PKG_CONFIG" in
     */*) ;;
     *) PKG_CONFIG=$(which "$PKG_CONFIG") ;; 
  esac
  : ${generator:="CodeLite - Unix Makefiles"}

  [ -n "$builddir" ] && { cfg-lock "$builddir" || exit 1; }
  mkdir -p $builddir
  : ${relsrcdir=`realpath --relative-to "$builddir" .`}
  : set -x
  cd "${builddir:-.}"
  IFS="$IFS "
 set -- -Wno-dev \
    -G "$generator" \
    ${prefix:+-DCMAKE_INSTALL_PREFIX="$prefix"} \
    ${VERBOSE:+-DCMAKE_VERBOSE_MAKEFILE=${VERBOSE:-OFF}} \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DCMAKE_BUILD_TYPE="${TYPE:-Debug}" \
    ${toolchain_cc-${CC:+-DCMAKE_C_COMPILER="$CC"}} \
    ${toolchain_cc-${CXX:+-DCMAKE_CXX_COMPILER="$CXX"}} \
    ${PKG_CONFIG:+-DPKG_CONFIG_EXECUTABLE="$PKG_CONFIG"} \
    ${TOOLCHAIN:+-DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN"} \
    ${MAKE:+-DCMAKE_MAKE_PROGRAM="$MAKE"} \
    "$@" \
    $relsrcdir 
  eval "${CMAKE:-cmake} \"\$@\""
 ) 2>&1 |tee "${builddir##*/}.log"
}

# cfg-linux32 [CMAKE-ARGS...]
#   32-bit x86 Linux build on a 64-bit Linux host.
#
# Target       i686-linux-gnu, runs on the host kernel
#
# Toolchain    i686-linux-gnu-gcc
#
#              else i686-pc-linux-gnu-gcc
#
#              else plain gcc with -m32 appended to CFLAGS
#              (only CFLAGS: pass CXXFLAGS and LDFLAGS yourself)
#
# Libraries    PKG_CONFIG_PATH forced to /usr/lib/i386-linux-gnu/pkgconfig
#              (Debian multiarch)
#
#              CMAKE_SYSTEM_LIBRARY_PATH forced to /usr/lib/i386-linux-gnu
#
#              needs the i386 -dev packages and a 32-bit libc
#              (gcc-multilib / libc6-dev-i386)
#
# Build dir    build/i686-linux-gnu
#
# Quirks
#   - No toolchain file: cmake sees a native build.
#
cfg-linux32() {
 (build=$(gcc -dumpmachine | sed 's|-pc-|-|g')
  host=${build%%-*}-linux-gnu
  host=i686-${host#*-}
  
  if type i686-linux-gnu-gcc 2>/dev/null >/dev/null; then
    CC=i686-linux-gnu-gcc
    export CC
  elif type i686-pc-linux-gnu-gcc 2>/dev/null >/dev/null; then
    CC=i686-pc-linux-gnu-gcc
    export CC
  else
    : ${CC="gcc"}
    CFLAGS="${CFLAGS:+$CFLAGS }-m32"
    export CC CFLAGS
  fi
  
  export PKG_CONFIG_PATH=/usr/lib/i386-linux-gnu/pkgconfig

  : ${builddir=build/$host}
  cfg \
    -DCMAKE_SYSTEM_LIBRARY_PATH=/usr/lib/i386-linux-gnu \
    "$@")
}


# cfg-android [CMAKE-ARGS...]
#   Cross build for 32-bit ARM Android with the old android-cmake toolchain.
#
# Target       armeabi-v7a, API level 21 (Android 5.0)
#
#              native code only: for adb shell, not for an APK
#
# Toolchain    $TOOLCHAIN, default /opt/android-cmake/android.cmake
#              (the android-cmake project, not the NDK's own file)
#
# Sysroot      /opt/arm-linux-androideabi/sysroot/usr
#              as install prefix and CMAKE_PREFIX_PATH
#
#              pkg-config is arm-linux-androideabi-pkg-config
#
# Make         /usr/bin/make forced as CMAKE_MAKE_PROGRAM
#
# Build dir    build/android
#
# Quirks
#   - OpenCV 3.4.1's Android SDK (abi-armeabi-v7a) is hard-wired through
#     CMAKE_MODULE_PATH and OpenCV_DIR: edit both for another version.
#
#   - cfg-termux is the same toolchain aimed at the Termux prefix.
#
cfg-android ()
{
  (: ${builddir=build/android}
    cfg \
  -DCMAKE_INSTALL_PREFIX=/opt/arm-linux-androideabi/sysroot/usr \
  \
  -DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN:-/opt/android-cmake/android.cmake} \
  -DANDROID_NATIVE_API_LEVEL=21 \
  -DPKG_CONFIG_EXECUTABLE=arm-linux-androideabi-pkg-config \
  -DCMAKE_PREFIX_PATH=/opt/arm-linux-androideabi/sysroot/usr \
  -DCMAKE_MAKE_PROGRAM=/usr/bin/make \
   -DCMAKE_MODULE_PATH="/opt/OpenCV-3.4.1-android-sdk/sdk/native/jni/abi-armeabi-v7a" \
   -DOpenCV_DIR="/opt/OpenCV-3.4.1-android-sdk/sdk/native/jni/abi-armeabi-v7a" \
   "$@"
    )
}

# cfg-diet [CMAKE-ARGS...]
#   Static build against dietlibc, the small libc (the point of this project).
#   Normally reached through cfg-diet64 or cfg-diet32, which set the arch.
#
# Target       <arch>-linux-diet, host kernel; no shared libraries.
# 
# Toolchain    $CC (default gcc) with the "diet" wrapper as compiler and linker
#              launcher ($launcher -> CMAKE_C_COMPILER_LAUNCHER and
#              CMAKE_C_LINKER_LAUNCHER; the linker launcher needs cmake 3.21).
#              
# Layout       prefix /opt/diet
#              libdir /opt/diet/lib-<arch>
#              bindir /opt/diet/bin-<arch>
#              
#              FIND_ROOT_PATH and CMAKE_SYSTEM_LIBRARY_PATH under the same prefix.
#              
# pkg-config   pkgconf if installed, else pkg-config; PKG_CONFIG_PATH defaults
#              to $libdir/pkgconfig (the .pc files of the dietlibc-built libs).
#              
# Build dir    build/<arch>-linux-diet
#
# Quirks
#   - Uses ${var/-gnu/-diet}: bash only, not POSIX sh.
#   - -DENABLE_SHARED=OFF is always set.
#   - Called bare it guesses the arch from "$CC -dumpmachine" and has no
#     launcher: prefer cfg-diet64/cfg-diet32.
#     
cfg-diet() {
 (: ${build=$(${CC:-gcc} -dumpmachine | sed 's|-pc-|-|g')}
  : ${host=${build/-gnu/-diet}}
  : ${prefix=/opt/diet}
  : ${libdir=/opt/diet/lib-${host%%-*}}
  : ${bindir=/opt/diet/bin-${host%%-*}}
  : ${CC=gcc}

  export CC

  if type pkgconf >/dev/null; then
    export PKG_CONFIG=`type pkgconf 2>&1 |sed 's,.* is ,,'`
  elif type pkg-config >/dev/null; then
    export PKG_CONFIG=`type pkg-config 2>&1 |sed 's,.* is ,,'`
  fi

  : ${PKG_CONFIG_PATH="$libdir/pkgconfig"}; export PKG_CONFIG_PATH
  
  : ${builddir=build/${host%-*}-diet}
  : ${prefix=/opt/diet}

  export builddir prefix
  cfg \
    -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DENABLE_SHARED=OFF \
    -DCMAKE_FIND_ROOT_PATH="$prefix" \
    -DCMAKE_SYSTEM_LIBRARY_PATH="$prefix/lib-${host%%-*}" \
      ${launcher:+-DCMAKE_C_COMPILER_LAUNCHER="$launcher"} \
      ${launcher:+-DCMAKE_C_LINKER_LAUNCHER="$launcher"} \
  -DPKG_CONFIG_EXECUTABLE="$PKG_CONFIG" \
    "$@")
}

# cfg-diet64 [CMAKE-ARGS...]
#   cfg-diet for x86_64.
#
# Target       x86_64-linux-diet
#
# Launcher     /usr/lib/x86_64-linux-gnu/diet/bin/diet when present
#              (Debian's dietlibc-dev)
#
#              else "diet" from PATH
#
# Libraries    /opt/diet/lib-x86_64
#
#              /opt/diet/lib-x86_64/pkgconfig as PKG_CONFIG_PATH
#
# Build dir    build/x86_64-linux-diet
#
cfg-diet64() {
 (build=$(gcc -dumpmachine | sed 's|-pc-|-|g')
  host=${build%%-*}-linux-diet
  host=x86_64-${host#*-}

  PKG_CONFIG_PATH=/opt/diet/lib-x86_64/pkgconfig
  : ${builddir=build/$host}

  if test -e /usr/lib/x86_64-linux-gnu/diet/bin/diet; then
    launcher=/usr/lib/x86_64-linux-gnu/diet/bin/diet
  else
    launcher=diet
  fi
  
  export CFLAGS PKG_CONFIG_PATH launcher builddir

  cfg-diet \
    -DCMAKE_SYSTEM_LIBRARY_PATH=/opt/diet/lib-x86_64 \
  "$@")
}

# cfg-diet32 [CMAKE-ARGS...]
#   cfg-diet for 32-bit x86.
#
# Target       i686-linux-diet
#
# Toolchain    i686-linux-gnu-gcc when installed (kept if the caller set CC)
#
#              else the default gcc with -m32 appended to CFLAGS
#
# Launcher     /usr/lib/i386-linux-gnu/diet/bin/diet when present
#
#              else "diet" from PATH
#
# Libraries    /opt/diet/lib-i386
#              (the directory says "i386", the triple says "i686")
#
#              /opt/diet/lib-i386/pkgconfig as PKG_CONFIG_PATH
#
# Build dir    build/i686-linux-diet
#
cfg-diet32() {
 (build=$(gcc -dumpmachine | sed 's|-pc-|-|g')
  host=${build%%-*}-linux-diet
  host=i686-${host#*-}
 
  if type ${host%-diet}-gnu-gcc >/dev/null; then
    : ${CC=${host%-diet}-gnu-gcc}
  else
    CFLAGS="${CFLAGS:+$CFLAGS }-m32"
  fi

  PKG_CONFIG_PATH=/opt/diet/lib-i386/pkgconfig

  if test -e /usr/lib/i386-linux-gnu/diet/bin/diet; then
    launcher=/usr/lib/i386-linux-gnu/diet/bin/diet
  else
    launcher=diet
  fi

  : ${builddir=build/$host}

  export CC CFLAGS PKG_CONFIG_PATH launcher builddir

  cfg-diet \
    -DCMAKE_SYSTEM_LIBRARY_PATH=/opt/diet/lib-i386 \
    "$@")
}

# cfg-mingw [CMAKE-ARGS...]
#   Cross build for Windows with MinGW-w64, from Linux.
#   Normally reached through cfg-mingw32 or cfg-mingw64.
#
# Target       $host, default <build arch>-w64-mingw32
#
#              native Windows, no Cygwin/MSYS runtime: the WINDOWS_NATIVE
#              code paths are used
#
# Toolchain    /opt/cmake-toolchains/mingw64.cmake for x86_64-*
#
#              else /opt/cmake-toolchains/mingw32.cmake
#
#              override with TOOLCHAIN
#
# Sysroot      /usr/$host/sys-root/mingw (the Fedora/RPM layout)
#
#              used for prefix, bindir, libdir and PKG_CONFIG_PATH
#
# Build dir    build/$host
#
# Quirks
#   - The default host follows the arch of the build machine: ask for the
#     other width with cfg-mingw32/64.
#
#   - On MSYS2's own MinGW shell use plain cfg: it picks /mingw64 or
#     /mingw32 as prefix by itself.
#
cfg-mingw() {
 (build=$(gcc -dumpmachine)
  : ${host=${build%%-*}-w64-mingw32}
  : ${prefix=/usr/$host/sys-root/mingw}

  case "$host" in
    x86_64-*) : ${TOOLCHAIN=/opt/cmake-toolchains/mingw64.cmake} ;;
    *) : ${TOOLCHAIN=/opt/cmake-toolchains/mingw32.cmake} ;;
  esac

  : ${PKG_CONFIG_PATH=/usr/${host}/sys-root/mingw/lib/pkgconfig}

  export TOOLCHAIN PKG_CONFIG_PATH
  
  : ${builddir=build/$host}
  bindir=$prefix/bin \
  libdir=$prefix/lib \
  cfg \
    "$@")
}

# cfg-mingw32 [CMAKE-ARGS...]
#   cfg-mingw for 32-bit Windows.
#
# Target       i686-w64-mingw32, toolchain mingw32.cmake
#
# Build dir    build/i686-w64-mingw32
#
cfg-mingw32() {
  host=i686-w64-mingw32 cfg-mingw "$@"
}

# cfg-mingw64 [CMAKE-ARGS...]
#   cfg-mingw for 64-bit Windows.
#
# Target       x86_64-w64-mingw32, toolchain mingw64.cmake
#
# Build dir    build/x86_64-w64-mingw32
#
cfg-mingw64() {
  host=x86_64-w64-mingw32 cfg-mingw "$@"
}

# cfg-tcc [CMAKE-ARGS...]
#   Build with the Tiny C Compiler.
#
#   SHADOWED: a second cfg-tcc further down replaces this one when the
#   file is sourced; edit that one.
#
# Target       <arch>-linux-tcc on the host, with tcc's own include and
#              lib dirs
#
# Toolchain    $TCC, default tcc, as CC
#
#              the arch is parsed out of the "tcc -vv" library path
#              (tcc must report one)
#
# Layout       prefix /usr
#              includedir /usr/lib/<arch>/tcc/include
#              libdir /usr/lib/<arch>/tcc/
#              bindir /usr/bin
#
# Build dir    build/<arch>-linux-tcc
#
# Quirks
#   - CXX stays g++ (tcc has no C++): C++ targets still use gcc.
#
cfg-tcc() {
 (build=$(tcc  -vv | sed 's,^[^ \t].*/lib/\([^/]*\)/.*,\1,p' -n)
  host=${build/-gnu/-tcc}
  : ${builddir=build/$host}
  prefix=/usr
  includedir=/usr/lib/$build/tcc/include
  libdir=/usr/lib/$build/tcc/
  bindir=/usr/bin

  CC=${TCC:-tcc} \
  cfg \
    "$@")
}

# cfg-musl [CMAKE-ARGS...]
#   Build against musl libc through the musl-gcc wrapper.
#   Normally reached through cfg-musl64 or cfg-musl32.
#
# Target       <arch>-linux-musl on the host kernel
#
# Toolchain    CC=musl-gcc and PKG_CONFIG=musl-pkg-config, both in PATH
#
#              CXX stays g++: the wrapper does not do C++
#
# Layout       prefix /opt/musl
#              includedir $prefix/include/<host>
#              libdir $prefix/lib/<host>
#              bindir $prefix/bin/<host>
#
#              shell variables only: cmake is not told about them
#
# Build dir    build/<arch>-linux-musl
#
# Quirks
#   - -DENABLE_SHARED=OFF only stops libraries being built shared: add
#     -DLINK_STATIC=ON for a static executable.
#
#   - Uses ${var%-*}: host = build triple minus its last component,
#     plus "-musl".
#
cfg-musl() {
 (: ${build=$(${CC:-gcc} -dumpmachine | sed 's|-pc-|-|g')}
  host=${build%-*}-musl

 : ${prefix=/opt/musl}
 : ${includedir=$prefix/include/$host}
 : ${libdir=$prefix/lib/$host}
 : ${bindir=$prefix/bin/$host}
 : ${builddir=build/$host}

  CC=musl-gcc \
  PKG_CONFIG=musl-pkg-config \
  cfg \
    -DENABLE_SHARED=OFF \
    "$@")
}


# cfg-musl64 [CMAKE-ARGS...]
#   cfg-musl for x86_64.
#
# Target       x86_64-linux-musl
#
# Build dir    build/x86_64-linux-musl
#
cfg-musl64() {
 (build=$(gcc -dumpmachine | sed 's|-pc-|-|g')
  host=${build%%-*}-linux-musl
  host=x86_64-${host#*-}

  : ${builddir=build/$host}
  
  CC="musl-gcc" \
  cfg-musl \
  "$@")
}

# cfg-musl32 [CMAKE-ARGS...]
#   cfg-musl for 32-bit x86.
#
# Target       i686-linux-musl
#
# Toolchain    musl-gcc with -m32 appended to CFLAGS
#              (only CFLAGS, not CXXFLAGS or LDFLAGS)
#
# Build dir    build/i686-linux-musl
#
# Quirks
#   - The stock musl-gcc wrapper of a 64-bit install links the 64-bit
#     musl: linking needs an i386 musl build and wrapper in PATH.
#
cfg-musl32() {
 (build=$(gcc -dumpmachine | sed 's|-pc-|-|g')
  host=$(echo "$build" | sed "s|x86_64|i686| ; s|-gnu|-musl|")

  : ${builddir=build/$host}

  CC="musl-gcc" \
  CFLAGS="${CFLAGS:+$CFLAGS }-m32" \
  cfg-musl \
  "$@")
}

# cfg-msys [CMAKE-ARGS...]
#   Build for the MSYS2 runtime (the Cygwin-derived msys-2.0.dll, POSIX
#   emulation on Windows), cross-compiled from Linux.
#   Normally reached through cfg-msys32 or cfg-msys64.
#
# Target       $host, default <build arch>-pc-msys
#
#              not native Windows: the POSIX flavour, with fork() and a
#              /usr tree
#
# Toolchain    /opt/cmake-toolchains/msys64.cmake for x86_64*
#
#              else /opt/cmake-toolchains/msys32.cmake
#
#              TOOLCHAIN is overwritten, not defaulted
#
# Sysroot      /usr/$host/sysroot/usr as prefix
#
#              .../lib/pkgconfig as PKG_CONFIG_PATH
#
# Build dir    build/$host (the "-pc-" is kept, unlike the other builds)
#
# Quirks
#   - Prints "host:" twice and "builddir:" while it runs: leftover debug
#     output. "builddir:" comes before the default is set, so it is empty
#     unless the caller gave one.
#
#   - $build is passed on to cfg so that cfg does not re-derive it.
#
cfg-msys() {
 (echo "host: $host"
  build=$(gcc -dumpmachine)
  : ${host=${build%%-*}-pc-msys}
  : ${prefix=/usr/$host/sysroot/usr}
echo "host: $host"
  : ${PKG_CONFIG_PATH=/usr/${host}/sysroot/usr/lib/pkgconfig}

  export PKG_CONFIG_PATH

  case "$host" in
    x86_64*) TOOLCHAIN=/opt/cmake-toolchains/msys64.cmake ;;
   *) TOOLCHAIN=/opt/cmake-toolchains/msys32.cmake ;;
  esac
  export TOOLCHAIN
  echo "builddir: $builddir"

  : ${builddir=build/$host}

  bindir=$prefix/bin \
  libdir=$prefix/lib \
  host=$host \
  build=$build \
  cfg \
    "$@")
}

# cfg-msys32 [CMAKE-ARGS...]
#   cfg-msys for 32-bit MSYS2.
#
# Target       i686-pc-msys, toolchain msys32.cmake
#
# Build dir    build/i686-pc-msys
#
cfg-msys32() {
  host=i686-pc-msys \
    cfg-msys "$@"
}

# cfg-msys64 [CMAKE-ARGS...]
#   cfg-msys for 64-bit MSYS2.
#
# Target       x86_64-pc-msys, toolchain msys64.cmake
#
# Build dir    build/x86_64-pc-msys
#
cfg-msys64() {
  host=x86_64-pc-msys \
    cfg-msys "$@"
}


# cfg-termux [CMAKE-ARGS...]
#   Cross build whose install prefix is Termux's, for Android phones.
#
# Target       32-bit ARM (armeabi-v7a), API level 21
#
#              installs into /data/data/com.termux/files/usr: the result
#              runs from a Termux session, not from adb shell's /system
#
# Toolchain    $TOOLCHAIN, default /opt/android-cmake/android.cmake
#
#              pkg-config is arm-linux-androideabi-pkg-config
#
# Search path  CMAKE_PREFIX_PATH is the Termux prefix
#              CMAKE_MODULE_PATH is <prefix>/lib/cmake
#
#              so libraries come from a Termux copy
#
# Make         /usr/bin/make forced as CMAKE_MAKE_PROGRAM
#
# Build dir    build/termux
#
# Quirks
#   - Same shape as cfg-android, without the OpenCV paths.
#
cfg-termux()
{
  (: ${builddir=build/termux}
    cfg \
  -DCMAKE_INSTALL_PREFIX=/data/data/com.termux/files/usr \
  \
  -DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN:-/opt/android-cmake/android.cmake} \
  -DANDROID_NATIVE_API_LEVEL=21 \
  -DPKG_CONFIG_EXECUTABLE=arm-linux-androideabi-pkg-config \
  -DCMAKE_PREFIX_PATH=/data/data/com.termux/files/usr \
  -DCMAKE_MAKE_PROGRAM=/usr/bin/make \
   -DCMAKE_MODULE_PATH="/data/data/com.termux/files/usr/lib/cmake" \
   "$@"
    )
}

# cfg-tcc [CMAKE-ARGS...]
#   Build with the Tiny C Compiler (the definition in effect).
#
# Target       <arch>-linux-tcc on the host
#
# Toolchain    $TCC, default tcc, as CC
#
#              the arch comes from "cc -dumpmachine" with "-pc-" dropped:
#              the native compiler's triple, not tcc's
#
# Layout       prefix /usr
#              includedir /usr/lib/<arch>/tcc/include
#              libdir /usr/lib/<arch>/tcc/
#              bindir /usr/bin
#
# Build dir    build/<arch>-linux-tcc
#
# Quirks
#   - Replaces the first cfg-tcc above (same name).
#
#   - CXX stays g++: tcc compiles no C++.
#
#   - Uses ${var/-gnu/-tcc}: bash only.
#
cfg-tcc() {
 (build=$(cc -dumpmachine | sed 's|-pc-|-|g')
  host=${build/-gnu/-tcc}
  : ${builddir=build/$host}
  prefix=/usr
  includedir=/usr/lib/$build/tcc/include
  libdir=/usr/lib/$build/tcc/
  bindir=/usr/bin

  CC=${TCC:-tcc} \
  cfg \
    "$@")
}
  

# cfg-android64 [CMAKE-ARGS...]
#   Cross build for 64-bit ARM Android with a custom android-cmake toolchain.
#
# Target       aarch64, API level 21
#
# Toolchain    $TOOLCHAIN, default /opt/android64-cmake/android64.cmake
#
# Sysroot      /opt/aarch64-linux-android64eabi/sysroot/usr
#              as install prefix and CMAKE_PREFIX_PATH
#
#              pkg-config is aarch64-linux-android64eabi-pkg-config
#
#              "android64eabi" is a local naming, not the NDK's
#              aarch64-linux-android
#
# Build dir    build/android64
#
# Quirks
#   - CMAKE_MODULE_PATH and OpenCV_DIR point at OpenCV 3.4.1's
#     "abi-armeabi-v7a" directory although the target is aarch64: copied
#     from cfg-android, probably wants arm64-v8a.
#
cfg-android64 () 
{ 
    ( : ${builddir=build/android64};
    cfg -DCMAKE_INSTALL_PREFIX=/opt/aarch64-linux-android64eabi/sysroot/usr -DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN:-/opt/android64-cmake/android64.cmake} -DANDROID_NATIVE_API_LEVEL=21 -DPKG_CONFIG_EXECUTABLE=aarch64-linux-android64eabi-pkg-config -DCMAKE_PREFIX_PATH=/opt/aarch64-linux-android64eabi/sysroot/usr -DCMAKE_MAKE_PROGRAM=/usr/bin/make -DCMAKE_MODULE_PATH="/opt/OpenCV-3.4.1-android64-sdk/sdk/native/jni/abi-armeabi-v7a" -DOpenCV_DIR="/opt/OpenCV-3.4.1-android64-sdk/sdk/native/jni/abi-armeabi-v7a" "$@" )
}

# cfg-aarch64 [CMAKE-ARGS...]
#   Cross build for 64-bit ARM Linux (Raspberry Pi on a 64-bit OS, ARM
#   servers) from an x86_64 host.
#
# Target       aarch64-<build os>, e.g. aarch64-linux-gnu
#
# Toolchain    $TOOLCHAIN, default
#              /opt/cmake-toolchains/aarch64-linux-gnu.toolchain.cmake
#
# Sysroot      prefix /usr/aarch64-linux-gnu/sysroot/usr
#              (exported together with TOOLCHAIN)
#
# pkg-config   $(which <host>-pkg-config), e.g. aarch64-linux-gnu-pkg-config
#
#              empty when it is not installed: that also masks a PKG_CONFIG
#              from the caller, and no -DPKG_CONFIG_EXECUTABLE is passed
#
# Build dir    build/<host>
#
# Quirks
#   - cfg-rpi4 uses its own toolchain file for the Pi.
#
cfg-aarch64() {
 (: ${build=$(cc -dumpmachine | sed 's|-pc-|-|g')}
  : ${host=aarch64-${build#*-}}
  : ${builddir=build/$host}

  : ${prefix=/usr/aarch64-linux-gnu/sysroot/usr}

  : ${TOOLCHAIN=/opt/cmake-toolchains/aarch64-linux-gnu.toolchain.cmake}
  export prefix TOOLCHAIN

  PKG_CONFIG=$(which ${host}-pkg-config) \
  cfg "$@")
}

# cfg-emscripten [CMAKE-ARGS...]
#   Build to WebAssembly with Emscripten, to run in a browser or node.
#
# Target       wasm32 plus JavaScript glue
#
#              no real processes (no fork/exec), a virtual filesystem,
#              pthreads off
#
# Toolchain    emcc / em++
#
#              toolchain file $EMSCRIPTEN/cmake/Modules/Platform/Emscripten.cmake
#
#              EMSCRIPTEN defaults to the directory of emcc in PATH
#              (so cmake/ must sit next to the emcc found there)
#
#              TOOLCHAIN is overwritten, not defaulted
#
# Flags        compile: -sUSE_PTHREADS=0 -DEMSCRIPTEN=1
#
#              link: -sWASM=1 -sLLD_REPORT_UNDEFINED
#              (undefined symbols are errors)
#
# Output       an .html page (CMAKE_EXECUTABLE_SUFFIX)
#
#              main() is not run on load: -sINVOKE_RUN=0, and callMain is
#              exported as a runtime method, so the page calls
#              Module.callMain(args) itself
#
# Build dir    build/emscripten
#
# Quirks
#   - Static only: ENABLE_SHARED, BUILD_SHARED_LIBS and ENABLE_PIC are off.
#
cfg-emscripten() {
 (: ${builddir=build/emscripten}
  TOOLCHAIN="${EMSCRIPTEN:=$(dirname $(which emcc))}/cmake/Modules/Platform/Emscripten.cmake"

  export TOOLCHAIN
  
  CC="emcc" CXX="em++" \
  LDFLAGS="-sWASM=1 -sLLD_REPORT_UNDEFINED" \
  CFLAGS="-sUSE_PTHREADS=0 -DEMSCRIPTEN=1" \
  CXXFLAGS="-sUSE_PTHREADS=0 -DEMSCRIPTEN=1" \
  cfg \
    -DCMAKE_EXE_LINKER_FLAGS="-s WASM=1 -sEXPORTED_RUNTIME_METHODS=['callMain'] -sINVOKE_RUN=0" \
    -DCMAKE_EXECUTABLE_SUFFIX=".html" \
    -DENABLE_SHARED=OFF \
    -DBUILD_SHARED_LIBS=OFF \
    -DENABLE_PIC=FALSE \
    "$@")
}

# cfg-wasm [CMAKE-ARGS...]
#   Bare wasm32 build with plain clang: no libc, no OS, no sysroot.
#
# Target       wasm32, CMAKE_SYSTEM_NAME Generic
#              (cmake assumes nothing about the platform)
#
# Toolchain    clang / clang++ with --target=wasm32 in CFLAGS, CXXFLAGS
#              and LDFLAGS
#
# Build dir    build/wasm32-clang
#
# Quirks
#   - Only code that needs no libc headers can build: for a runnable
#     shell use cfg-wasi or cfg-wasix.
#
#   - Static only: ENABLE_SHARED and ENABLE_PIC are off.
#
cfg-wasm() {
 (builddir=build/wasm32-clang
  CC="clang" CXX="clang++" \
  CFLAGS="--target=wasm32" \
  CXXFLAGS="--target=wasm32" \
  LDFLAGS="--target=wasm32" \
  cfg \
    -DCMAKE_SYSTEM_NAME=Generic \
    -DCMAKE_SYSTEM_PROCESSOR=wasm32 \
    -DENABLE_SHARED=OFF \
    -DENABLE_PIC=FALSE \
    "$@")
}

# cfg-wasi [CMAKE-ARGS...]
#   Build for WASI (WebAssembly System Interface) with wasi-sdk, to run
#   under wasmtime, wasmer, node or a browser shim.
#
# Target       wasm32-wasi, WASI preview 1
#
#              no fork/exec, no signals beyond the emulation
#              (-D_WASI_EMULATED_SIGNAL is added to CFLAGS)
#
# Toolchain    $WASI_SDK_PREFIX, default /opt/wasi-sdk
#
#              else the highest /opt/wasi-sdk-NN found
#              (compared by major number only)
#
#              clang and clang++ from its bin/
#
#              toolchain file share/cmake/wasi-sdk-p1.cmake
#
# Build dir    build/wasi
#
#              TYPE defaults to MinSizeRel here, not Debug
#
# Options      ENABLE_SHARED=OFF
#              ENABLE_ALL_BUILTINS=ON
#              BUILD_AST_HARNESS=ON
#              BUILD_SHFORMAT=OFF
#
#              DO_CONFORMANCE_TESTS=OFF (the suite needs a real host)
#
# Quirks
#   - A toolchain file only takes effect in a fresh build dir: if the
#     existing CMakeCache.txt lacks CMAKE_TOOLCHAIN_FILE, or the dir was
#     configured for another system, CMakeCache.txt and CMakeFiles/ are
#     deleted first.
#
#   - Takes cfg-lock itself before that deletion, so a parallel configure
#     cannot see the half-removed cache.
#
cfg-wasi() {
 (if [ -z "$WASI_SDK_PREFIX" ]; then
    WASI_SDK_PREFIX=/opt/wasi-sdk
    if [ ! -x "$WASI_SDK_PREFIX/bin/clang" ]; then
      # the newest /opt/wasi-sdk-NN
      newest=0
      for d in /opt/wasi-sdk-[0-9]*; do
        v=${d##*-}
        v=${v%%.*}
        if [ -x "$d/bin/clang" ] && [ "$v" -gt "$newest" ] 2>/dev/null; then
          newest=$v
          WASI_SDK_PREFIX=$d
        fi
      done
    fi
  fi
  : ${builddir=build/wasi}
  TYPE=${TYPE:-MinSizeRel}
  export CC="${WASI_SDK_PREFIX}/bin/clang" CXX="${WASI_SDK_PREFIX}/bin/clang++"
  cfg-lock "$builddir" || exit 1
  # a toolchain file only takes effect in a fresh build dir: one configured as
  # Linux (no -DCMAKE_TOOLCHAIN_FILE) would build with glibc headers missing
  if [ -e "$builddir/CMakeCache.txt" ] && ! grep -q '^CMAKE_TOOLCHAIN_FILE' "$builddir/CMakeCache.txt" ||
     ! grep -qs 'CMAKE_SYSTEM_NAME "WASI"' "$builddir"/CMakeFiles/*/CMakeSystem.cmake; then
    rm -rf "$builddir/CMakeCache.txt" "$builddir/CMakeFiles"
  fi
  CFLAGS="${CFLAGS:+$CFLAGS }-D_WASI_EMULATED_SIGNAL" \
  cfg \
    -DCMAKE_TOOLCHAIN_FILE="${WASI_SDK_PREFIX}/share/cmake/wasi-sdk-p1.cmake" \
    -DENABLE_SHARED=OFF \
    -DENABLE_ALL_BUILTINS=ON \
    -DBUILD_AST_HARNESS=ON \
    -DBUILD_SHFORMAT=OFF \
    -DDO_CONFORMANCE_TESTS=OFF \
    "$@")
}

# cfg-wasi-web [CMAKE-ARGS...]
#   cfg-wasi for the browser: the shell talks to a terminal the page supplies.
#
# Differences  -DWASI_TTY=ON
#              -DBUILTIN_FETCH=ON
#
# Build dir    build/wasi-tty (a caller's $builddir wins)
#
# Output       build/wasi-tty/shish-web.wasm
#
#              tcgetattr/tcsetattr are not libc calls here but imports from
#              the "wasi_tty" module, which the hosting page must provide
#
cfg-wasi-web() {
  builddir=${builddir:-build/wasi-tty} cfg-wasi -DWASI_TTY=ON -DBUILTIN_FETCH=ON "$@"
}

# cfg-wasix [CMAKE-ARGS...]
#   Build for WASIX, the POSIX-ier WASI of Wasmer (fork, exec, threads,
#   sockets, signals provided by the runtime), compiled with wasixcc.
#
# Toolchain    $PWD/cmake/toolchain-wasix.cmake: run it from the repository
#              root
#
#              WASIXCC_WASM_EXCEPTIONS=no is exported, because fork() is
#              only declared in the asyncify (non-EH) sysroot
#
# Build dir    build/wasix, fixed: a caller's $builddir is not honoured
#
#              TYPE defaults to MinSizeRel
#
# Options      ENABLE_SHARED=OFF
#              ENABLE_PIC=FALSE
#              ENABLE_ALL_BUILTINS=ON
#              BUILD_AST_HARNESS=ON
#              BUILD_SHFORMAT=OFF
#              DO_CONFORMANCE_TESTS=OFF
#
#              BUILTIN_COMPRESS, BUILTIN_UNCOMPRESS, BUILTIN_DIGEST
#
# Quirks
#   - HAVE_MMAP_FUNC=1 and HAVE_MUNMAP=1 are preset: a cross build cannot
#     run the try-compile probes, so the cache is told the answers.
#
#   - CFLAGS gets -D_WASI_EMULATED_SIGNAL as in cfg-wasi.
#
cfg-wasix() {
 (builddir=build/wasix
  TYPE=${TYPE:-MinSizeRel}
  # no wasm EH: fork() is only declared in the asyncify (non-EH) sysroot
  export WASIXCC_WASM_EXCEPTIONS=no
  CFLAGS="${CFLAGS:+$CFLAGS }-D_WASI_EMULATED_SIGNAL" \
  cfg \
    -DCMAKE_TOOLCHAIN_FILE="$PWD/cmake/toolchain-wasix.cmake" \
    -DHAVE_MMAP_FUNC=1 -DHAVE_MUNMAP=1 \
    -DENABLE_ALL_BUILTINS=ON -DBUILTIN_COMPRESS=ON -DBUILTIN_UNCOMPRESS=ON -DBUILTIN_DIGEST=ON \
    -DENABLE_SHARED=OFF \
    -DENABLE_PIC=FALSE \
    -DBUILD_AST_HARNESS=ON \
    -DBUILD_SHFORMAT=OFF \
    -DDO_CONFORMANCE_TESTS=OFF \
    "$@")
}

# cfg-cosmo [CMAKE-ARGS...]
#   Build one Actually Portable Executable with Cosmopolitan (cosmocc): a
#   single file that runs on Linux, macOS, Windows, FreeBSD, NetBSD and
#   OpenBSD, on x86_64 and aarch64.
#
# Target       x86_64-unknown-cosmo
#
#              cmake is told the system is Linux (it knows no Cosmopolitan)
#
#              static only: LINK_STATIC=ON, BUILD_SHARED_LIBS=OFF,
#              STATIC=yes -> ENABLE_PIC=OFF
#
# Toolchain    $cosmo, default /opt/cosmopolitan/cosmocc, first in PATH
#
#              CC, CXX, AR are x86_64-unknown-cosmo-{cc,c++,ar}
#
#              -mcosmo appended to CFLAGS and CXXFLAGS
#
# Layout       prefix /opt/cosmopolitan/cosmos
#
# Build dir    build/cosmopolitan
#
# Quirks
#   - cosmocc runs its helpers (fixupobj) as APE binaries through the
#     kernel. With wine's binfmt_misc "MZ" entry registered after the APE
#     one, wine takes them and never returns: cmake hangs at its first
#     link ("Checking alloca()").
#
#     cfg-cosmo runs fixupobj under "timeout 10" first and, on a hang,
#     prints the fix (re-register APE, or switch wine off) and exits 1.
#
#   - The result starts by itself only when the APE loader or binfmt_misc
#     is set up: otherwise start it as "sh ./shish".
#
cfg-cosmo() {
 (: ${cosmo:=/opt/cosmopolitan/cosmocc}
  PATH=$cosmo/bin:$PATH
  : ${build:=$(gcc -dumpmachine | sed 's|-pc-|-|g')}
  : ${host:=x86_64-unknown-cosmo}
  : ${builddir:=build/cosmopolitan}
  : ${prefix:=/opt/cosmopolitan/cosmos}
  : ${CC:=x86_64-unknown-cosmo-cc}
  : ${CXX:=x86_64-unknown-cosmo-c++}
  : ${AR:=x86_64-unknown-cosmo-ar}
  export PATH CC CXX AR build host builddir prefix
  # cosmocc runs APE helpers (fixupobj) through the kernel: with wine's binfmt "MZ" entry registered after
  # the APE one, wine gets them and never returns, and cmake hangs at its first link ("Checking alloca()")
  timeout 10 "$cosmo/bin/fixupobj" </dev/null >/dev/null 2>&1
  if [ $? = 124 ]; then
    echo "cfg-cosmo: $cosmo/bin/fixupobj hangs: wine's binfmt_misc entry takes the APE binaries (both match MZ)." >&2
    echo "  fix, as root (the newest entry wins):  echo -1 >/proc/sys/fs/binfmt_misc/APE;" >&2
    echo "    echo ':APE:M::MZqFpD::/usr/bin/ape:' >/proc/sys/fs/binfmt_misc/register" >&2
    echo "  or switch wine off:  echo -1 >/proc/sys/fs/binfmt_misc/wine" >&2
    exit 1
  fi
  CFLAGS="${CFLAGS:+$CFLAGS }-mcosmo" CXXFLAGS="${CXXFLAGS:+$CXXFLAGS }-mcosmo" \
  STATIC=yes cfg \
    -DCMAKE_SYSTEM_NAME=Linux \
    -DLINK_STATIC=ON \
    -DBUILD_SHARED_LIBS=OFF \
    "$@")
}

# cfg-rpi4 [CMAKE-ARGS...]
#   Cross build for the Raspberry Pi 4 (Cortex-A72).
#
# Target       whatever /opt/cmake-toolchains/rpi4.toolchain.cmake says
#              (read it for the exact triple, sysroot and CPU flags)
#
# Toolchain    TOOLCHAIN is overwritten, not defaulted
#
# Layout       prefix /usr/local (the prefix on the Pi, not in the sysroot)
#
# Build dir    build/rpi4
#
# Quirks
#   - No pkg-config is set up here.
#
#   - cfg-aarch64 is the generic aarch64 Linux target.
#
cfg-rpi4() {
 (TOOLCHAIN=/opt/cmake-toolchains/rpi4.toolchain.cmake
  : ${builddir=build/rpi4}
  : ${prefix=/usr/local}
  cfg "$@")
}
