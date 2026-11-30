#pragma once

#include "ue3/result.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/**
 * LE2's and LE3's talk files (`.tlk`): the strings a game or DLC shows, by string id, in
 * a male and a female section. The format is learned from Legendary Explorer
 * (`ME2ME3TLKBase`, `HuffmanCompression`) and measured over all 735 LE2 and LE3 TLKs
 * (`docs/plans/2026-11-29-tlk-writer.md`). All values are little-endian int32:
 *
 *  - a 28-byte header: magic "Tlk\0", version 3, a minimum version (2, or with high bits
 *    set in vanilla's test files), then the male count, female count, node count and the
 *    stream's length in bytes;
 *  - the male table, then the female table, of `(id, bit offset)`, each strictly
 *    ascending by `tlkOrder(id)`;
 *  - the Huffman tree's nodes, `(left, right)`, node 0 the root. A child >= 0 is a node,
 *    numbered after its parent; a child < 0 is a leaf for character `-1 - child`, so -1
 *    is the terminator. Bit 0 goes left;
 *  - the bit stream, bit i being `(data[i / 8] >> (i % 8)) & 1`. Each string is its
 *    characters' codes, then the terminator's.
 *
 * Vanilla also has placeholder entries: an id with the top bit set and offset -1, only in
 * male sections, read as no text. A female entry exists only for a gendered id, and the
 * game shows the male text where there is none.
 */
namespace ue3 {

struct TlkEntry {
  int32_t id = 0;
  /** UTF-16 code units, without the terminator; none for a placeholder. */
  std::optional<std::u16string> text;

  bool operator==(const TlkEntry &) const = default;
};

/** The key both sections are sorted by: the id without its top bit, LEC's CalculatedID. */
constexpr uint32_t tlkOrder(int32_t id) { return uint32_t(id) & 0x7FFFFFFFu; }

struct TlkFile {
  /** The header's minimum version, kept as read. */
  uint32_t minVersion = 2;
  std::vector<TlkEntry> male, female;

  bool operator==(const TlkFile &) const = default;
};

/**
 * Reads a talk file, decoding each entry from its offset. Refuses anything that isn't the
 * format: a bad header or size, a table out of order or holding an id twice, a female id
 * with no male entry, a misplaced placeholder, a malformed tree, or a string that leaves
 * the stream.
 */
Result<TlkFile> readTlk(std::span<const uint8_t> bytes);

/**
 * The rules a file's tables must keep, as `readTlk` applies them: each section strictly
 * ascending by `tlkOrder`, female ids a subset of male ids, placeholders (a top-bit id
 * with no text) only in the male section, and every other entry with text.
 */
Status checkTlkTables(const TlkFile &file);

/**
 * Writes a talk file. The tree is built from the characters' counts, terminators
 * included, so the same file always gives the same bytes:
 *
 *  - the two lowest-weighted items are joined, the first as the left child; ties go to
 *    the lower order, a leaf's being its character code and a joined node's 65,536 plus
 *    the order it was made in;
 *  - with the terminator the only character, a dummy leaf joins it, since a tree needs a
 *    node 0;
 *  - nodes are numbered breadth-first from the root, left child first.
 *
 * Each entry's string is written once, in table order, male then female.
 */
Result<std::vector<uint8_t>> writeTlk(const TlkFile &file);

/**
 * `utf8` as a talk file's text. Refuses what no vanilla talk file holds: U+0000, which
 * ends a string, a carriage return, and characters outside the Basic Multilingual Plane.
 */
Result<std::u16string> tlkText(std::string_view utf8);

/** A talk file's text as UTF-8. */
std::string tlkTextUtf8(const std::u16string &text);

} // namespace ue3
