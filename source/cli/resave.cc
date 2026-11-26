// melevel resave: writes a package back unchanged, uncompressed, then reads the file it
// wrote and compares it with the source, region by region.

#include "cli/commands.h"
#include "cli/load.h"

#include "ue3/file.h"
#include "ue3/package.h"
#include "ue3/sha256.h"

#include "coredcc/base/json_writer.h"

#include <algorithm>
#include <cstring>

namespace melevel::cli {

namespace {

using coredcc::JsonWriter;
using namespace ue3;

/** The names of the header fields that differ, apart from the compression fields. */
std::vector<std::string> headerDifferences(const Header &src, const Header &out)
{
  std::vector<std::string> d;
  auto check = [&](const char *name, bool equal) {
    if (!equal) {
      d.emplace_back(name);
    }
  };
  check("tag", src.tag == out.tag);
  check("fileVersion", src.fileVersion == out.fileVersion);
  check("licenseeVersion", src.licenseeVersion == out.licenseeVersion);
  check("headerSize", src.headerSize == out.headerSize);
  check("folderName", src.folderName == out.folderName);
  check("packageFlags", (src.packageFlags & ~PackageFlags::Compressed) == out.packageFlags);
  check("packageTypeId", src.packageTypeId == out.packageTypeId);
  check("nameCount", src.nameCount == out.nameCount);
  check("nameOffset", src.nameOffset == out.nameOffset);
  check("exportCount", src.exportCount == out.exportCount);
  check("exportOffset", src.exportOffset == out.exportOffset);
  check("importCount", src.importCount == out.importCount);
  check("importOffset", src.importOffset == out.importOffset);
  check("dependencyTableOffset", src.dependencyTableOffset == out.dependencyTableOffset);
  check("importExportGuidsOffset", src.importExportGuidsOffset == out.importExportGuidsOffset);
  check("importGuidCount", src.importGuidCount == out.importGuidCount);
  check("exportGuidCount", src.exportGuidCount == out.exportGuidCount);
  check("thumbnailTableOffset", src.thumbnailTableOffset == out.thumbnailTableOffset);
  check("guid", src.guid == out.guid);
  bool generations = src.generations.size() == out.generations.size();
  for (size_t i = 0; generations && i < src.generations.size(); i++) {
    const Generation &a = src.generations[i], &b = out.generations[i];
    generations = a.exportCount == b.exportCount && a.nameCount == b.nameCount &&
                  a.netObjectCount == b.netObjectCount;
  }
  check("generations", generations);
  check("engineVersion", src.engineVersion == out.engineVersion);
  check("cookerVersion", src.cookerVersion == out.cookerVersion);
  check("build", src.build == out.build);
  check("branch", src.branch == out.branch);
  check("compressionType", out.compressionType == CompressionType::None);
  check("chunks", out.chunks.empty());
  check("packageSource", src.packageSource == out.packageSource);
  check("additionalPackagesToCook",
        src.additionalPackagesToCook == out.additionalPackagesToCook);
  return d;
}

/** Writes {"equal", "bytes"} for one table, and returns whether its bytes are equal. */
bool region(JsonWriter &w, const char *name, std::span<const uint8_t> src, size_t srcStart,
            size_t srcEnd, std::span<const uint8_t> out, size_t outStart, size_t outEnd)
{
  bool equal = srcEnd - srcStart == outEnd - outStart &&
               std::equal(src.begin() + ptrdiff_t(srcStart), src.begin() + ptrdiff_t(srcEnd),
                          out.begin() + ptrdiff_t(outStart));
  w.key(name).beginObject();
  w.key("equal").boolean(equal);
  w.key("bytes").integer(int64_t(srcEnd - srcStart));
  if (!equal) {
    w.key("writtenBytes").integer(int64_t(outEnd - outStart));
  }
  w.endObject();
  return equal;
}

} // namespace

int resave(const Args &args)
{
  if (args.positional.size() != 2) {
    return printError("usage: melevel resave <package> <output package> "
                      "[--game <LE3 game dir>] [--out <file>]");
  }
  auto loaded = loadPackage(args, args.positional[0]);
  if (!loaded.ok()) {
    return printError(loaded.error().message());
  }
  const LoadedPackage &l = loaded.value();
  const Package &src = l.package;
  std::filesystem::path outPath = argPath(args.positional[1]);
  if (std::optional<std::string> why = refuseOutput(outPath, l.path)) {
    return printError(*why);
  }

  auto written = src.writeUncompressed();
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

  // Read back what was written, from the bytes as saved.
  auto reread = Package::read(std::move(bytes), nullptr);
  if (!reread.ok()) {
    return printError(
        Error(reread.error().message()).within("reading back " + args.positional[1]).message());
  }
  const Package &out = reread.value();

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
  w.key("output").beginObject();
  w.key("path").string(args.positional[1]);
  w.key("size").integer(int64_t(outSize));
  w.key("sha256").string(outHash);
  w.endObject();
  w.key("droppedTrailingBytes").integer(int64_t(src.trailingBytes()));

  bool ok = true;
  w.key("checks").beginObject();
  std::vector<std::string> diffs = headerDifferences(src.header, out.header);
  ok = ok && diffs.empty();
  w.key("header").beginObject();
  w.key("equal").boolean(diffs.empty());
  w.key("differences").beginArray();
  for (const std::string &d : diffs) {
    w.string(d);
  }
  w.endArray();
  w.endObject();

  const Layout &a = src.layout, &b = out.layout;
  ok = region(w, "nameTable", src.image, a.nameTableStart, a.nameTableEnd, out.image,
              b.nameTableStart, b.nameTableEnd) && ok;
  ok = region(w, "importTable", src.image, a.importTableStart, a.importTableEnd, out.image,
              b.importTableStart, b.importTableEnd) && ok;
  ok = region(w, "exportTable", src.image, a.exportTableStart, a.exportTableEnd, out.image,
              b.exportTableStart, b.exportTableEnd) && ok;
  ok = region(w, "dependencyTable", src.image, a.dependencyTableStart, a.dependencyTableEnd,
              out.image, b.dependencyTableStart, b.dependencyTableEnd) && ok;

  // Each export's data, by index: the same count, and equal bytes.
  size_t equalData = 0;
  std::vector<size_t> differ;
  size_t n = std::min(src.exports.size(), out.exports.size());
  for (size_t i = 0; i < n; i++) {
    auto x = src.exportData(i), y = out.exportData(i);
    if (x.size() == y.size() && std::equal(x.begin(), x.end(), y.begin())) {
      equalData++;
    }
    else {
      differ.push_back(i + 1);
    }
  }
  bool dataOk = differ.empty() && src.exports.size() == out.exports.size();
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
  w.endObject();
  w.key("ok").boolean(ok);
  w.endObject();

  int code = printResult(args, w.take());
  return ok ? code : 1;
}

} // namespace melevel::cli
