# Unreal Engine 3 packages: reading and writing .pcc files. Depends on nothing but the
# C++ standard library (and, at run time on Windows, the game's Oodle DLL).
melevel_library(ue3
  SOURCES
    compare.cc
    file.cc
    level.cc
    oodle.cc
    offsets.cc
    package.cc
    package_diff.cc
    package_builder.cc
    package_edit.cc
    package_write.cc
    properties.cc
    property_writer.cc
    reader.cc
    result.cc
    schema.cc
    sha256.cc
    text.cc
    tlk.cc
    values.cc
    writer.cc
    wwise.cc
)
