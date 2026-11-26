// Writing a package back as an uncompressed file. See `Package::writeUncompressed`.

#include "ue3/package.h"
#include "ue3/offsets.h"
#include "ue3/writer.h"

#include <algorithm>
#include <cstring>

namespace ue3 {

namespace {

/** Where an export entry's data offset is, from the entry's start. */
constexpr size_t kExportDataOffsetAt = 36;

bool writeHeader(ByteWriter &w, const Header &h)
{
  w.u32(h.tag);
  w.u16(h.fileVersion);
  w.u16(h.licenseeVersion);
  w.i32(h.headerSize);
  if (!w.fstring(h.folderName)) {
    return false;
  }
  w.u32(h.packageFlags);
  if (h.packageFlags & PackageFlags::Cooked) {
    w.i32(h.packageTypeId.value_or(0));
  }
  w.i32(h.nameCount);
  w.i32(h.nameOffset);
  w.i32(h.exportCount);
  w.i32(h.exportOffset);
  w.i32(h.importCount);
  w.i32(h.importOffset);
  w.i32(h.dependencyTableOffset);
  w.i32(h.importExportGuidsOffset);
  w.i32(h.importGuidCount);
  w.i32(h.exportGuidCount);
  w.i32(h.thumbnailTableOffset);
  w.bytes(h.guid);
  w.i32(int32_t(h.generations.size()));
  for (const Generation &g : h.generations) {
    w.i32(g.exportCount);
    w.i32(g.nameCount);
    w.i32(g.netObjectCount);
  }
  w.i32(h.engineVersion);
  w.i32(h.cookerVersion);
  w.i32(h.build);
  w.i32(h.branch);
  // Uncompressed: no compression type and no chunks.
  w.u32(CompressionType::None);
  w.i32(0);
  w.u32(h.packageSource);
  w.i32(int32_t(h.additionalPackagesToCook.size()));
  for (const FString &s : h.additionalPackagesToCook) {
    if (!w.fstring(s)) {
      return false;
    }
  }
  return true;
}

void writeName(ByteWriter &w, NameRef n)
{
  w.i32(n.index);
  w.i32(n.number);
}

} // namespace

size_t Package::trailingBytes() const
{
  size_t end = layout.dependencyTableEnd;
  for (const ExportEntry &e : exports) {
    end = std::max(end, size_t(e.dataOffset) + size_t(e.dataSize));
  }
  return image.size() > end ? image.size() - end : 0;
}

int32_t Package::addName(FString name)
{
  names.push_back(std::move(name));
  return int32_t(names.size() - 1);
}

ObjectIndex Package::addEmptyExport(ExportEntry entry)
{
  entry.dataSize = 0;
  entry.dataOffset = 0;
  entry.tableAt = 0;
  exports.push_back(std::move(entry));
  layout.dependencies.resize(exports.size());
  return ObjectIndex(exports.size());
}

Result<std::vector<uint8_t>> Package::writeUncompressed(const StoredOffsets *offsets) const
{
  if (offsets && offsets->exports.size() != exports.size()) {
    return Error("the stored offsets are for " + std::to_string(offsets->exports.size()) +
                 " exports, and the package has " + std::to_string(exports.size()));
  }
  const Header &src = header;
  if (src.thumbnailTableOffset != 0 || src.importGuidCount != 0 || src.exportGuidCount != 0) {
    return Error("the package has a thumbnail table or import/export GUIDs, which writing "
                 "doesn't support yet");
  }
  if (src.generations.size() != 1) {
    return Error("the package has " + std::to_string(src.generations.size()) +
                 " generations; writing supports exactly 1");
  }

  Header h = src;
  h.packageFlags &= ~PackageFlags::Compressed;
  h.compressionType = CompressionType::None;
  h.chunks.clear();
  h.nameCount = int32_t(names.size());
  h.importCount = int32_t(imports.size());
  h.exportCount = int32_t(exports.size());
  h.generations[0].exportCount = h.exportCount;
  h.generations[0].nameCount = h.nameCount;

  // The header is written twice: first to place the tables, then with their offsets. Its
  // length doesn't depend on them.
  ByteWriter w;
  w.reserve(image.size());
  if (!writeHeader(w, h)) {
    return Error("the header's folder name or an additional package name can't be encoded");
  }
  size_t headerLength = w.pos();

  h.nameOffset = int32_t(w.pos());
  for (size_t i = 0; i < names.size(); i++) {
    if (!w.fstring(names[i])) {
      return Error("name " + std::to_string(i) + " can't be encoded as it was read");
    }
  }

  h.importOffset = int32_t(w.pos());
  for (const ImportEntry &e : imports) {
    writeName(w, e.classPackage);
    writeName(w, e.className);
    w.i32(e.outer);
    writeName(w, e.name);
  }

  h.exportOffset = int32_t(w.pos());
  std::vector<size_t> entryAt(exports.size());
  for (size_t i = 0; i < exports.size(); i++) {
    const ExportEntry &e = exports[i];
    entryAt[i] = w.pos();
    w.i32(e.classIndex);
    w.i32(e.superIndex);
    w.i32(e.outer);
    writeName(w, e.name);
    w.i32(e.archetype);
    w.u64(e.objectFlags);
    w.i32(e.dataSize);
    w.i32(0); // the data offset, patched below
    w.u32(e.exportFlags);
    w.i32(int32_t(e.generationNetObjectCounts.size()));
    for (int32_t c : e.generationNetObjectCounts) {
      w.i32(c);
    }
    w.bytes(e.packageGuid);
    w.u32(e.packageFlags);
  }

  h.dependencyTableOffset = int32_t(w.pos());
  for (size_t i = 0; i < exports.size(); i++) {
    const std::vector<int32_t> &deps =
        i < layout.dependencies.size() ? layout.dependencies[i] : std::vector<int32_t>();
    w.i32(int32_t(deps.size()));
    for (int32_t d : deps) {
      w.i32(d);
    }
  }

  h.headerSize = h.importExportGuidsOffset = int32_t(w.pos());
  for (size_t i = 0; i < exports.size(); i++) {
    const ExportEntry &e = exports[i];
    size_t at = w.pos();
    if (!offsets && e.dataSize > 0 && at != size_t(e.dataOffset)) {
      return Error("its data would move from " + hex(uint32_t(e.dataOffset), 8) + " to " +
                   hex(at, 8) + ", and the offsets stored in export data weren't given")
          .within("export " + std::to_string(i + 1));
    }
    if (at + size_t(e.dataSize) > size_t(INT32_MAX)) {
      return Error("the package would pass 2 GB");
    }
    w.patchI32(entryAt[i] + kExportDataOffsetAt, int32_t(at));
    w.bytes(exportData(i));
    if (offsets) {
      for (const StoredOffset &o : offsets->exports[i]) {
        if (size_t(o.at) + 4 > size_t(e.dataSize)) {
          return Error("a stored offset at " + std::to_string(o.at) + " lies past its data")
              .within("export " + std::to_string(i + 1));
        }
        w.patchI32(at + o.at, int32_t(at + o.target));
      }
    }
  }

  ByteWriter rewritten;
  writeHeader(rewritten, h);
  if (rewritten.pos() != headerLength) {
    return Error("the header's length changed between its two writes");
  }
  std::vector<uint8_t> out = std::move(w).take();
  std::memcpy(out.data(), rewritten.data().data(), headerLength);
  return out;
}

} // namespace ue3
