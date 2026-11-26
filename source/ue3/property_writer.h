#pragma once

#include "ue3/package.h"
#include "ue3/properties.h"
#include "ue3/result.h"
#include "ue3/schema.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * Writing tagged properties: the counterpart of `properties.h`.
 *
 * Only values are taken from the input. Each tag is built from the schema: its name, type,
 * size, struct or enum name, and its place in the list, which is the order the class's
 * members are linked in. So writing what the reader read tests the schema, not a copy.
 */
namespace ue3 {

/** Where a writer gets the reference for a name's text: found in a table, or added to it. */
class NameSource {
public:
  virtual ~NameSource() = default;
  /** The reference for `text`, or nothing if there is none and it can't be added. */
  virtual std::optional<NameRef> name(std::string_view text) = 0;
};

/** Finds names in a package's table by their text, as `Package::nameText` writes them. */
class NameIndex : public NameSource {
public:
  explicit NameIndex(const std::vector<FString> &names);
  explicit NameIndex(const Package &package) : NameIndex(package.names) {}

  /**
   * The reference for `text`. "Foo_3" is "Foo" with number 4 when the table holds "Foo";
   * otherwise the whole text with number 0. Nothing if neither is in the table. Names
   * compare without case, as the engine's do.
   */
  std::optional<NameRef> find(std::string_view text) const;
  std::optional<NameRef> name(std::string_view text) override { return find(text); }
  /** The table entry holding exactly `text` (any case), with no number split off. */
  std::optional<int32_t> exact(std::string_view text) const;

  /** Records that the table's entry `index` now holds `text`. */
  void add(std::string_view text, int32_t index);

private:
  std::map<std::string, int32_t, std::less<>> byText_;
};

/**
 * Writes a tagged list for `owner`, ending with None. `props` are the values: each one's
 * `name`, `arrayIndex` and `value` are used, nothing else, and a None in them is skipped.
 * An error for a property `owner` doesn't have, a value of the wrong kind, a binary
 * struct missing a member, a name the table lacks, or the same property twice.
 *
 * The exception is a native-only class (`StructDef::nativeOnly`), such as StaticMesh,
 * which no script describes: a scalar property it lacks is written as its tag recorded it
 * (`type`, and a ByteProperty's `subRef`), and then the list keeps the order given.
 *
 * Binary structs hold their transient members only in a class default object
 * (`keepTransients`), as the reader reads them.
 */
Result<std::vector<uint8_t>> writeTaggedList(NameSource &names, const StructDef &owner,
                                             const std::vector<Property> &props,
                                             bool keepTransients);

/**
 * Export `i`'s data with its tagged list written from `props`: the bytes before and after
 * the list are kept. `read` is what `readExportProperties` read from it.
 */
Result<std::vector<uint8_t>> writeExportProperties(const Package &package, size_t i,
                                                   Schemas &schemas, NameSource &names,
                                                   const ExportProperties &read,
                                                   const std::vector<Property> &props);

} // namespace ue3
