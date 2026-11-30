// The TLK reader and writer, with no game files: a file assembled by hand from the format,
// round trips, the edge cases of the tree, and one change per refusal.

#include "ue3/tlk.h"
#include "ue3/writer.h"

#include "test_util.h"

#include <string>
#include <vector>

test_init;

using namespace ue3;

namespace {

/** A file assembled from the format: one male entry, id 7, "aa". The tree's one node has
 *  'a' on the left (bit 0) and the terminator on the right (bit 1), so the stream is the
 *  bits 0, 0, 1, least significant first: the byte 0x04. */
std::vector<uint8_t> byHand(int32_t offset = 0, uint8_t data = 0x04, int32_t right = -1)
{
  ByteWriter w;
  for (int32_t v : {0x006B6C54, 3, 2, 1, 0, 1, 1, 7, offset, -1 - int32_t('a'), right}) {
    w.i32(v);
  }
  w.u8(data);
  return std::move(w).take();
}

TlkFile sample()
{
  TlkFile f;
  f.male = {{1, u"a"},
            {int32_t(0x80000003u), std::nullopt}, // a placeholder, in its CalculatedID place
            {5, u"Hello, Shepard.\nTab\there, \u00e9 and \u00a0!"},
            {9, u""}};
  f.female = {{5, u"Hello, Commander."}};
  return f;
}

void testByHand()
{
  auto f = readTlk(byHand());
  test_assert(f.ok());
  if (f.ok()) {
    test_assert(f.value().male.size() == 1 && f.value().male[0].id == 7 &&
                f.value().male[0].text == u"aa" && f.value().female.empty() &&
                f.value().minVersion == 2);
  }
  test_assert(!readTlk(byHand(9)).ok());          // an offset outside the stream
  test_assert(!readTlk(byHand(0, 0x00)).ok());    // no terminator before the end
  test_assert(!readTlk(byHand(0, 0x04, 0)).ok()); // the root as its own child
  test_assert(!readTlk(byHand(0, 0x04, -1 - int32_t('a'))).ok()); // a leaf twice
  test_assert(!readTlk(byHand(0, 0x04, -0x10001)).ok());          // below any character
  std::vector<uint8_t> b = byHand();
  b.push_back(0);
  test_assert(!readTlk(b).ok()); // trailing bytes
  b = byHand();
  b[4] = 2;
  test_assert(!readTlk(b).ok()); // version 2
  b = byHand();
  b[0] = 0;
  test_assert(!readTlk(b).ok()); // the magic
  b = byHand(-1);
  test_assert(!readTlk(b).ok()); // no offset, but a real id
}

void testRoundTrip()
{
  TlkFile f = sample();
  auto bytes = writeTlk(f);
  test_assert(bytes.ok());
  if (!bytes.ok()) {
    return;
  }
  auto back = readTlk(bytes.value());
  test_assert(back.ok() && back.value() == f);
  // The same input always gives the same bytes.
  auto again = writeTlk(f);
  test_assert(again.ok() && again.value() == bytes.value());
  // The minimum version is kept, as on vanilla's test files.
  f.minVersion = 0x80000002u;
  auto flagged = writeTlk(f);
  test_assert(flagged.ok());
  if (flagged.ok()) {
    auto read = readTlk(flagged.value());
    test_assert(read.ok() && read.value().minVersion == 0x80000002u);
  }
}

void testTreeEdges()
{
  // Only empty strings: the terminator needs a dummy leaf beside it, for a node 0.
  TlkFile empty;
  empty.male = {{1, u""}, {2, u""}};
  auto bytes = writeTlk(empty);
  test_assert(bytes.ok());
  if (bytes.ok()) {
    test_assert(bytes.value()[20] == 1); // one node
    auto back = readTlk(bytes.value());
    test_assert(back.ok() && back.value() == empty);
  }
  // No entries at all, or only placeholders: no tree.
  for (TlkFile f : {TlkFile{}, TlkFile{2, {{int32_t(0x80000001u), std::nullopt}}, {}}}) {
    auto b = writeTlk(f);
    test_assert(b.ok());
    if (b.ok()) {
      test_assert(b.value()[20] == 0);
      auto back = readTlk(b.value());
      test_assert(back.ok() && back.value() == f);
    }
  }
  // Every character of a long, uneven alphabet survives.
  TlkFile wide;
  std::u16string all;
  for (char16_t c = 1; c < 600; c++) {
    if (c != u'\r' && !(c >= 0xD800 && c <= 0xDFFF)) {
      all.append(size_t(1 + c % 7), c);
    }
  }
  wide.male = {{3, all}, {4, u"\uffff"}};
  auto w = writeTlk(wide);
  test_assert(w.ok());
  if (w.ok()) {
    auto back = readTlk(w.value());
    test_assert(back.ok() && back.value() == wide);
  }
}

void testTableRules()
{
  auto refused = [](TlkFile f) { return !checkTlkTables(f).ok() && !writeTlk(f).ok(); };
  TlkFile f = sample();
  std::swap(f.male[0], f.male[2]);
  test_assert(refused(f)); // out of order
  f = sample();
  f.male[2].id = 1;
  test_assert(refused(f)); // an id twice
  f = sample();
  f.female[0].id = 6;
  test_assert(refused(f)); // a female id with no male entry
  f = sample();
  f.female.insert(f.female.begin(), TlkEntry{int32_t(0x80000003u), std::nullopt});
  test_assert(refused(f)); // a placeholder in the female section
  f = sample();
  f.male[0].text.reset();
  test_assert(refused(f)); // a real id with no text
  f = sample();
  f.male[1].text = u"x";
  test_assert(refused(f)); // a placeholder with text
  f = sample();
  f.male[0].text = std::u16string(1, u'\0');
  test_assert(!writeTlk(f).ok()); // U+0000 inside a string
  test_assert(checkTlkTables(sample()).ok());
}

void testText()
{
  auto t = tlkText("Caf\xc3\xa9\xc2\xa0!\n\tok");
  test_assert(t.ok() && t.value() == u"Caf\u00e9\u00a0!\n\tok");
  if (t.ok()) {
    test_assert(tlkTextUtf8(t.value()) == "Caf\xc3\xa9\xc2\xa0!\n\tok");
  }
  test_assert(!tlkText(std::string("a\0b", 3)).ok());
  test_assert(!tlkText("line\r\n").ok());
  test_assert(!tlkText("\xf0\x9f\x98\x80").ok()); // outside the BMP
  test_assert(!tlkText("\xc3").ok());             // not UTF-8
  test_assert(tlkText("").ok() && tlkText("").value().empty());
}

} // namespace

int main()
{
  testByHand();
  testRoundTrip();
  testTreeEdges();
  testTableRules();
  testText();
  return test_end();
}
