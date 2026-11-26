#include "ue3/package.h"
#include "ue3/reader.h"
#include "ue3/text.h"
#include "ue3/writer.h"

#include "test_util.h"

#include <cstring>
#include <string>
#include <vector>

test_init;

using namespace ue3;

static bool contains(const std::string &s, const char *part)
{
  return s.find(part) != std::string::npos;
}

static FString wide(const char *text) { return {text, true}; }

/**
 * A minimal cooked, uncompressed LE3 package, laid out by hand: two names, one import, one
 * export holding 4 bytes. `gap` puts zero bytes between the tables and the data, and
 * `tail` appends bytes after it.
 */
static std::vector<uint8_t> handMadePackage(size_t gap, size_t tail)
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

int main()
{
  // Little-endian writes, and patching.
  {
    ByteWriter w;
    w.u8(0xFF);
    w.u16(0x0102);
    w.i32(-2);
    w.u64(0x0807060504030201);
    w.patchI32(3, 0x0A0B0C0D);
    std::vector<uint8_t> want = {0xFF, 0x02, 0x01, 0x0D, 0x0C, 0x0B, 0x0A,
                                 1,    2,    3,    4,    5,    6,    7,    8};
    test_assert(w.data() == want);
  }

  // Strings write back as ByteReader reads them: Latin-1, UTF-16 with a surrogate pair,
  // and the empty string in each encoding.
  {
    for (const FString &s : {FString{"a\xC3\xA9" "b", false}, FString{"N\xF0\x9F\x98\x80", true},
                             FString{"", false}, FString{"", true}}) {
      ByteWriter w;
      test_assert(w.fstring(s));
      ByteReader r(w.data());
      test_assert(r.fstring() == s);
      test_assert(!r.failed() && r.pos() == w.pos());
    }
    ByteWriter w;
    w.fstring({"ab", false});
    std::vector<uint8_t> latin = {3, 0, 0, 0, 'a', 'b', 0};
    test_assert(w.data() == latin);
  }

  // Text that can't be stored is refused, and nothing is written.
  {
    ByteWriter w;
    test_assert(!w.fstring({"\xE2\x82\xAC", false})); // the euro sign isn't Latin-1
    test_assert(!w.fstring({"\xC0\x80", true}));      // an overlong null
    test_assert(!w.fstring({"\xED\xA0\x80", true}));  // an encoded surrogate
    test_assert(!w.fstring({"\xE2\x82", true}));      // cut short
    test_assert(w.pos() == 0);
  }

  // A hand-made package reads, and writes back byte for byte.
  {
    std::vector<uint8_t> file = handMadePackage(0, 0);
    auto p = Package::read(file, nullptr);
    test_assert(p.ok());
    test_assert(p.value().names[1].text == "Thing\xC3\xA9");
    test_assert(p.value().trailingBytes() == 0);
    auto out = p.value().writeUncompressed();
    test_assert(out.ok());
    test_assert(out.value() == file);
  }

  // Bytes after the last export's data are dropped, and counted.
  {
    std::vector<uint8_t> file = handMadePackage(0, 12);
    auto p = Package::read(file, nullptr);
    test_assert(p.ok());
    test_assert(p.value().trailingBytes() == 12);
    auto out = p.value().writeUncompressed();
    test_assert(out.ok());
    file.resize(file.size() - 12);
    test_assert(out.value() == file);
  }

  // Data that would move is refused, since offsets inside it aren't fixed yet.
  {
    auto p = Package::read(handMadePackage(4, 0), nullptr);
    test_assert(p.ok());
    auto out = p.value().writeUncompressed();
    test_assert(!out.ok());
    test_assert(contains(out.error().message(), "would move"));
    test_assert(contains(out.error().message(), "export 1"));
  }
  return test_end();
}
