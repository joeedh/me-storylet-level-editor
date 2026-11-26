# Unreal Engine 3 packages: reading and writing .pcc files. Depends on nothing but the
# C++ standard library (and, at run time on Windows, the game's Oodle DLL).
melevel_library(ue3
  SOURCES
    file.cc
    oodle.cc
    package.cc
    reader.cc
    result.cc
    sha256.cc
    text.cc
)
