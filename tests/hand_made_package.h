#pragma once

// A hand-made LE3 package for tests that need one without the game.

#include "ue3/package.h"
#include "ue3/writer.h"

#include <cstring>
#include <vector>

namespace test_package {

using namespace ue3;

inline ue3::FString wide(const char *text) { return {text, true}; }

/**
 * A minimal cooked, uncompressed LE3 package, laid out by hand: two names, one import, one
 * export holding 4 bytes. `gap` puts zero bytes between the tables and the data, and
 * `tail` appends bytes after it.
 */
inline std::vector<uint8_t> handMadePackage(size_t gap, size_t tail)
{
  ByteWriter w;
  auto header = [](ByteWriter &h, int32_t headerSize, int32_t names, int32_t imports,
                   int32_t exports, int32_t deps, int32_t dataStart) {
    h.u32(kPackageTag);
    h.u16(kLe3FileVersion);
    h.u16(kLe3LicenseeVersion);
    h.i32(headerSize);
    h.fstring(wide("None"));
    h.u32(PackageFlags::Cooked | 0x00000001);
    h.i32(0);                          // package type
    h.i32(2), h.i32(names);            // names
    h.i32(1), h.i32(exports);          // exports
    h.i32(1), h.i32(imports);          // imports
    h.i32(deps);                       // dependency table
    h.i32(dataStart);                  // import/export GUIDs
    h.i32(0), h.i32(0), h.i32(0);      // GUID counts, thumbnail table
    for (int i = 0; i < 16; i++) {
      h.u8(uint8_t(i));                // package GUID
    }
    h.i32(1), h.i32(1), h.i32(2), h.i32(0); // one generation
    h.i32(6383), h.i32(196715), h.i32(372637696), h.i32(145358848);
    h.u32(CompressionType::None), h.i32(0); // no chunks
    h.u32(0x12345678);                 // package source
    h.i32(0);                          // additional packages
  };
  header(w, 0, 0, 0, 0, 0, 0);
  int32_t names = int32_t(w.pos());
  w.fstring(wide("None"));
  w.fstring(wide("Thing\xC3\xA9"));
  int32_t imports = int32_t(w.pos());
  w.i32(0), w.i32(0), w.i32(0), w.i32(0), w.i32(0), w.i32(1), w.i32(0);
  int32_t exports = int32_t(w.pos());
  int32_t dataStart = 0; // patched below
  w.i32(-1), w.i32(0), w.i32(0), w.i32(1), w.i32(0), w.i32(0);
  w.u64(0x0007000400000000);
  w.i32(4);
  size_t offsetAt = w.pos();
  w.i32(0);
  w.u32(1), w.i32(0);
  for (int i = 0; i < 16; i++) {
    w.u8(0);
  }
  w.u32(0);
  int32_t deps = int32_t(w.pos());
  w.i32(0);
  dataStart = int32_t(w.pos());
  for (size_t i = 0; i < gap; i++) {
    w.u8(0);
  }
  w.patchI32(offsetAt, int32_t(w.pos()));
  w.u8(1), w.u8(2), w.u8(3), w.u8(4);
  for (size_t i = 0; i < tail; i++) {
    w.u8(0xAA);
  }
  ByteWriter h;
  header(h, dataStart, names, imports, exports, deps, dataStart);
  std::vector<uint8_t> out = std::move(w).take();
  std::memcpy(out.data(), h.data().data(), h.pos());
  return out;
}

} // namespace test_package
