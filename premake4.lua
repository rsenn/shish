solution "shish"
    configurations { "Debug", "Release" }

project "shish"
    targetname "shish"
    kind "ConsoleApp"
    language "C"
    files { "lib/**.h", "lib/**.c",
            "src/**.h", "src/**.c" }

    excludes { "src/shformat.c" }

    configuration "Debug"
      targetdir   "bin/debug"
      defines     { "_DEBUG", "ENABLE_TRACE" }
      flags       { "Symbols" }
      links       { "m" }

    configuration "Release"
      targetdir   "bin/release"
      defines     { "NDEBUG" }
      flags       { "OptimizeSize" }
      links       { "m" }
