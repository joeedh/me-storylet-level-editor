#include "ue3/package.h"

#include "ue3/oodle.h"

#include <algorithm>

namespace ue3 {

namespace {

/** False, and an error in `r`, unless `count` entries of at least `minSize` bytes fit. */
bool countFits(ByteReader &r, int32_t count, size_t minSize, const char *what)
{
  if (r.failed()) {
    return false;
  }
  if (count < 0 || size_t(count) > (r.size() - r.pos()) / minSize) {
    r.fail(std::string(what) + " count " + std::to_string(count) + " doesn't fit");
    return false;
  }
  return true;
}

std::array<uint8_t, 16> guid(ByteReader &r)
{
  std::array<uint8_t, 16> g{};
  auto b = r.bytes(16);
  if (!b.empty()) {
    std::copy(b.begin(), b.end(), g.begin());
  }
  return g;
}

Status within(const ByteReader &r, const std::string &what)
{
  if (!r.failed()) {
    return Status();
  }
  return Error(r.status().error()).within(what);
}

} // namespace

Result<Package> Package::read(std::vector<uint8_t> file, const Oodle *oodle)
{
  Package p;
  p.fileSize = file.size();
  UE3_TRY(p.readHeader(file));
  if (p.header.compressed()) {
    UE3_TRY(p.decompress(file, oodle));
  }
  else {
    if (!p.header.chunks.empty()) {
      return Error("the package isn't flagged compressed but has " +
                   std::to_string(p.header.chunks.size()) + " compressed chunks");
    }
    p.image = std::move(file);
  }
  UE3_TRY(p.readTables());
  return p;
}

Status Package::readHeader(std::span<const uint8_t> file)
{
  ByteReader r(file);
  Header &h = header;
  h.tag = r.u32();
  if (!r.failed() && h.tag != kPackageTag) {
    return Error("not an Unreal package: its tag is " + hex(h.tag, 8));
  }
  h.fileVersion = r.u16();
  h.licenseeVersion = r.u16();
  if (!r.failed() &&
      (h.fileVersion != kLe3FileVersion || h.licenseeVersion != kLe3LicenseeVersion)) {
    return Error("not an LE3 package: version " + std::to_string(h.fileVersion) +
                 ", licensee " + std::to_string(h.licenseeVersion) + " (LE3 is 685, 205)");
  }
  h.headerSize = r.i32();
  h.folderName = r.fstring();
  h.packageFlags = r.u32();
  if (h.packageFlags & PackageFlags::Cooked) {
    h.packageTypeId = r.i32();
  }
  h.nameCount = r.i32();
  h.nameOffset = r.i32();
  h.exportCount = r.i32();
  h.exportOffset = r.i32();
  h.importCount = r.i32();
  h.importOffset = r.i32();
  h.dependencyTableOffset = r.i32();
  h.importExportGuidsOffset = r.i32();
  h.importGuidCount = r.i32();
  h.exportGuidCount = r.i32();
  h.thumbnailTableOffset = r.i32();
  h.guid = guid(r);
  int32_t generations = r.i32();
  if (countFits(r, generations, 12, "generation")) {
    for (int32_t i = 0; i < generations; i++) {
      Generation g;
      g.exportCount = r.i32();
      g.nameCount = r.i32();
      g.netObjectCount = r.i32();
      h.generations.push_back(g);
    }
  }
  h.engineVersion = r.i32();
  h.cookerVersion = r.i32();
  h.build = r.i32();
  h.branch = r.i32();
  h.compressionInfoAt = r.pos();
  h.compressionType = r.u32();
  int32_t chunks = r.i32();
  if (countFits(r, chunks, 16, "compressed chunk")) {
    for (int32_t i = 0; i < chunks; i++) {
      Chunk c;
      c.uncompressedOffset = r.i32();
      c.uncompressedSize = r.i32();
      c.compressedOffset = r.i32();
      c.compressedSize = r.i32();
      h.chunks.push_back(std::move(c));
    }
  }
  h.packageSource = r.u32();
  int32_t extra = r.i32();
  if (countFits(r, extra, 4, "additional package")) {
    for (int32_t i = 0; i < extra && !r.failed(); i++) {
      h.additionalPackagesToCook.push_back(r.fstring());
    }
  }
  h.end = r.pos();
  UE3_TRY(within(r, "the header"));

  // Each chunk's own header and block table, at its compressed offset.
  for (size_t i = 0; i < h.chunks.size(); i++) {
    Chunk &c = h.chunks[i];
    ByteReader cr(file);
    cr.seek(size_t(uint32_t(c.compressedOffset)));
    c.magic = cr.u32();
    c.blockSize = cr.i32();
    c.headerCompressedSize = cr.i32();
    c.headerUncompressedSize = cr.i32();
    std::string what = "compressed chunk " + std::to_string(i);
    UE3_TRY(within(cr, what));
    if (c.magic != kPackageTag) {
      return Error("its magic is " + hex(c.magic, 8)).within(what);
    }
    if (c.blockSize <= 0 || c.headerUncompressedSize < 0 ||
        c.headerUncompressedSize != c.uncompressedSize) {
      return Error("block size " + std::to_string(c.blockSize) + ", uncompressed size " +
                   std::to_string(c.headerUncompressedSize) + " where the table says " +
                   std::to_string(c.uncompressedSize))
          .within(what);
    }
    int64_t blocks = (int64_t(c.headerUncompressedSize) + c.blockSize - 1) / c.blockSize;
    if (!countFits(cr, int32_t(std::min<int64_t>(blocks, INT32_MAX)), 8, "block")) {
      return within(cr, what);
    }
    for (int64_t b = 0; b < blocks; b++) {
      ChunkBlock block;
      block.compressedSize = cr.i32();
      block.uncompressedSize = cr.i32();
      c.blocks.push_back(block);
    }
    UE3_TRY(within(cr, what));
  }
  return Status();
}

Status Package::decompress(std::span<const uint8_t> file, const Oodle *oodle)
{
  if (header.compressionType != CompressionType::Oodle) {
    return Error("compression type " + hex(header.compressionType, 8) +
                 " isn't Oodle, the only one LE uses");
  }
  if (!oodle) {
    return Error("the package is compressed, and the game's Oodle library isn't loaded");
  }
  if (header.chunks.empty()) {
    return Error("the package is flagged compressed but has no chunks");
  }
  // The image runs to the end of the last chunk; chunks may not overlap each other or
  // the header bytes kept in front of them.
  size_t first = SIZE_MAX, end = 0;
  for (const Chunk &c : header.chunks) {
    if (c.uncompressedOffset < 0 || c.uncompressedSize < 0) {
      return Error("a chunk has a negative uncompressed offset or size");
    }
    first = std::min(first, size_t(c.uncompressedOffset));
    end = std::max(end, size_t(c.uncompressedOffset) + size_t(c.uncompressedSize));
  }
  if (first > file.size()) {
    return Error("the first chunk starts past the end of the file");
  }
  image.assign(end, 0);
  std::copy(file.begin(), file.begin() + ptrdiff_t(first), image.begin());
  std::vector<std::pair<size_t, size_t>> ranges;

  for (size_t i = 0; i < header.chunks.size(); i++) {
    const Chunk &c = header.chunks[i];
    std::string what = "compressed chunk " + std::to_string(i);
    size_t src = size_t(uint32_t(c.compressedOffset)) + 16 + 8 * c.blocks.size();
    size_t dst = size_t(c.uncompressedOffset);
    for (const auto &[s, e] : ranges) {
      if (dst < e && s < dst + size_t(c.uncompressedSize)) {
        return Error("it overlaps another chunk").within(what);
      }
    }
    ranges.emplace_back(dst, dst + size_t(c.uncompressedSize));
    size_t total = 0;
    for (size_t b = 0; b < c.blocks.size(); b++) {
      const ChunkBlock &block = c.blocks[b];
      std::string where = what + ", block " + std::to_string(b);
      if (block.compressedSize < 0 || block.uncompressedSize < 0 ||
          size_t(block.compressedSize) > file.size() - std::min(src, file.size()) ||
          total + size_t(block.uncompressedSize) > size_t(c.uncompressedSize)) {
        return Error("its sizes don't fit the file or the chunk").within(where);
      }
      auto in = file.subspan(src, size_t(block.compressedSize));
      auto out = std::span<uint8_t>(image).subspan(dst + total, size_t(block.uncompressedSize));
      Status s = oodle->decompress(in, out);
      if (!s.ok()) {
        return std::move(s).takeError().within(where);
      }
      src += size_t(block.compressedSize);
      total += size_t(block.uncompressedSize);
    }
    if (total != size_t(c.uncompressedSize)) {
      return Error("its blocks hold " + std::to_string(total) + " bytes, not " +
                   std::to_string(c.uncompressedSize))
          .within(what);
    }
  }
  return Status();
}

Status Package::readTables()
{
  const Header &h = header;
  layout.imageSize = image.size();
  ByteReader r(image);

  r.seek(size_t(uint32_t(h.nameOffset)));
  layout.nameTableStart = r.pos();
  if (countFits(r, h.nameCount, 4, "name")) {
    names.reserve(size_t(h.nameCount));
    for (int32_t i = 0; i < h.nameCount && !r.failed(); i++) {
      names.push_back(r.fstring());
    }
  }
  layout.nameTableEnd = r.pos();
  UE3_TRY(within(r, "the name table"));

  auto nameRef = [&](ByteReader &er) {
    NameRef n;
    n.index = er.i32();
    n.number = er.i32();
    return n;
  };

  r.seek(size_t(uint32_t(h.importOffset)));
  layout.importTableStart = r.pos();
  if (countFits(r, h.importCount, 28, "import")) {
    imports.reserve(size_t(h.importCount));
    for (int32_t i = 0; i < h.importCount; i++) {
      ImportEntry e;
      e.tableAt = r.pos();
      e.classPackage = nameRef(r);
      e.className = nameRef(r);
      e.outer = r.i32();
      e.name = nameRef(r);
      imports.push_back(e);
    }
  }
  layout.importTableEnd = r.pos();
  UE3_TRY(within(r, "the import table"));

  r.seek(size_t(uint32_t(h.exportOffset)));
  layout.exportTableStart = r.pos();
  if (countFits(r, h.exportCount, 68, "export")) {
    exports.reserve(size_t(h.exportCount));
    for (int32_t i = 0; i < h.exportCount && !r.failed(); i++) {
      ExportEntry e;
      e.tableAt = r.pos();
      e.classIndex = r.i32();
      e.superIndex = r.i32();
      e.outer = r.i32();
      e.name = nameRef(r);
      e.archetype = r.i32();
      e.objectFlags = r.u64();
      e.dataSize = r.i32();
      e.dataOffset = r.i32();
      e.exportFlags = r.u32();
      int32_t counts = r.i32();
      if (countFits(r, counts, 4, "generation net object")) {
        for (int32_t c = 0; c < counts; c++) {
          e.generationNetObjectCounts.push_back(r.i32());
        }
      }
      e.packageGuid = guid(r);
      e.packageFlags = r.u32();
      exports.push_back(std::move(e));
    }
  }
  layout.exportTableEnd = r.pos();
  UE3_TRY(within(r, "the export table"));

  r.seek(size_t(uint32_t(h.dependencyTableOffset)));
  layout.dependencyTableStart = r.pos();
  layout.dependencies.resize(exports.size());
  for (size_t i = 0; i < exports.size() && !r.failed(); i++) {
    int32_t count = r.i32();
    if (countFits(r, count, 4, "dependency")) {
      for (int32_t d = 0; d < count; d++) {
        layout.dependencies[i].push_back(r.i32());
      }
    }
  }
  layout.dependencyTableEnd = r.pos();
  UE3_TRY(within(r, "the dependency table"));

  // References between the tables, and export data inside the image.
  auto badName = [&](NameRef n) {
    return n.index < 0 || size_t(n.index) >= names.size() || n.number < 0;
  };
  auto badObject = [&](ObjectIndex o) {
    return (o > 0 && size_t(o) > exports.size()) ||
           (o < 0 && size_t(-int64_t(o)) > imports.size());
  };
  for (size_t i = 0; i < imports.size(); i++) {
    const ImportEntry &e = imports[i];
    if (badName(e.classPackage) || badName(e.className) || badName(e.name) ||
        badObject(e.outer)) {
      return Error("import " + std::to_string(i) + " refers to a name or object that " +
                   "doesn't exist");
    }
  }
  for (size_t i = 0; i < exports.size(); i++) {
    const ExportEntry &e = exports[i];
    std::string what = "export " + std::to_string(i + 1);
    if (badName(e.name) || badObject(e.classIndex) || badObject(e.superIndex) ||
        badObject(e.outer) || badObject(e.archetype)) {
      return Error("it refers to a name or object that doesn't exist").within(what);
    }
    if (e.dataOffset < 0 || e.dataSize < 0 ||
        size_t(e.dataOffset) + size_t(e.dataSize) > image.size()) {
      return Error("its data (" + std::to_string(e.dataSize) + " bytes at " +
                   hex(uint32_t(e.dataOffset), 8) + ") isn't inside the package")
          .within(what);
    }
  }
  return Status();
}

std::span<const uint8_t> Package::exportData(size_t i) const
{
  if (!editedData_.empty()) {
    auto it = editedData_.find(i);
    if (it != editedData_.end()) {
      return it->second;
    }
  }
  const ExportEntry &e = exports[i];
  return std::span<const uint8_t>(image).subspan(size_t(e.dataOffset), size_t(e.dataSize));
}

std::string Package::nameText(NameRef ref) const
{
  if (ref.index < 0 || size_t(ref.index) >= names.size()) {
    return "<name " + std::to_string(ref.index) + ">";
  }
  std::string s = names[size_t(ref.index)].text;
  if (ref.number > 0) {
    s += "_" + std::to_string(ref.number - 1);
  }
  return s;
}

std::string Package::objectName(ObjectIndex index) const
{
  if (index > 0 && size_t(index) <= exports.size()) {
    return nameText(exports[size_t(index) - 1].name);
  }
  if (index < 0 && size_t(-int64_t(index)) <= imports.size()) {
    return nameText(imports[size_t(-int64_t(index)) - 1].name);
  }
  return index == 0 ? "None" : "<object " + std::to_string(index) + ">";
}

std::string Package::objectPath(ObjectIndex index) const
{
  // Outer chains are short; the limit stops a cycle in a damaged file.
  std::vector<ObjectIndex> chain;
  for (ObjectIndex o = index; o != 0 && chain.size() < 256;) {
    chain.push_back(o);
    if (o > 0 && size_t(o) <= exports.size()) {
      o = exports[size_t(o) - 1].outer;
    }
    else if (o < 0 && size_t(-int64_t(o)) <= imports.size()) {
      o = imports[size_t(-int64_t(o)) - 1].outer;
    }
    else {
      break;
    }
  }
  std::string path;
  for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
    if (!path.empty()) {
      path.push_back('.');
    }
    path += objectName(*it);
  }
  return path;
}

std::string Package::className(ObjectIndex classIndex) const
{
  return classIndex == 0 ? "Class" : objectName(classIndex);
}

} // namespace ue3
