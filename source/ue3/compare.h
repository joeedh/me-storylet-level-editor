#pragma once

#include "ue3/package.h"
#include "ue3/properties.h"
#include "ue3/result.h"
#include "ue3/schema.h"

#include <cstddef>
#include <string>
#include <vector>

/**
 * Comparing packages by value: what two packages hold, rather than how their bytes lie.
 * Exports and imports are paired by path and class; properties are compared in any order,
 * with object references compared by the path they name and names by their text.
 */
namespace ue3 {

/**
 * Whether two lists hold the same values: the same properties, in any order for a tagged
 * list and in order for a binary struct, with equal tag types and values. Where the bytes
 * lie, tag sizes and the tags' own name references are ignored. Both lists come from one
 * package, so a value's name or object reference is compared as it is stored. On a
 * difference, `where` says which property, and how it differs.
 */
bool sameValues(const std::vector<Property> &a, const std::vector<Property> &b,
                std::string *where = nullptr);

/**
 * The same, for lists from two packages: an object reference is compared by its path and
 * class, and a name by its text.
 */
bool sameValues(const Package &packageA, const std::vector<Property> &a,
                const Package &packageB, const std::vector<Property> &b,
                std::string *where = nullptr);

/** An export, import or name as a comparison names it: "path (class)". */
std::string exportKey(const Package &package, size_t i);
std::string importKey(const Package &package, size_t i);

/** One export in both packages that differs, and how. */
struct ExportDifference {
  size_t a = 0, b = 0;
  std::string key;
  std::vector<std::string> what;
};

struct PackageComparison {
  size_t paired = 0;
  size_t equal = 0;
  /** Exports by key, in table order. */
  std::vector<std::string> onlyInA, onlyInB;
  std::vector<ExportDifference> differ;
  std::vector<std::string> importsOnlyInA, importsOnlyInB;
};

/**
 * Pairs `a`'s and `b`'s exports by key and compares each pair: the entry's class, super,
 * archetype and flags; the bytes before the tagged list; the list by value; and the binary
 * data after it, outside the file offsets stored there (`offsets.h`), which a writer sets
 * from where the data lies. Two exports with one key in one package are an error.
 */
Result<PackageComparison> comparePackages(const Package &a, const Package &b,
                                          Schemas &schemas);

} // namespace ue3
