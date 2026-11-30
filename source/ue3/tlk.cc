#include "ue3/tlk.h"

#include "ue3/reader.h"
#include "ue3/text.h"
#include "ue3/writer.h"

#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <memory>

namespace ue3 {

namespace {

constexpr int32_t kMagic = 0x006B6C54; // "Tlk\0"
constexpr int32_t kVersion = 3;
constexpr size_t kHeaderSize = 28;
/** The lowest leaf value: character 0xFFFF. */
constexpr int32_t kLowestLeaf = -0x10000;

bool isPlaceholder(int32_t id) { return id < 0; }

/** The tree's nodes, checked as `readTlk` documents: each node but the root reached once,
 *  from a lower-numbered node, and each character a leaf at most once. */
Status checkTree(const std::vector<std::array<int32_t, 2>> &nodes)
{
  std::vector<int> reached(nodes.size());
  std::vector<bool> leaves(0x10000);
  for (size_t i = 0; i < nodes.size(); i++) {
    for (int32_t child : nodes[i]) {
      if (child >= 0) {
        if (size_t(child) >= nodes.size() || size_t(child) <= i) {
          return Error("TLK node " + std::to_string(i) + " has child " +
                       std::to_string(child) + ", not a later node");
        }
        if (reached[size_t(child)]++) {
          return Error("TLK node " + std::to_string(child) + " is reached twice");
        }
      }
      else {
        if (child < kLowestLeaf) {
          return Error("TLK node " + std::to_string(i) + " has leaf " +
                       std::to_string(child) + ", below any character");
        }
        size_t c = size_t(-1 - child);
        if (leaves[c]) {
          return Error("TLK character " + std::to_string(c) + " is a leaf twice");
        }
        leaves[c] = true;
      }
    }
  }
  for (size_t i = 1; i < nodes.size(); i++) {
    if (!reached[i]) {
      return Error("TLK node " + std::to_string(i) + " is never reached");
    }
  }
  return Status();
}

Result<std::u16string> decode(const std::vector<std::array<int32_t, 2>> &nodes,
                              std::span<const uint8_t> data, int32_t offset)
{
  size_t bits = data.size() * 8;
  if (offset < 0 || size_t(offset) >= bits) {
    return Error("an offset outside the TLK's stream");
  }
  if (nodes.empty()) {
    return Error("a TLK string with no tree to decode it");
  }
  std::u16string out;
  size_t at = size_t(offset);
  for (;;) {
    int32_t node = 0;
    while (node >= 0) {
      if (at >= bits) {
        return Error("a TLK string runs past the stream's end");
      }
      bool bit = (data[at / 8] >> (at % 8)) & 1;
      at++;
      node = nodes[size_t(node)][bit ? 1 : 0];
    }
    char16_t c = char16_t(-1 - node);
    if (c == 0) {
      return out;
    }
    out.push_back(c);
  }
}

/** A Huffman tree item: a leaf for a character, or a node joining two items. */
struct Item {
  uint64_t weight = 0, order = 0;
  int32_t character = -1;
  std::unique_ptr<Item> left, right;
};

} // namespace

Status checkTlkTables(const TlkFile &file)
{
  auto section = [](const std::vector<TlkEntry> &entries, bool male) -> Status {
    for (size_t i = 0; i < entries.size(); i++) {
      const TlkEntry &e = entries[i];
      std::string what = std::string(male ? "male" : "female") + " TLK entry " +
                         std::to_string(e.id);
      if (i > 0 && tlkOrder(entries[i - 1].id) >= tlkOrder(e.id)) {
        return Error(what + " is out of order, or given twice");
      }
      if (isPlaceholder(e.id) != !e.text) {
        return Error(what + (e.text ? " has text, but a placeholder's id"
                                    : " has no text, but isn't a placeholder"));
      }
      if (!male && isPlaceholder(e.id)) {
        return Error(what + " is a placeholder in the female section");
      }
    }
    return Status();
  };
  UE3_TRY(section(file.male, true));
  UE3_TRY(section(file.female, false));
  size_t m = 0;
  for (const TlkEntry &f : file.female) {
    while (m < file.male.size() && tlkOrder(file.male[m].id) < tlkOrder(f.id)) {
      m++;
    }
    if (m == file.male.size() || file.male[m].id != f.id) {
      return Error("female TLK entry " + std::to_string(f.id) + " has no male entry");
    }
  }
  return Status();
}

Result<TlkFile> readTlk(std::span<const uint8_t> bytes)
{
  ByteReader r(bytes);
  int32_t magic = r.i32(), version = r.i32();
  uint32_t minVersion = r.u32();
  int32_t male = r.i32(), female = r.i32(), nodeCount = r.i32(), length = r.i32();
  UE3_TRY(r.status());
  if (magic != kMagic || version != kVersion) {
    return Error("not a TLK file of version 3");
  }
  if (male < 0 || female < 0 || nodeCount < 0 || length < 0 ||
      kHeaderSize + 8 * (uint64_t(male) + uint64_t(female) + uint64_t(nodeCount)) +
              uint64_t(length) !=
          bytes.size()) {
    return Error("the TLK's counts don't add up to its size");
  }
  struct Ref {
    int32_t id, offset;
  };
  auto table = [&](int32_t count) {
    std::vector<Ref> refs(static_cast<size_t>(count));
    for (Ref &ref : refs) {
      ref.id = r.i32();
      ref.offset = r.i32();
    }
    return refs;
  };
  std::vector<Ref> maleRefs = table(male), femaleRefs = table(female);
  std::vector<std::array<int32_t, 2>> nodes(static_cast<size_t>(nodeCount));
  for (auto &n : nodes) {
    n[0] = r.i32();
    n[1] = r.i32();
  }
  std::span<const uint8_t> data = r.bytes(size_t(length));
  UE3_TRY(r.status());
  UE3_TRY(checkTree(nodes));

  TlkFile out;
  out.minVersion = minVersion;
  const std::array<std::pair<const std::vector<Ref> *, std::vector<TlkEntry> *>, 2> sections = {
      {{&maleRefs, &out.male}, {&femaleRefs, &out.female}}};
  for (auto [refs, entries] : sections) {
    for (const Ref &ref : *refs) {
      TlkEntry e;
      e.id = ref.id;
      if (ref.offset == -1 && isPlaceholder(ref.id)) {
        entries->push_back(std::move(e));
        continue;
      }
      if (ref.offset == -1 || isPlaceholder(ref.id)) {
        return Error("TLK entry " + std::to_string(ref.id) +
                     (ref.offset == -1 ? " has no offset, but isn't a placeholder"
                                       : " is a placeholder with an offset"));
      }
      auto text = decode(nodes, data, ref.offset);
      if (!text.ok()) {
        return Error(text.error().message()).within("TLK entry " + std::to_string(ref.id));
      }
      e.text = std::move(text).value();
      entries->push_back(std::move(e));
    }
  }
  UE3_TRY(checkTlkTables(out));
  return out;
}

Result<std::vector<uint8_t>> writeTlk(const TlkFile &file)
{
  UE3_TRY(checkTlkTables(file));

  // The tree, from every character's count, terminators included.
  std::map<char16_t, uint64_t> counts;
  for (const auto *entries : {&file.male, &file.female}) {
    for (const TlkEntry &e : *entries) {
      if (e.text) {
        for (char16_t c : *e.text) {
          if (c == 0) {
            return Error("TLK entry " + std::to_string(e.id) + " holds U+0000");
          }
          counts[c]++;
        }
        counts[0]++;
      }
    }
  }
  if (counts.size() == 1) {
    counts[1] = 0; // a dummy leaf beside the terminator, so that there is a node 0
  }
  std::vector<std::unique_ptr<Item>> items;
  for (auto [c, n] : counts) {
    auto leaf = std::make_unique<Item>();
    leaf->weight = n;
    leaf->order = c;
    leaf->character = c;
    items.push_back(std::move(leaf));
  }
  auto lower = [](const std::unique_ptr<Item> &a, const std::unique_ptr<Item> &b) {
    return a->weight != b->weight ? a->weight < b->weight : a->order < b->order;
  };
  uint64_t made = 0;
  while (items.size() > 1) {
    std::sort(items.begin(), items.end(), lower);
    auto node = std::make_unique<Item>();
    node->left = std::move(items[0]);
    node->right = std::move(items[1]);
    node->weight = node->left->weight + node->right->weight;
    node->order = 0x10000 + made++;
    items.erase(items.begin(), items.begin() + 2);
    items.push_back(std::move(node));
  }

  // Number the nodes breadth-first, left child first, and find each character's code.
  std::vector<std::array<int32_t, 2>> nodes;
  std::map<char16_t, std::vector<bool>> codes;
  if (!items.empty() && items[0]->left) {
    struct Visit {
      const Item *item;
      std::vector<bool> path;
    };
    std::deque<Visit> queue{{items[0].get(), {}}};
    std::vector<const Item *> order;
    std::map<const Item *, int32_t> index;
    for (size_t i = 0; i < queue.size(); i++) {
      const Item *it = queue[i].item;
      index[it] = int32_t(order.size());
      order.push_back(it);
      for (int side = 0; side < 2; side++) {
        const Item *child = side == 0 ? it->left.get() : it->right.get();
        std::vector<bool> path = queue[i].path;
        path.push_back(side == 1);
        if (child->left) {
          queue.push_back({child, std::move(path)});
        }
        else {
          codes[char16_t(child->character)] = std::move(path);
        }
      }
    }
    for (const Item *it : order) {
      auto value = [&](const Item *child) {
        return child->left ? index.at(child) : -1 - child->character;
      };
      nodes.push_back({value(it->left.get()), value(it->right.get())});
    }
  }

  // The stream: each entry's string once, in table order, male then female.
  std::vector<bool> bits;
  std::vector<int32_t> offsets;
  for (const auto *entries : {&file.male, &file.female}) {
    for (const TlkEntry &e : *entries) {
      if (!e.text) {
        offsets.push_back(-1);
        continue;
      }
      if (bits.size() > size_t(INT32_MAX)) {
        return Error("the TLK's stream is too long for its offsets");
      }
      offsets.push_back(int32_t(bits.size()));
      for (char16_t c : *e.text) {
        const std::vector<bool> &code = codes.at(c);
        bits.insert(bits.end(), code.begin(), code.end());
      }
      const std::vector<bool> &end = codes.at(0);
      bits.insert(bits.end(), end.begin(), end.end());
    }
  }
  std::vector<uint8_t> data((bits.size() + 7) / 8);
  for (size_t i = 0; i < bits.size(); i++) {
    if (bits[i]) {
      data[i / 8] |= uint8_t(1u << (i % 8));
    }
  }

  ByteWriter w;
  w.i32(kMagic);
  w.i32(kVersion);
  w.u32(file.minVersion);
  w.i32(int32_t(file.male.size()));
  w.i32(int32_t(file.female.size()));
  w.i32(int32_t(nodes.size()));
  w.i32(int32_t(data.size()));
  size_t k = 0;
  for (const auto *entries : {&file.male, &file.female}) {
    for (const TlkEntry &e : *entries) {
      w.i32(e.id);
      w.i32(offsets[k++]);
    }
  }
  for (const auto &n : nodes) {
    w.i32(n[0]);
    w.i32(n[1]);
  }
  w.bytes(data);
  return std::move(w).take();
}

Result<std::u16string> tlkText(std::string_view utf8)
{
  std::vector<uint8_t> units;
  if (!utf8ToUtf16le(utf8, units)) {
    return Error("text that isn't valid UTF-8");
  }
  std::u16string out;
  for (size_t i = 0; i + 1 < units.size(); i += 2) {
    char16_t c = char16_t(units[i] | (units[i + 1] << 8));
    if (c == 0 || c == u'\r' || (c >= 0xD800 && c <= 0xDFFF)) {
      return Error(c == 0     ? "text holding U+0000, which ends a TLK string"
                   : c == '\r' ? "text holding a carriage return, which no TLK holds"
                               : "text with a character outside the Basic Multilingual "
                                 "Plane, which no TLK holds");
    }
    out.push_back(c);
  }
  return out;
}

std::string tlkTextUtf8(const std::u16string &text)
{
  std::vector<uint8_t> units;
  for (char16_t c : text) {
    units.push_back(uint8_t(c & 0xFF));
    units.push_back(uint8_t(c >> 8));
  }
  std::string out;
  if (!utf16leToUtf8(units, out)) {
    // Not reached for what tlkText makes; vanilla holds no surrogates either.
    out = "<text with an unpaired surrogate>";
  }
  return out;
}

} // namespace ue3
