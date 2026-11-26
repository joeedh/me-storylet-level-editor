// melevel offsets: the file offsets stored in a package's export data (ue3/offsets.h),
// export by export, with whether each points where it should.

#include "cli/commands.h"
#include "cli/load.h"

#include "ue3/file.h"
#include "ue3/offsets.h"
#include "ue3/package.h"
#include "ue3/schema.h"

#include "coredcc/base/json_writer.h"

#include <cstring>
#include <map>

namespace melevel::cli {

int offsets(const Args &args)
{
  using namespace ue3;
  if (args.positional.size() != 1) {
    return printError("usage: melevel offsets <package> [--game <LE3 game dir>] "
                      "[--out <file>]");
  }
  auto loaded = loadPackage(args, args.positional[0]);
  if (!loaded.ok()) {
    return printError(loaded.error().message());
  }
  const LoadedPackage &l = loaded.value();
  if (!l.game) {
    return printError("offsets needs the game folder (--game, or MELEVEL_LE3_DIR), whose "
                      "script packages say where each export's properties end");
  }
  const Package &p = l.package;
  Schemas schemas(*l.game, l.oodle ? &*l.oodle : nullptr);
  auto found = findStoredOffsets(p, schemas);
  if (!found.ok()) {
    return printError(Error(found.error().message()).within(args.positional[0]).message());
  }
  const StoredOffsets &offsets = found.value();

  std::map<std::string, int64_t> byKind;
  for (const auto &list : offsets.exports) {
    for (const StoredOffset &o : list) {
      byKind[offsetKindName(o.kind)]++;
    }
  }

  coredcc::JsonWriter w;
  w.beginObject();
  w.key("tool").string(toolVersion());
  w.key("file").beginObject();
  w.key("name").string(pathText(l.path.filename()));
  w.key("size").integer(int64_t(l.fileSize));
  w.key("sha256").string(l.sha256);
  w.endObject();
  w.key("found").integer(int64_t(offsets.count()));
  w.key("stale").integer(int64_t(offsets.stale(p)));
  w.key("byKind").beginObject();
  for (const auto &[kind, n] : byKind) {
    w.key(kind).integer(n);
  }
  w.endObject();
  // Only the exports that store offsets.
  w.key("exports").beginArray();
  for (size_t i = 0; i < offsets.exports.size(); i++) {
    if (offsets.exports[i].empty()) {
      continue;
    }
    const ExportEntry &e = p.exports[i];
    auto data = p.exportData(i);
    w.beginObject();
    w.key("index").integer(int64_t(i + 1));
    w.key("path").string(p.objectPath(ObjectIndex(i + 1)));
    w.key("className").string(p.className(e.classIndex));
    w.key("dataOffset").integer(e.dataOffset);
    w.key("offsets").beginArray();
    for (const StoredOffset &o : offsets.exports[i]) {
      int32_t value = 0;
      std::memcpy(&value, data.data() + o.at, 4);
      w.beginObject();
      w.key("at").integer(o.at);
      w.key("kind").string(offsetKindName(o.kind));
      w.key("target").integer(o.target);
      w.key("value").integer(value);
      w.endObject();
    }
    w.endArray();
    w.endObject();
  }
  w.endArray();
  w.endObject();
  return printResult(args, w.take());
}

} // namespace melevel::cli
