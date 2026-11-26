// melevel dump: a package's header, layout and tables as JSON. Keys and formats follow
// me-gamedata-export's dump command wherever both have a field, so the two diff directly.

#include "cli/commands.h"
#include "cli/dump_properties.h"

#include "ue3/file.h"
#include "ue3/oodle.h"
#include "ue3/package.h"
#include "ue3/schema.h"
#include "ue3/sha256.h"

#include "coredcc/base/json_writer.h"

#include <optional>

namespace melevel::cli {

namespace {

using coredcc::JsonWriter;
using namespace ue3;

void guidValue(JsonWriter &w, const std::array<uint8_t, 16> &g) { w.string(hexBytes(g)); }

void header(JsonWriter &w, const Header &h)
{
  w.key("header").beginObject();
  w.key("tag").string(hex(h.tag, 8));
  w.key("fileVersion").integer(h.fileVersion);
  w.key("licenseeVersion").integer(h.licenseeVersion);
  w.key("headerSize").integer(h.headerSize);
  w.key("folderName").string(h.folderName.text);
  w.key("folderNameUtf16").boolean(h.folderName.utf16);
  w.key("packageFlags").string(hex(h.packageFlags, 8));
  if (h.packageTypeId) {
    w.key("packageTypeId").integer(*h.packageTypeId);
  }
  w.key("nameCount").integer(h.nameCount);
  w.key("nameOffset").integer(h.nameOffset);
  w.key("exportCount").integer(h.exportCount);
  w.key("exportOffset").integer(h.exportOffset);
  w.key("importCount").integer(h.importCount);
  w.key("importOffset").integer(h.importOffset);
  w.key("dependencyTableOffset").integer(h.dependencyTableOffset);
  w.key("importExportGuidsOffset").integer(h.importExportGuidsOffset);
  w.key("importGuidCount").integer(h.importGuidCount);
  w.key("exportGuidCount").integer(h.exportGuidCount);
  w.key("thumbnailTableOffset").integer(h.thumbnailTableOffset);
  w.key("guid");
  guidValue(w, h.guid);
  w.key("generations").beginArray();
  for (const Generation &g : h.generations) {
    w.beginObject();
    w.key("exportCount").integer(g.exportCount);
    w.key("nameCount").integer(g.nameCount);
    w.key("netObjectCount").integer(g.netObjectCount);
    w.endObject();
  }
  w.endArray();
  w.key("engineVersion").integer(h.engineVersion);
  w.key("cookerVersion").integer(h.cookerVersion);
  w.key("build").integer(h.build);
  w.key("branch").integer(h.branch);
  w.key("compressionInfoAt").integer(int64_t(h.compressionInfoAt));
  w.key("compressionType").integer(h.compressionType);
  w.key("compressed").boolean(h.compressed());
  w.key("chunks").beginArray();
  for (const Chunk &c : h.chunks) {
    w.beginObject();
    w.key("uncompressedOffset").integer(c.uncompressedOffset);
    w.key("uncompressedSize").integer(c.uncompressedSize);
    w.key("compressedOffset").integer(c.compressedOffset);
    w.key("compressedSize").integer(c.compressedSize);
    w.key("magic").string(hex(c.magic, 8));
    w.key("blockSize").integer(c.blockSize);
    w.key("headerCompressedSize").integer(c.headerCompressedSize);
    w.key("headerUncompressedSize").integer(c.headerUncompressedSize);
    w.key("blocks").beginArray();
    for (const ChunkBlock &b : c.blocks) {
      w.beginArray().integer(b.compressedSize).integer(b.uncompressedSize).endArray();
    }
    w.endArray();
    w.endObject();
  }
  w.endArray();
  w.key("packageSource").string(hex(h.packageSource, 8));
  w.key("additionalPackagesToCook").beginArray();
  for (const FString &s : h.additionalPackagesToCook) {
    w.string(s.text);
  }
  w.endArray();
  w.key("headerEnd").integer(int64_t(h.end));
  w.endObject();
}

void layout(JsonWriter &w, const Package &p)
{
  const Layout &l = p.layout;
  w.key("layout").beginObject();
  w.key("uncompressedSize").integer(int64_t(l.imageSize));
  w.key("nameTableStart").integer(int64_t(l.nameTableStart));
  w.key("nameTableEnd").integer(int64_t(l.nameTableEnd));
  w.key("importTableStart").integer(int64_t(l.importTableStart));
  w.key("importTableEnd").integer(int64_t(l.importTableEnd));
  w.key("exportTableStart").integer(int64_t(l.exportTableStart));
  w.key("exportTableEnd").integer(int64_t(l.exportTableEnd));
  w.key("dependencyTableStart").integer(int64_t(l.dependencyTableStart));
  w.key("dependencyTableEnd").integer(int64_t(l.dependencyTableEnd));
  w.key("dependencies").beginObject();
  w.key("entriesRead").integer(int64_t(l.dependencies.size()));
  w.key("nonEmpty").beginArray();
  for (size_t i = 0; i < l.dependencies.size(); i++) {
    if (!l.dependencies[i].empty()) {
      w.integer(int64_t(i + 1));
    }
  }
  w.endArray();
  w.endObject();
  w.endObject();
}

void names(JsonWriter &w, const Package &p)
{
  w.key("names").beginArray();
  for (size_t i = 0; i < p.names.size(); i++) {
    w.beginObject();
    w.key("index").integer(int64_t(i));
    w.key("name").string(p.names[i].text);
    w.key("utf16").boolean(p.names[i].utf16);
    w.endObject();
  }
  w.endArray();
}

void imports(JsonWriter &w, const Package &p)
{
  w.key("imports").beginArray();
  for (size_t i = 0; i < p.imports.size(); i++) {
    const ImportEntry &e = p.imports[i];
    ObjectIndex index = -int32_t(i) - 1;
    w.beginObject();
    w.key("index").integer(index);
    w.key("classPackage").string(p.nameText(e.classPackage));
    w.key("class").string(p.nameText(e.className));
    w.key("outer").integer(e.outer);
    w.key("name").string(p.names[size_t(e.name.index)].text);
    w.key("number").integer(e.name.number);
    w.key("path").string(p.objectPath(index));
    w.key("raw").beginArray();
    for (int32_t v : {e.classPackage.index, e.classPackage.number, e.className.index,
                      e.className.number, e.outer, e.name.index, e.name.number}) {
      w.integer(v);
    }
    w.endArray();
    w.endObject();
  }
  w.endArray();
}

void exports(JsonWriter &w, const Package &p, Schemas *schemas)
{
  w.key("exports").beginArray();
  for (size_t i = 0; i < p.exports.size(); i++) {
    const ExportEntry &e = p.exports[i];
    w.beginObject();
    w.key("entry").beginObject();
    w.key("index").integer(int64_t(i + 1));
    w.key("tableAt").integer(int64_t(e.tableAt));
    w.key("path").string(p.objectPath(ObjectIndex(i + 1)));
    w.key("class").integer(e.classIndex);
    w.key("className").string(p.className(e.classIndex));
    w.key("superclass").integer(e.superIndex);
    w.key("outer").integer(e.outer);
    w.key("archetype").integer(e.archetype);
    w.key("nameIndex").integer(e.name.index);
    w.key("name").string(p.names[size_t(e.name.index)].text);
    w.key("number").integer(e.name.number);
    w.key("objectFlags").string(hex(e.objectFlags, 16));
    w.key("exportFlags").string(hex(e.exportFlags, 8));
    w.key("dataOffset").integer(e.dataOffset);
    w.key("dataSize").integer(e.dataSize);
    w.key("generationNetObjectCounts").beginArray();
    for (int32_t c : e.generationNetObjectCounts) {
      w.integer(c);
    }
    w.endArray();
    w.key("packageGuid");
    guidValue(w, e.packageGuid);
    w.key("packageFlags").string(hex(e.packageFlags, 8));
    w.key("sha256").string(hexBytes(sha256(p.exportData(i))));
    w.endObject();
    if (schemas) {
      writeExportProperties(w, p, i, *schemas);
    }
    w.endObject();
  }
  w.endArray();
}

} // namespace

int dump(const Args &args)
{
  if (args.positional.size() != 1) {
    return printError("usage: melevel dump <package> [--game <LE3 game dir>] [--out <file>]");
  }
  std::filesystem::path path = std::filesystem::path(
      std::u8string(args.positional[0].begin(), args.positional[0].end()));
  auto file = readFile(path);
  if (!file.ok()) {
    return printError(file.error().message());
  }
  std::vector<uint8_t> bytes = std::move(file).value();
  std::string fileHash = hexBytes(sha256(bytes));
  size_t fileSize = bytes.size();

  std::optional<Oodle> oodle;
  std::optional<std::filesystem::path> game = gameDir(args);
  if (game) {
    auto loaded = Oodle::load(Oodle::dllIn(*game));
    if (!loaded.ok()) {
      return printError(loaded.error().message());
    }
    oodle = std::move(loaded).value();
  }
  auto package = Package::read(std::move(bytes), oodle ? &*oodle : nullptr);
  if (!package.ok()) {
    std::string message = package.error().message();
    if (!oodle) {
      message += " (a compressed package needs --game, or MELEVEL_LE3_DIR, for Oodle)";
    }
    return printError(Error(message).within(args.positional[0]).message());
  }
  const Package &p = package.value();
  // Properties need the script packages' schemas, so the game folder.
  std::optional<Schemas> schemas;
  if (game) {
    schemas.emplace(*game, &*oodle);
  }

  JsonWriter w;
  w.beginObject();
  w.key("tool").string(toolVersion());
  w.key("file").beginObject();
  w.key("name").string(pathText(path.filename()));
  w.key("size").integer(int64_t(fileSize));
  w.key("sha256").string(fileHash);
  w.endObject();
  w.key("game").string("LE3");
  header(w, p.header);
  layout(w, p);
  names(w, p);
  imports(w, p);
  exports(w, p, schemas ? &*schemas : nullptr);
  w.endObject();
  return printResult(args, w.take());
}

} // namespace melevel::cli
