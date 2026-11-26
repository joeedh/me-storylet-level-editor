#include "ue3/package.h"
#include "ue3/reader.h"
#include "ue3/sha256.h"
#include "ue3/text.h"

#include "test_util.h"

#include <cstring>
#include <string>
#include <vector>

test_init;

using namespace ue3;

static std::vector<uint8_t> bytesOf(std::initializer_list<int> v)
{
  std::vector<uint8_t> out;
  for (int b : v) {
    out.push_back(uint8_t(b));
  }
  return out;
}

static std::string sha(const std::string &s)
{
  return hexBytes(sha256(std::span(reinterpret_cast<const uint8_t *>(s.data()), s.size())));
}

static bool contains(const std::string &s, const char *part)
{
  return s.find(part) != std::string::npos;
}

int main()
{
  // SHA-256 test vectors (FIPS 180-4 examples), and both padding cases.
  test_assert(sha("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  test_assert(sha("abc") ==
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  test_assert(sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  test_assert(sha(std::string(1000, 'a')) ==
              "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");

  // Little-endian reads, and a read past the end keeps the first error.
  {
    auto data = bytesOf({0x01, 0x02, 0x03, 0x04, 0xFF});
    ByteReader r(data);
    test_assert(r.i32() == 0x04030201);
    test_assert(r.u8() == 0xFF);
    test_assert(!r.failed());
    test_assert(r.u32() == 0);
    test_assert(r.failed());
    test_assert(contains(r.status().error().message(), "at 0x00000005"));
    test_assert(r.u8() == 0);
  }

  // Strings: Latin-1, UTF-16 with a surrogate pair, and malformed ones.
  {
    auto latin = bytesOf({4, 0, 0, 0, 'a', 0xE9, 'b', 0});
    ByteReader r(latin);
    FString s = r.fstring();
    test_assert(!r.failed());
    test_assert(s.text == "a\xC3\xA9" "b");
    test_assert(!s.utf16);

    auto wide = bytesOf({-4 & 0xFF, 0xFF, 0xFF, 0xFF, 'N', 0, 0x3D, 0xD8, 0x00, 0xDE, 0, 0});
    ByteReader w(wide);
    FString t = w.fstring();
    test_assert(!w.failed());
    test_assert(t.utf16);
    test_assert(t.text == "N\xF0\x9F\x98\x80");

    auto unterminated = bytesOf({2, 0, 0, 0, 'a', 'b'});
    ByteReader u(unterminated);
    u.fstring();
    test_assert(u.failed());
    test_assert(contains(u.status().error().message(), "terminating null"));

    auto lone = bytesOf({-2 & 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0xDC, 0, 0});
    ByteReader l(lone);
    l.fstring();
    test_assert(l.failed());

    auto huge = bytesOf({0xFF, 0xFF, 0xFF, 0x7F});
    ByteReader h(huge);
    h.fstring();
    test_assert(h.failed());
  }

  // Packages that aren't LE3 packages are refused with a reason.
  {
    auto empty = Package::read({}, nullptr);
    test_assert(!empty.ok());

    auto notUnreal = Package::read(bytesOf({1, 2, 3, 4, 5, 6, 7, 8}), nullptr);
    test_assert(!notUnreal.ok());
    test_assert(contains(notUnreal.error().message(), "not an Unreal package"));

    auto le2 = Package::read(bytesOf({0xC1, 0x83, 0x2A, 0x9E, 0xAC, 0x02, 0xC2, 0x00}), nullptr);
    test_assert(!le2.ok());
    test_assert(contains(le2.error().message(), "not an LE3 package"));

    auto truncated = Package::read(bytesOf({0xC1, 0x83, 0x2A, 0x9E, 0xAD, 0x02, 0xCD, 0x00}),
                                   nullptr);
    test_assert(!truncated.ok());
    test_assert(contains(truncated.error().message(), "the header"));
  }
  return test_end();
}
