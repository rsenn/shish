if ! type realpath 2>/dev/null >/dev/null; then

# realpath PATH
#   Fallback for systems without realpath(1); defined only when it is missing.
#
# Does         prints the absolute, symlink-free path of PATH
#              (a directory is entered with cd -P, a file keeps its basename)
#
# Quirks
#   - Knows no options: "realpath --relative-to DIR ." as cfg calls it does
#     not work with it.
#
#   - That is why defining it also sets relsrcdir=../.., the source dir as
#     seen from build/<name>: the build dir must be exactly two levels deep.
#
realpath() {
   (DIR=`dirname "$1"`
    BASE=`basename "$1"`
    test -d "$DIR/$BASE" && DIR="$DIR/$BASE" BASE=
    cd -P "$DIR" && echo "$PWD${BASE:+/$BASE}")
  }
  relsrcdir=../..
fi

# cfg [CONFIGURE-ARGS...]
#   Run the autotools ./configure of the source tree in a separate build dir.
#   The base every cfg-* below is built on; used bare it is a native build.
#
#   Source it by hand: cfg.sh only loads cfg-cmake.sh, and both files define
#   a function named cfg.
#
# Target       the machine running it, unless host differs from build
#              (then configure cross-compiles and looks for <host>-gcc)
#
# Build        $build, default "gcc -dumpmachine"
#
#              "--" in the triple is collapsed to "-"
#
#              unlike cfg-cmake.sh, "-pc-" is not removed
#
# Host         $host, default $build
#
# Build dir    $builddir, default build/$build, created if missing
#
# Source       $relsrcdir, the path from the build dir to the source dir
#              (default: computed with realpath --relative-to)
#
#              $CONFIGURE, default $relsrcdir/configure
#
#              $CONFIGURE_SHELL runs it, e.g. "sh -x" or "bash"
#
# Options      --build, --host, --prefix
#
#              --sysconfdir and --localstatedir, when $sysconfdir and
#              $localstatedir are set
#
#              --enable-color and --enable-dependency-tracking
#
#              --enable-debug when DEBUG=1, else --disable-debug
#
#              then the arguments of the caller
#
# Environment  prefix, default /usr/local
#
#              CC, CXX, CFLAGS, LIBS, PKG_CONFIG and so on are read by
#              configure itself
#
# Quirks
#   - bindir, libdir and includedir set by the wrappers below are NOT
#     passed on: only prefix, sysconfdir and localstatedir are. Add
#     --libdir=... to the arguments where one is needed.
#
#   - Uses --enable-{a,b}: bash only, not POSIX sh.
#
#   - No lock and no log file, unlike the cmake cfg.
#
#   - Prints "Configured in '<builddir>'" on success only.
#
cfg() { 
 (: ${build=$(gcc -dumpmachine)}

  case "$build" in
    *--*) build=${build%%--*}-${build#*--} ;;
  esac

  : ${host:=$build}
  : ${builddir=build/$build}

  : ${prefix:=/usr/local}

  mkdir -p $builddir;
  : ${relsrcdir=`realpath --relative-to "$builddir" .`}

  if [ "${DEBUG:-0}" -eq 1 ]; then
    debug="--enable-debug"
  else 
    debug="--disable-debug"
  fi

  cd $builddir
  ${CONFIGURE_SHELL} ${CONFIGURE:-"$relsrcdir"/configure} \
    ${build:+--build="$build"} \
    ${host:+--host="$host"} \
        --prefix="$prefix" \
        ${sysconfdir:+--sysconfdir="$sysconfdir"} \
        ${localstatedir:+--localstatedir="$localstatedir"} \
        --enable-{color,dependency-tracking} \
        $debug \
        "$@" &&
  echo "Configured in '$builddir'" 1>&2)
}
 

# cfg-android [CONFIGURE-ARGS...]
#   Cross build for 32-bit ARM Android with the standalone toolchain.
#
# Target       arm-linux-androideabi
#
# Toolchain    arm-linux-androideabi-gcc must be in PATH: configure finds it
#              from --host
#
# Sysroot      /opt/arm-linux-androideabi/sysroot/usr as prefix
#
#              PKG_CONFIG_PATH has its lib/pkgconfig and share/pkgconfig
#
# Build dir    build/arm-linux-androideabi
#
# Quirks
#   - TOOLCHAIN (/opt/cmake-toolchains/android.cmake) and CMAKE_PREFIX_PATH
#     are exported too: they are for cmake and ignored by configure.
#
cfg-android()
{
 (build=$(cc -dumpmachine)
  host=arm-linux-androideabi
  : ${builddir=build/$host}
 
  PKG_CONFIG_PATH=/opt/${host}/sysroot/usr/lib/pkgconfig:/opt/${host}/sysroot/usr/share/pkgconfig \
  TOOLCHAIN=/opt/cmake-toolchains/android.cmake \
  prefix=/opt/$host/sysroot/usr \
  CMAKE_PREFIX_PATH=/opt/$host/sysroot/usr \
  cfg "$@")
}

# cfg-android64 [CONFIGURE-ARGS...]
#   Cross build for 64-bit ARM Android with the standalone toolchain.
#
# Target       aarch64-linux-android
#
# Toolchain    CC=aarch64-linux-android-gcc
#              CXX=aarch64-linux-android-g++
#
# Sysroot      /opt/aarch64-linux-android/sysroot/usr as prefix
#
# Build dir    build/android64
#
# Quirks
#   - The triple is the NDK's, unlike cfg-cmake.sh's cfg-android64, which
#     uses a local "aarch64-linux-android64eabi".
#
#   - libdir is set but not passed on (see cfg).
#
cfg-android64() 
{
  (: ${builddir=build/android64}
  : ${host="aarch64-linux-android"}
  : ${prefix=/opt/aarch64-linux-android/sysroot/usr}
  
  libdir=$prefix/lib \
  CC="aarch64-linux-android-gcc" \
  CXX="aarch64-linux-android-g++" \
  cfg \
   "$@"
    )
}

# cfg-diet [CONFIGURE-ARGS...]
#   Build against dietlibc, the small libc (the point of this project).
#   Normally reached through cfg-diet64 or cfg-diet32, which set the arch.
#
# Target       $host, default $build with "-gnu" replaced by "-diet"
#
# Toolchain    CC=diet-gcc, the wrapper that adds dietlibc's include and
#              library paths
#
#              PKG_CONFIG=<host>-pkg-config
#
#              LIBS gets -liconv -lpthread appended
#
# Layout       prefix /opt/diet
#              libdir /opt/diet/lib-<arch>
#              bindir /opt/diet/bin-<arch>
#
# Options      --with-neon=/opt/diet
#              --with-libiconv-prefix=/opt/diet
#              --with-libintl-prefix=/opt/diet
#
#              --disable-nls
#              --without-included-gettext
#
#              --with-ssl=openssl
#              --without-libproxy
#
# Build dir    build/<host>
#
# Quirks
#   - Uses ${var/-gnu/-diet}: bash only.
#
#   - The options are for the packages this was written for (neon,
#     gettext, libproxy): configure warns about the ones a package does not
#     know, and carries on.
#
#   - CC is always diet-gcc here, whatever cfg-diet32 chose.
#
#   - libdir and bindir are not passed on (see cfg).
#
cfg-diet() {
 (: ${build=$(${CC:-gcc} -dumpmachine)}
  : ${host=${build/-gnu/-diet}}
  : ${builddir=build/$host}
  : ${prefix=/opt/diet}
  
  libdir=/opt/diet/lib-${host%%-*} \
  bindir=/opt/diet/bin-${host%%-*} \
  CC="diet-gcc" \
  PKG_CONFIG="$host-pkg-config" \
  LIBS="${LIBS:+$LIBS }-liconv -lpthread" \
  cfg \
    --with-{neon,lib{iconv,intl}-prefix}=/opt/diet \
    --disable-nls \
    --with-ssl=openssl \
    --without-included-gettext \
    --without-libproxy \
    "$@")
}

# cfg-diet64 [CONFIGURE-ARGS...]
#   cfg-diet for x86_64.
#
# Target       x86_64-linux-diet
#
# Libraries    PKG_CONFIG_PATH is /opt/diet/lib-x86_64/pkgconfig
#              then /usr/lib/diet/lib-x86_64/pkgconfig
#
# Layout       prefix /opt/diet (exported)
#
# Build dir    build/x86_64-linux-diet
#
cfg-diet64 () 
{ 
    ( build=$(gcc -dumpmachine | sed 's|-pc-|-|g');
    host=${build%%-*}-linux-diet;
    host=x86_64-${host#*-};
    export prefix=/opt/diet;
    builddir=build/$host PKG_CONFIG_PATH=/opt/diet/lib-x86_64/pkgconfig:/usr/lib/diet/lib-x86_64/pkgconfig CC="diet-gcc" cfg-diet "$@" )
}

# cfg-diet32 [CONFIGURE-ARGS...]
#   cfg-diet for 32-bit x86.
#
# Target       i686-linux-diet
#
# Toolchain    diet32-clang when installed
#
#              else diet32-gcc
#
#              else gcc with CFLAGS=-m32 and launcher=/opt/diet/bin-i386/diet
#
# Libraries    PKG_CONFIG_PATH is /opt/diet/lib-i386/pkgconfig
#              then /usr/lib/diet/lib-i386/pkgconfig
#
# Layout       prefix /opt/diet (exported)
#
# Build dir    build/i686-linux-diet
#
# Quirks
#   - cfg-diet then sets CC=diet-gcc for configure: the compiler chosen
#     here is not used, and nothing reads $launcher.
#
#   - CFLAGS=-m32 replaces the caller's CFLAGS instead of extending them.
#
cfg-diet32 () 
{ 
    ( build=$(gcc -dumpmachine | sed 's|-pc-|-|g');
    host=${build%%-*}-linux-diet;
    host=i686-${host#*-};
    if type diet32-clang 2> /dev/null > /dev/null; then
        CC="diet32-clang";
        export CC;
    else
        if type diet32-gcc 2> /dev/null > /dev/null; then
            CC="diet32-gcc";
            export CC;
        else
            CC="gcc";
            launcher="/opt/diet/bin-i386/diet";
            CFLAGS="-m32";
            export CC launcher CFLAGS;
        fi;
    fi;
    export prefix=/opt/diet
    builddir=build/$host PKG_CONFIG_PATH=/opt/diet/lib-i386/pkgconfig:/usr/lib/diet/lib-i386/pkgconfig cfg-diet "$@" )
}

# cfg-mingw [CONFIGURE-ARGS...]
#   Cross build for Windows with MinGW-w64, from Linux.
#
# Target       $host, default <build arch>-w64-mingw32
#              (set host=i686-w64-mingw32 for 32-bit)
#
# Toolchain    <host>-gcc must be in PATH: configure finds it from --host
#
# Sysroot      /usr/$host/sys-root/mingw as prefix (the Fedora/RPM layout)
#
# Build dir    build/$host
#
# Quirks
#   - Unlike cfg-cmake.sh's cfg-mingw there is no 32/64 wrapper and no
#     PKG_CONFIG_PATH: set both yourself.
#
#   - bindir and libdir are set but not passed on (see cfg).
#
cfg-mingw() {
 (: ${build=$(gcc -dumpmachine)}
  : ${host=${build%%-*}-w64-mingw32}
  : ${prefix=/usr/$host/sys-root/mingw}
  : ${builddir=build/$host}
  
  bindir=$prefix/bin \
  libdir=$prefix/lib \
  cfg \
    "$@")
}

# cfg-musl [CONFIGURE-ARGS...]
#   Build against musl libc through the musl-gcc wrapper.
#
# Target       $host, default $build with "-gnu" replaced by "-musl"
#
# Toolchain    CC=musl-gcc, AR=ar, RANLIB=ranlib
#
#              PKG_CONFIG=musl-pkg-config
#
# Layout       prefix /usr/lib/musl (Debian's musl-dev)
#              includedir $prefix/include
#              libdir $prefix/lib
#              bindir $prefix/bin
#
# Options      --with-neon=/opt/diet
#              --with-libiconv-prefix=/opt/diet
#              --with-libintl-prefix=/opt/diet
#
#              --disable-nls
#              --without-included-gettext
#
#              --with-ssl=openssl
#              --without-libproxy
#
# Build dir    build/$host
#
# Quirks
#   - The options are copied from cfg-diet: the iconv, intl and neon
#     prefixes point into the dietlibc tree, not musl's.
#
#   - The line that should drop "-pc-" from host does nothing: host is
#     already set when it runs.
#
#   - Uses ${var/-gnu/-musl}: bash only.
#
#   - includedir, libdir and bindir are not passed on (see cfg).
#
cfg-musl() {
 (: ${build=$(${CC:-gcc} -dumpmachine)}
  : ${host=${build/-gnu/-musl}}
  : ${host=${host/-pc-/-}}
  : ${builddir=build/$host}
  : ${prefix=/usr/lib/musl}
  : ${includedir=$prefix/include}
  : ${libdir=$prefix/lib}
  : ${bindir=$prefix/bin}
  
  CC=musl-gcc \
  AR=ar \
  RANLIB=ranlib \
  PKG_CONFIG=musl-pkg-config \
  cfg \
    --with-{neon,lib{iconv,intl}-prefix}=/opt/diet \
    --disable-nls \
    --with-ssl=openssl \
    --without-included-gettext \
    --without-libproxy \
    "$@")
}

# cfg-tcc [CONFIGURE-ARGS...]
#   Build with the Tiny C Compiler.
#
# Target       $host, default $build with "-gnu" replaced by "-tcc"
#
# Toolchain    $TCC, default tcc, as CC
#
#              $build is parsed out of the "tcc -vv" library path
#              (tcc must report one)
#
# Layout       prefix /usr
#              includedir /usr/lib/<build>/tcc/include
#              libdir /usr/lib/<build>/tcc/
#              bindir /usr/bin
#
# Build dir    build/$host
#
# Quirks
#   - Uses ${var/-gnu/-tcc}: bash only.
#
#   - includedir, libdir and bindir are not passed on (see cfg).
#
cfg-tcc() {
 (: ${build=$(tcc  -vv | sed 's,^[^ \t].*/lib/\([^/]*\)/.*,\1,p' -n)}
  : ${host=${build/-gnu/-tcc}}
  : ${builddir=build/$host}
  : ${prefix=/usr}
  includedir=/usr/lib/$build/tcc/include \
  libdir=/usr/lib/$build/tcc/ \
  bindir=/usr/bin \
  CC=${TCC:-tcc} \
  cfg \
    "$@")
}

# cfg-rpi4 [CONFIGURE-ARGS...]
#   Intended as a Raspberry Pi 4 cross build; as written it is native.
#
# Target       none set: host defaults to build
#
# Layout       prefix /usr/local
#
# Build dir    build/rpi4
#
# Quirks
#   - TOOLCHAIN (/opt/cmake-toolchains/rpi4.toolchain.cmake) is a cmake
#     file and ignored by configure, and no --host is given: this
#     configures for the machine it runs on. Pass host=<triple> and a
#     matching CC to cross compile, or use cfg-cmake.sh's cfg-rpi4.
#
cfg-rpi4() {
  (: ${TOOLCHAIN=/opt/cmake-toolchains/rpi4.toolchain.cmake}
 : ${builddir=build/rpi4}
 : ${prefix=/usr/local}
 cfg "$@");
}

# cfg-aarch64 [CONFIGURE-ARGS...]
#   Cross build for 64-bit ARM Linux from an x86_64 host.
#
# Target       aarch64-<build os>, e.g. aarch64-linux-gnu
#              ("-pc-" removed from the build triple)
#
# Toolchain    <host>-gcc must be in PATH: configure finds it from --host
#
# Sysroot      prefix /usr/aarch64-linux-gnu/sysroot/usr
#
# pkg-config   $(which <host>-pkg-config)
#
#              empty when it is not installed, which also masks a
#              PKG_CONFIG from the caller
#
# Build dir    build/<host>
#
# Quirks
#   - TOOLCHAIN (a cmake toolchain file) is exported, and ignored by
#     configure.
#
cfg-aarch64() {
  (
    : ${build=$(cc -dumpmachine | sed 's|-pc-|-|g')}
    : ${host=aarch64-${build#*-}}
    : ${builddir=build/$host}

    : ${prefix=/usr/aarch64-linux-gnu/sysroot/usr}

    : ${TOOLCHAIN=/opt/cmake-toolchains/aarch64-linux-gnu.toolchain.cmake}
    export prefix TOOLCHAIN

    PKG_CONFIG=$(which ${host}-pkg-config) \
      cfg "$@"
  )
}


# cfg-linux32 [CONFIGURE-ARGS...]
#   32-bit x86 Linux build on a 64-bit Linux host.
#
# Target       i686-linux-gnu, runs on the host kernel
#
# Toolchain    i686-linux-gnu-gcc, else i686-pc-linux-gnu-gcc
#
#              else plain gcc with -m32 appended to CFLAGS
#              (only CFLAGS: pass CXXFLAGS and LDFLAGS yourself)
#
# Libraries    PKG_CONFIG_PATH forced to /usr/lib/i386-linux-gnu/pkgconfig
#              (Debian multiarch)
#
#              needs the i386 -dev packages and a 32-bit libc
#              (gcc-multilib / libc6-dev-i386)
#
# Build dir    build/i686-linux-gnu
#
# Quirks
#   - Ported from cfg-cmake.sh. configure sees build != host and so runs
#     in cross mode: it does not try to run the test programs.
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
  cfg "$@")
}

# cfg-mingw32 [CONFIGURE-ARGS...]
#   cfg-mingw for 32-bit Windows.
#
# Target       i686-w64-mingw32
#
# Build dir    build/i686-w64-mingw32
#
cfg-mingw32() {
  host=i686-w64-mingw32 cfg-mingw "$@"
}

# cfg-mingw64 [CONFIGURE-ARGS...]
#   cfg-mingw for 64-bit Windows.
#
# Target       x86_64-w64-mingw32
#
# Build dir    build/x86_64-w64-mingw32
#
cfg-mingw64() {
  host=x86_64-w64-mingw32 cfg-mingw "$@"
}

# cfg-musl64 [CONFIGURE-ARGS...]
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
  export host builddir

  cfg-musl "$@")
}

# cfg-musl32 [CONFIGURE-ARGS...]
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
  export host builddir

  CFLAGS="${CFLAGS:+$CFLAGS }-m32" \
  cfg-musl "$@")
}

# cfg-msys [CONFIGURE-ARGS...]
#   Build for the MSYS2 runtime (the Cygwin-derived msys-2.0.dll, POSIX
#   emulation on Windows), cross-compiled from Linux.
#   Normally reached through cfg-msys32 or cfg-msys64.
#
# Target       $host, default <build arch>-pc-msys
#
#              not native Windows: the POSIX flavour, with fork() and a
#              /usr tree
#
# Toolchain    <host>-gcc must be in PATH: configure finds it from --host
#
# Sysroot      /usr/$host/sysroot/usr as prefix
#
#              .../lib/pkgconfig as PKG_CONFIG_PATH
#
# Build dir    build/$host (the "-pc-" is kept, as in cfg-cmake.sh)
#
cfg-msys() {
 (: ${build=$(gcc -dumpmachine)}
  : ${host=${build%%-*}-pc-msys}
  : ${prefix=/usr/$host/sysroot/usr}
  : ${builddir=build/$host}
  : ${PKG_CONFIG_PATH=/usr/${host}/sysroot/usr/lib/pkgconfig}
  export PKG_CONFIG_PATH

  bindir=$prefix/bin \
  libdir=$prefix/lib \
  cfg "$@")
}

# cfg-msys32 [CONFIGURE-ARGS...]
#   cfg-msys for 32-bit MSYS2.
#
# Target       i686-pc-msys
#
# Build dir    build/i686-pc-msys
#
cfg-msys32() {
  host=i686-pc-msys cfg-msys "$@"
}

# cfg-msys64 [CONFIGURE-ARGS...]
#   cfg-msys for 64-bit MSYS2.
#
# Target       x86_64-pc-msys
#
# Build dir    build/x86_64-pc-msys
#
cfg-msys64() {
  host=x86_64-pc-msys cfg-msys "$@"
}

# cfg-termux [CONFIGURE-ARGS...]
#   Cross build whose install prefix is Termux's, for Android phones.
#
# Target       arm-linux-androideabi
#
#              installs into /data/data/com.termux/files/usr: the result
#              runs from a Termux session, not from adb shell's /system
#
# Toolchain    arm-linux-androideabi-gcc must be in PATH: configure finds it
#              from --host
#
# Libraries    PKG_CONFIG_PATH is the Termux prefix's lib/pkgconfig
#
# Build dir    build/termux
#
cfg-termux() {
 (build=$(cc -dumpmachine)
  host=arm-linux-androideabi
  : ${builddir=build/termux}
  : ${prefix=/data/data/com.termux/files/usr}

  PKG_CONFIG_PATH=$prefix/lib/pkgconfig \
  cfg "$@")
}

# cfg-emscripten [CONFIGURE-ARGS...]
#   Build to WebAssembly with Emscripten, to run in a browser or node.
#
# Target       wasm32-unknown-emscripten
#
#              no real processes (no fork/exec), a virtual filesystem
#
# Toolchain    emconfigure runs configure: it sets CC=emcc, CXX=em++,
#              AR=emar and RANLIB=emranlib for it
#
# Flags        compile: -sUSE_PTHREADS=0 -DEMSCRIPTEN=1
#
#              link: -sWASM=1 -sLLD_REPORT_UNDEFINED
#
# Options      --disable-shared
#
# Output       see cfg-cmake.sh's cfg-emscripten for the .html page,
#              -sINVOKE_RUN=0 and callMain: not set up here
#
# Build dir    build/emscripten
#
# Quirks
#   - Not tested here.
#
cfg-emscripten() {
 (: ${builddir=build/emscripten}
  : ${build=$(gcc -dumpmachine)}
  host=wasm32-unknown-emscripten

  CONFIGURE_SHELL=emconfigure \
  LDFLAGS="${LDFLAGS:+$LDFLAGS }-sWASM=1 -sLLD_REPORT_UNDEFINED" \
  CFLAGS="${CFLAGS:+$CFLAGS }-sUSE_PTHREADS=0 -DEMSCRIPTEN=1" \
  CXXFLAGS="${CXXFLAGS:+$CXXFLAGS }-sUSE_PTHREADS=0 -DEMSCRIPTEN=1" \
  cfg \
    --disable-shared \
    "$@")
}

# cfg-wasm [CONFIGURE-ARGS...]
#   Bare wasm32 build with plain clang: no libc, no OS, no sysroot.
#
# Target       wasm32
#
# Toolchain    clang with --target=wasm32 in CFLAGS and LDFLAGS
#
# Options      --disable-shared
#
# Build dir    build/wasm32-clang
#
# Quirks
#   - Without a libc, configure's first check ("does the C compiler
#     produce executables") will most likely fail: add a sysroot in the
#     arguments, or use cfg-wasi.
#
cfg-wasm() {
 (: ${builddir=build/wasm32-clang}
  : ${build=$(gcc -dumpmachine)}
  host=wasm32

  CC="clang" CXX="clang++" \
  CFLAGS="${CFLAGS:+$CFLAGS }--target=wasm32" \
  CXXFLAGS="${CXXFLAGS:+$CXXFLAGS }--target=wasm32" \
  LDFLAGS="${LDFLAGS:+$LDFLAGS }--target=wasm32" \
  cfg \
    --disable-shared \
    "$@")
}

# cfg-wasi [CONFIGURE-ARGS...]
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
#              clang from its bin/ with --sysroot=share/wasi-sysroot
#
#              AR=llvm-ar and RANLIB=llvm-ranlib of the same directory
#
# Options      --disable-shared
#              --enable-all-builtins
#
# Build dir    build/wasi
#
# Quirks
#   - Not tested here.
#
#   - configure cannot run its test programs, so it works in cross mode
#     (--build differs from --host).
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
  : ${build=$(gcc -dumpmachine)}
  host=wasm32-wasi

  CC="${WASI_SDK_PREFIX}/bin/clang --sysroot=${WASI_SDK_PREFIX}/share/wasi-sysroot" \
  AR="${WASI_SDK_PREFIX}/bin/llvm-ar" \
  RANLIB="${WASI_SDK_PREFIX}/bin/llvm-ranlib" \
  CFLAGS="${CFLAGS:+$CFLAGS }-D_WASI_EMULATED_SIGNAL" \
  cfg \
    --disable-shared \
    --enable-all-builtins \
    "$@")
}

# cfg-wasi-web [CONFIGURE-ARGS...]
#   cfg-wasi for the browser: only the build dir differs.
#
# Build dir    build/wasi-tty (a caller's $builddir wins)
#
# Quirks
#   - The WASI_TTY and BUILTIN_FETCH switches of cfg-cmake.sh's
#     cfg-wasi-web have no configure option: this is cfg-wasi in another
#     directory until they get one.
#
cfg-wasi-web() {
  builddir=${builddir:-build/wasi-tty} cfg-wasi "$@"
}

# cfg-cosmo [CONFIGURE-ARGS...]
#   Build one Actually Portable Executable with Cosmopolitan (cosmocc): a
#   single file that runs on Linux, macOS, Windows, FreeBSD, NetBSD and
#   OpenBSD, on x86_64 and aarch64.
#
# Target       x86_64-unknown-cosmo
#
#              static only
#
# Toolchain    $cosmo, default /opt/cosmopolitan/cosmocc, first in PATH
#
#              CC, CXX, AR are x86_64-unknown-cosmo-{cc,c++,ar}
#
#              -mcosmo appended to CFLAGS and CXXFLAGS
#
# Layout       prefix /opt/cosmopolitan/cosmos
#
# Options      --disable-shared
#
# Build dir    build/cosmopolitan
#
# Quirks
#   - cosmocc runs its helpers (fixupobj) as APE binaries through the
#     kernel. With wine's binfmt_misc "MZ" entry registered after the APE
#     one, wine takes them and never returns: configure hangs at its first
#     link.
#
#     cfg-cosmo runs fixupobj under "timeout 10" first and, on a hang,
#     prints the fix (re-register APE, or switch wine off) and exits 1.
#
#   - Not tested here.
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
  # the APE one, wine gets them and never returns, and configure hangs at its first link
  timeout 10 "$cosmo/bin/fixupobj" </dev/null >/dev/null 2>&1
  if [ $? = 124 ]; then
    echo "cfg-cosmo: $cosmo/bin/fixupobj hangs: wine's binfmt_misc entry takes the APE binaries (both match MZ)." >&2
    echo "  fix, as root (the newest entry wins):  echo -1 >/proc/sys/fs/binfmt_misc/APE;" >&2
    echo "    echo ':APE:M::MZqFpD::/usr/bin/ape:' >/proc/sys/fs/binfmt_misc/register" >&2
    echo "  or switch wine off:  echo -1 >/proc/sys/fs/binfmt_misc/wine" >&2
    exit 1
  fi
  CFLAGS="${CFLAGS:+$CFLAGS }-mcosmo" CXXFLAGS="${CXXFLAGS:+$CXXFLAGS }-mcosmo" \
  cfg \
    --disable-shared \
    "$@")
}
