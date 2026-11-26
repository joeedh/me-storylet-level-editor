// The edits from one package to another built from it. See package_diff.h.

#include "ue3/package_diff.h"

#include "ue3/offsets.h"

#include <algorithm>
#include <string>

namespace ue3 {

namespace {

bool sameName(NameRef a, NameRef b) { return a.index == b.index && a.number == b.number; }

bool sameImport(const ImportEntry &a, const ImportEntry &b)
{
  return sameName(a.classPackage, b.classPackage) && sameName(a.className, b.className) &&
         a.outer == b.outer && sameName(a.name, b.name);
}

/** Equal apart from the data size and offset, and where the entry is in the image. */
bool sameExport(const ExportEntry &a, const ExportEntry &b)
{
  return a.classIndex == b.classIndex && a.superIndex == b.superIndex && a.outer == b.outer &&
         sameName(a.name, b.name) && a.archetype == b.archetype &&
         a.objectFlags == b.objectFlags && a.exportFlags == b.exportFlags &&
         a.generationNetObjectCounts == b.generationNetObjectCounts &&
         a.packageGuid == b.packageGuid && a.packageFlags == b.packageFlags;
}

/** The first header field that differs, apart from counts, offsets and compression. */
const char *headerDifference(const Header &a, const Header &b)
{
  if (a.tag != b.tag || a.fileVersion != b.fileVersion ||
      a.licenseeVersion != b.licenseeVersion) {
    return "the version";
  }
  if (!(a.folderName == b.folderName)) {
    return "folderName";
  }
  if ((a.packageFlags & ~PackageFlags::Compressed) !=
      (b.packageFlags & ~PackageFlags::Compressed)) {
    return "packageFlags";
  }
  if (a.packageTypeId != b.packageTypeId) {
    return "packageTypeId";
  }
  if (a.importGuidCount != b.importGuidCount || a.exportGuidCount != b.exportGuidCount ||
      (a.thumbnailTableOffset != 0) != (b.thumbnailTableOffset != 0)) {
    return "the GUID counts or thumbnail table";
  }
  if (a.guid != b.guid) {
    return "guid";
  }
  if (a.generations.size() != b.generations.size()) {
    return "the number of generations";
  }
  for (size_t i = 0; i < a.generations.size(); i++) {
    if (a.generations[i].netObjectCount != b.generations[i].netObjectCount) {
      return "a generation's net object count";
    }
  }
  if (a.engineVersion != b.engineVersion || a.cookerVersion != b.cookerVersion ||
      a.build != b.build || a.branch != b.branch) {
    return "the engine or cooker version";
  }
  if (a.packageSource != b.packageSource) {
    return "packageSource";
  }
  if (a.additionalPackagesToCook != b.additionalPackagesToCook) {
    return "additionalPackagesToCook";
  }
  return nullptr;
}

/** Whether `a` and `b` are equal outside the four bytes at each stored offset. */
bool equalOutside(std::span<const uint8_t> a, std::span<const uint8_t> b,
                  const std::vector<StoredOffset> &offsets)
{
  if (a.size() != b.size()) {
    return false;
  }
  size_t from = 0;
  for (const StoredOffset &o : offsets) {
    if (!std::equal(a.begin() + ptrdiff_t(from), a.begin() + ptrdiff_t(o.at),
                    b.begin() + ptrdiff_t(from))) {
      return false;
    }
    from = size_t(o.at) + 4;
  }
  return std::equal(a.begin() + ptrdiff_t(from), a.end(), b.begin() + ptrdiff_t(from));
}

} // namespace

Result<PackageEdits> diffPackages(const Package &from, const Package &to,
                                  const StoredOffsets &fromOffsets)
{
  if (const char *field = headerDifference(from.header, to.header)) {
    return Error(std::string("the headers differ in ") + field);
  }
  if (to.names.size() < from.names.size() || to.imports.size() < from.imports.size() ||
      to.exports.size() < from.exports.size()) {
    return Error("the second package has fewer names, imports or exports than the first");
  }
  if (fromOffsets.exports.size() != from.exports.size()) {
    return Error("the stored offsets aren't the first package's");
  }

  PackageEdits edits;
  for (size_t i = 0; i < to.names.size(); i++) {
    if (i >= from.names.size()) {
      edits.names.push_back(to.names[i]);
    }
    else if (!(from.names[i] == to.names[i])) {
      return Error("name " + std::to_string(i) + " differs");
    }
  }
  for (size_t i = 0; i < to.imports.size(); i++) {
    if (i >= from.imports.size()) {
      edits.imports.push_back(to.imports[i]);
    }
    else if (!sameImport(from.imports[i], to.imports[i])) {
      return Error("import " + std::to_string(i + 1) + " differs");
    }
  }
  for (size_t i = 0; i < to.exports.size(); i++) {
    const std::vector<int32_t> &deps = to.layout.dependencies.at(i);
    auto data = to.exportData(i);
    if (i >= from.exports.size()) {
      if (!deps.empty()) {
        return Error("added export " + std::to_string(i + 1) + " has dependencies");
      }
      edits.exports.push_back({to.exports[i], std::vector<uint8_t>(data.begin(), data.end())});
      continue;
    }
    std::string where = "export " + std::to_string(i + 1);
    if (!sameExport(from.exports[i], to.exports[i])) {
      return Error(where + "'s entry differs in more than its data");
    }
    if (deps != from.layout.dependencies.at(i)) {
      return Error(where + "'s dependencies differ");
    }
    if (!equalOutside(from.exportData(i), data, fromOffsets.exports[i])) {
      edits.replaced.push_back({i, std::vector<uint8_t>(data.begin(), data.end())});
    }
  }
  return edits;
}

} // namespace ue3
