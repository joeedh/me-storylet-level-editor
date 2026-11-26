// melevel resave: writes a package back uncompressed, with the offsets stored in its export
// data fixed, then reads the file it wrote and compares it with the source, region by
// region. With --shift it first adds a name and an empty export, so every export's data
// moves (step 4 of the round-trip plan).

#include "cli/commands.h"
#include "cli/load.h"

#include "ue3/file.h"
#include "ue3/offsets.h"
#include "ue3/package.h"
#include "ue3/schema.h"
#include "ue3/sha256.h"

#include "coredcc/base/json_writer.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace melevel::cli {

namespace {

using coredcc::JsonWriter;
using namespace ue3;

/** The name the --shift edit adds, and gives its export. */
constexpr const char *kShiftName = "MelevelShiftTest";

/** Where an export entry's data offset is, from the entry's start. */
constexpr size_t kEntryDataOffsetAt = 36;

/** The names of the header fields that differ from `want`, apart from compression. */
std::vector<std::string> headerDifferences(const Header &want, const Header &out)
{
  std::vector<std::string> d;
  auto check = [&](const char *name, bool equal) {
    if (!equal) {
      d.emplace_back(name);
    }
  };
  check("tag", want.tag == out.tag);
  check("fileVersion", want.fileVersion == out.fileVersion);
  check("licenseeVersion", want.licenseeVersion == out.licenseeVersion);
  check("headerSize", want.headerSize == out.headerSize);
  check("folderName", want.folderName == out.folderName);
  check("packageFlags", (want.packageFlags & ~PackageFlags::Compressed) == out.packageFlags);
  check("packageTypeId", want.packageTypeId == out.packageTypeId);
  check("nameCount", want.nameCount == out.nameCount);
  check("nameOffset", want.nameOffset == out.nameOffset);
  check("exportCount", want.exportCount == out.exportCount);
  check("exportOffset", want.exportOffset == out.exportOffset);
  check("importCount", want.importCount == out.importCount);
  check("importOffset", want.importOffset == out.importOffset);
  check("dependencyTableOffset", want.dependencyTableOffset == out.dependencyTableOffset);
  check("importExportGuidsOffset", want.importExportGuidsOffset == out.importExportGuidsOffset);
  check("importGuidCount", want.importGuidCount == out.importGuidCount);
  check("exportGuidCount", want.exportGuidCount == out.exportGuidCount);
  check("thumbnailTableOffset", want.thumbnailTableOffset == out.thumbnailTableOffset);
  check("guid", want.guid == out.guid);
  bool generations = want.generations.size() == out.generations.size();
  for (size_t i = 0; generations && i < want.generations.size(); i++) {
    const Generation &a = want.generations[i], &b = out.generations[i];
    generations = a.exportCount == b.exportCount && a.nameCount == b.nameCount &&
                  a.netObjectCount == b.netObjectCount;
  }
  check("generations", generations);
  check("engineVersion", want.engineVersion == out.engineVersion);
  check("cookerVersion", want.cookerVersion == out.cookerVersion);
  check("build", want.build == out.build);
  check("branch", want.branch == out.branch);
  check("compressionType", out.compressionType == CompressionType::None);
  check("chunks", out.chunks.empty());
  check("packageSource", want.packageSource == out.packageSource);
  check("additionalPackagesToCook",
        want.additionalPackagesToCook == out.additionalPackagesToCook);
  return d;
}

std::span<const uint8_t> slice(const Package &p, size_t start, size_t end)
{
  return std::span<const uint8_t>(p.image).subspan(start, end - start);
}

/**
 * Writes {"equal", "bytes", ...} for one table, and returns whether it is as expected: the
 * source's bytes, then `addedBytes` more for the entries the edit added.
 */
bool region(JsonWriter &w, const char *name, std::span<const uint8_t> src,
            std::span<const uint8_t> out, size_t addedBytes)
{
  bool equal = out.size() == src.size() + addedBytes &&
               std::equal(src.begin(), src.end(), out.begin());
  w.key(name).beginObject();
  w.key("equal").boolean(equal);
  w.key("bytes").integer(int64_t(src.size()));
  if (out.size() != src.size()) {
    w.key("writtenBytes").integer(int64_t(out.size()));
  }
  w.endObject();
  return equal;
}

/** Whether `a` and `b` are equal outside the four bytes at each of `masked`. */
bool equalMasked(std::span<const uint8_t> a, std::span<const uint8_t> b,
                 const std::vector<size_t> &masked)
{
  if (a.size() != b.size()) {
    return false;
  }
  size_t from = 0;
  for (size_t m : masked) {
    if (!std::equal(a.begin() + ptrdiff_t(from), a.begin() + ptrdiff_t(m),
                    b.begin() + ptrdiff_t(from))) {
      return false;
    }
    from = m + 4;
  }
  return std::equal(a.begin() + ptrdiff_t(from), a.end(), b.begin() + ptrdiff_t(from));
}

int32_t i32At(std::span<const uint8_t> data, size_t at)
{
  int32_t v = 0;
  std::memcpy(&v, data.data() + at, 4);
  return v;
}

/** Adds the --shift edit: a name, and an empty Core.Package export named by it. */
Result<ObjectIndex> addShiftEdit(Package &p)
{
  ObjectIndex packageClass = 0;
  for (size_t i = 0; i < p.imports.size() && packageClass == 0; i++) {
    const ImportEntry &im = p.imports[i];
    if (im.outer != 0 && p.nameText(im.className) == "Class" &&
        p.nameText(im.name) == "Package" && p.objectPath(im.outer) == "Core") {
      packageClass = -ObjectIndex(i + 1);
    }
  }
  if (packageClass == 0) {
    return Error("--shift needs an import of Core.Package, and the package has none");
  }
  ExportEntry e;
  e.classIndex = packageClass;
  e.name = NameRef{p.addName(FString{kShiftName, true}), 0};
  return p.addEmptyExport(std::move(e));
}

/**
 * The source's header as the written one should be: the counts include what the edit
 * added, and the tables after a grown one start later by as much.
 */
Header expectedHeader(const Package &src, const Package &out)
{
  Header h = src.header;
  const Layout &a = src.layout, &b = out.layout;
  auto grew = [](size_t srcStart, size_t srcEnd, size_t outStart, size_t outEnd) {
    return int32_t((outEnd - outStart) - (srcEnd - srcStart));
  };
  int32_t names = grew(a.nameTableStart, a.nameTableEnd, b.nameTableStart, b.nameTableEnd);
  int32_t imports =
      grew(a.importTableStart, a.importTableEnd, b.importTableStart, b.importTableEnd);
  int32_t exports =
      grew(a.exportTableStart, a.exportTableEnd, b.exportTableStart, b.exportTableEnd);
  int32_t deps = grew(a.dependencyTableStart, a.dependencyTableEnd, b.dependencyTableStart,
                      b.dependencyTableEnd);
  h.nameCount = int32_t(out.names.size());
  h.exportCount = int32_t(out.exports.size());
  h.importOffset += names;
  h.exportOffset += names + imports;
  h.dependencyTableOffset += names + imports + exports;
  h.importExportGuidsOffset += names + imports + exports + deps;
  h.headerSize += names + imports + exports + deps;
  if (!h.generations.empty()) {
    h.generations[0].nameCount = h.nameCount;
    h.generations[0].exportCount = h.exportCount;
  }
  return h;
}

} // namespace

int resave(const Args &args)
{
  if (args.positional.size() != 2) {
    return printError("usage: melevel resave <package> <output package> "
                      "[--game <LE3 game dir>] [--shift] [--out <file>]");
  }
  auto loaded = loadPackage(args, args.positional[0]);
  if (!loaded.ok()) {
    return printError(loaded.error().message());
  }
  const LoadedPackage &l = loaded.value();
  if (!l.game) {
    return printError("resave needs the game folder (--game, or MELEVEL_LE3_DIR), whose "
                      "script packages say where each export's properties end");
  }
  const Package &src = l.package;
  std::filesystem::path outPath = argPath(args.positional[1]);
  if (std::optional<std::string> why = refuseOutput(outPath, l.path)) {
    return printError(*why);
  }

  // The package to write: the source, or a copy with the --shift edit.
  bool shift = args.flag("shift");
  std::optional<Package> edited;
  ObjectIndex addedExport = 0;
  if (shift) {
    edited = src;
    auto added = addShiftEdit(*edited);
    if (!added.ok()) {
      return printError(added.error().message());
    }
    addedExport = added.value();
  }
  const Package &toWrite = edited ? *edited : src;

  Schemas schemas(*l.game, l.oodle ? &*l.oodle : nullptr);
  auto found = findStoredOffsets(toWrite, schemas);
  if (!found.ok()) {
    return printError(Error(found.error().message()).within(args.positional[0]).message());
  }
  const StoredOffsets &offsets = found.value();

  auto written = toWrite.writeUncompressed(&offsets);
  if (!written.ok()) {
    return printError(Error(written.error().message()).within(args.positional[0]).message());
  }
  std::vector<uint8_t> bytes = std::move(written).value();
  std::string outHash = hexBytes(sha256(bytes));
  size_t outSize = bytes.size();
  Status saved = writeFile(outPath, bytes);
  if (!saved.ok()) {
    return printError(saved.error().message());
  }

  // Read back what was written, from the bytes as saved, and find its offsets afresh.
  auto reread = Package::read(std::move(bytes), nullptr);
  if (!reread.ok()) {
    return printError(
        Error(reread.error().message()).within("reading back " + args.positional[1]).message());
  }
  const Package &out = reread.value();
  auto refound = findStoredOffsets(out, schemas);
  if (!refound.ok()) {
    return printError(
        Error(refound.error().message()).within("reading back " + args.positional[1]).message());
  }
  const StoredOffsets &outOffsets = refound.value();

  JsonWriter w;
  w.beginObject();
  w.key("tool").string(toolVersion());
  w.key("source").beginObject();
  w.key("name").string(pathText(l.path.filename()));
  w.key("size").integer(int64_t(l.fileSize));
  w.key("sha256").string(l.sha256);
  w.key("compressed").boolean(src.header.compressed());
  w.key("imageSize").integer(int64_t(src.image.size()));
  w.endObject();
  if (shift) {
    w.key("edit").beginObject();
    w.key("addedName").string(kShiftName);
    w.key("addedExport").integer(addedExport);
    w.key("moved").integer(int64_t(out.header.headerSize) - src.header.headerSize);
    w.endObject();
  }
  w.key("output").beginObject();
  w.key("path").string(args.positional[1]);
  w.key("size").integer(int64_t(outSize));
  w.key("sha256").string(outHash);
  w.endObject();
  w.key("droppedTrailingBytes").integer(int64_t(src.trailingBytes()));

  // The stored offsets: how many of each kind, and where the output corrects a stale one.
  std::map<std::string, int64_t> byKind;
  std::vector<size_t> corrected;
  for (size_t i = 0; i < src.exports.size(); i++) {
    auto data = src.exportData(i);
    for (const StoredOffset &o : offsets.exports[i]) {
      byKind[offsetKindName(o.kind)]++;
      if (int64_t(i32At(data, o.at)) != int64_t(src.exports[i].dataOffset) + o.target) {
        corrected.push_back(size_t(out.exports[i].dataOffset) + o.at);
      }
    }
  }
  w.key("offsets").beginObject();
  w.key("found").integer(int64_t(offsets.count()));
  w.key("byKind").beginObject();
  for (const auto &[kind, n] : byKind) {
    w.key(kind).integer(n);
  }
  w.endObject();
  w.key("corrected").beginArray();
  for (size_t at : corrected) {
    w.integer(int64_t(at));
  }
  w.endArray();
  w.endObject();

  bool ok = true;
  w.key("checks").beginObject();
  std::vector<std::string> diffs = headerDifferences(expectedHeader(src, out), out.header);
  ok = ok && diffs.empty();
  w.key("header").beginObject();
  w.key("equal").boolean(diffs.empty());
  w.key("differences").beginArray();
  for (const std::string &d : diffs) {
    w.string(d);
  }
  w.endArray();
  w.endObject();

  // The tables: the source's bytes, then the added entries. An export entry's data offset
  // is checked apart: it must have moved by as much as the data's start did.
  const Layout &a = src.layout, &b = out.layout;
  size_t addedNames = out.names.size() - std::min(out.names.size(), src.names.size());
  size_t addedExports = out.exports.size() - std::min(out.exports.size(), src.exports.size());
  size_t nameBytes =
      (b.nameTableEnd - b.nameTableStart) - (a.nameTableEnd - a.nameTableStart);
  bool namesAdded = addedNames == (shift ? 1u : 0u) &&
                    (!shift || out.names.back().text == kShiftName);
  ok = region(w, "nameTable", slice(src, a.nameTableStart, a.nameTableEnd),
              slice(out, b.nameTableStart, b.nameTableEnd), namesAdded ? nameBytes : 0) &&
       namesAdded && ok;
  ok = region(w, "importTable", slice(src, a.importTableStart, a.importTableEnd),
              slice(out, b.importTableStart, b.importTableEnd), 0) && ok;

  int64_t moved = int64_t(out.header.headerSize) - src.header.headerSize;
  std::vector<size_t> entriesDiffer;
  for (size_t i = 0; i < src.exports.size() && i < out.exports.size(); i++) {
    const ExportEntry &x = src.exports[i], &y = out.exports[i];
    auto ex = std::span<const uint8_t>(src.image).subspan(
        x.tableAt, (i + 1 < src.exports.size() ? src.exports[i + 1].tableAt
                                               : a.exportTableEnd) - x.tableAt);
    auto ey = std::span<const uint8_t>(out.image).subspan(
        y.tableAt, (i + 1 < out.exports.size() ? out.exports[i + 1].tableAt
                                               : b.exportTableEnd) - y.tableAt);
    bool same = equalMasked(ex, ey, {kEntryDataOffsetAt}) &&
                (x.dataSize == 0 || int64_t(y.dataOffset) == x.dataOffset + moved);
    if (!same) {
      entriesDiffer.push_back(i + 1);
    }
  }
  bool exportsOk = entriesDiffer.empty() && addedExports == (shift ? 1u : 0u);
  ok = ok && exportsOk;
  w.key("exportTable").beginObject();
  w.key("equal").boolean(exportsOk);
  w.key("entries").integer(int64_t(src.exports.size()));
  w.key("writtenEntries").integer(int64_t(out.exports.size()));
  w.key("moved").integer(moved);
  w.key("differ").beginArray();
  for (size_t i = 0; i < entriesDiffer.size() && i < 20; i++) {
    w.integer(int64_t(entriesDiffer[i]));
  }
  w.endArray();
  w.endObject();

  ok = region(w, "dependencyTable",
              slice(src, a.dependencyTableStart, a.dependencyTableEnd),
              slice(out, b.dependencyTableStart, b.dependencyTableEnd), 4 * addedExports) &&
       ok;

  // Each export's data: equal outside its stored offsets, and an added export empty.
  size_t equalData = 0;
  std::vector<size_t> differ;
  for (size_t i = 0; i < out.exports.size(); i++) {
    auto y = out.exportData(i);
    bool same = false;
    if (i < src.exports.size()) {
      std::vector<size_t> masked;
      for (const StoredOffset &o : offsets.exports[i]) {
        masked.push_back(o.at);
      }
      same = equalMasked(src.exportData(i), y, masked);
    }
    else {
      same = y.empty();
    }
    if (same) {
      equalData++;
    }
    else {
      differ.push_back(i + 1);
    }
  }
  bool dataOk = differ.empty() && out.exports.size() == src.exports.size() + addedExports;
  ok = ok && dataOk;
  w.key("exportData").beginObject();
  w.key("equal").boolean(dataOk);
  w.key("exports").integer(int64_t(src.exports.size()));
  w.key("writtenExports").integer(int64_t(out.exports.size()));
  w.key("equalData").integer(int64_t(equalData));
  w.key("differ").beginArray();
  for (size_t i = 0; i < differ.size() && i < 20; i++) {
    w.integer(int64_t(differ[i]));
  }
  w.endArray();
  w.endObject();

  // The offsets found afresh in the output: at the same places with the same targets, and
  // each pointing where it should from the export's new position.
  std::vector<size_t> offsetsDiffer;
  for (size_t i = 0; i < out.exports.size(); i++) {
    const auto &x = offsets.exports[i];
    const auto &y = outOffsets.exports[i];
    bool same = x.size() == y.size();
    for (size_t k = 0; same && k < x.size(); k++) {
      same = x[k].kind == y[k].kind && x[k].at == y[k].at && x[k].target == y[k].target;
    }
    if (!same) {
      offsetsDiffer.push_back(i + 1);
    }
  }
  size_t stale = outOffsets.stale(out);
  bool offsetsOk = offsetsDiffer.empty() && stale == 0;
  ok = ok && offsetsOk;
  w.key("offsets").beginObject();
  w.key("equal").boolean(offsetsOk);
  w.key("found").integer(int64_t(outOffsets.count()));
  w.key("stale").integer(int64_t(stale));
  w.key("differ").beginArray();
  for (size_t i = 0; i < offsetsDiffer.size() && i < 20; i++) {
    w.integer(int64_t(offsetsDiffer[i]));
  }
  w.endArray();
  w.endObject();
  w.endObject();
  w.key("ok").boolean(ok);
  w.endObject();

  int code = printResult(args, w.take());
  return ok ? code : 1;
}

} // namespace melevel::cli
