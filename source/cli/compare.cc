// melevel compare: two packages by value (ue3/compare.h). Exports and imports are paired by
// path and class; each pair's entry, properties and binary data are compared, the
// properties in any order and with object references by path.

#include "cli/commands.h"
#include "cli/load.h"

#include "ue3/compare.h"
#include "ue3/file.h"
#include "ue3/schema.h"

#include "coredcc/base/json_writer.h"

namespace melevel::cli {

namespace {

void fileInfo(coredcc::JsonWriter &w, const char *key, const LoadedPackage &l)
{
  w.key(key).beginObject();
  w.key("name").string(ue3::pathText(l.path.filename()));
  w.key("size").integer(int64_t(l.fileSize));
  w.key("sha256").string(l.sha256);
  w.endObject();
}

void strings(coredcc::JsonWriter &w, const char *key, const std::vector<std::string> &list)
{
  w.key(key).beginArray();
  for (const std::string &s : list) {
    w.string(s);
  }
  w.endArray();
}

} // namespace

int compare(const Args &args)
{
  using namespace ue3;
  if (args.positional.size() != 2) {
    return printError("usage: melevel compare <package> <package> [--game <LE3 game dir>] "
                      "[--out <file>]");
  }
  auto la = loadPackage(args, args.positional[0]);
  if (!la.ok()) {
    return printError(la.error().message());
  }
  auto lb = loadPackage(args, args.positional[1]);
  if (!lb.ok()) {
    return printError(lb.error().message());
  }
  const LoadedPackage &a = la.value(), &b = lb.value();
  if (!a.game) {
    return printError("compare needs the game folder (--game, or MELEVEL_LE3_DIR), whose "
                      "script packages hold the schemas");
  }
  Schemas schemas(*a.game, a.oodle ? &*a.oodle : nullptr);
  auto result = comparePackages(a.package, b.package, schemas);
  if (!result.ok()) {
    return printError(result.error().message());
  }
  const PackageComparison &c = result.value();

  coredcc::JsonWriter w;
  w.beginObject();
  w.key("tool").string(toolVersion());
  fileInfo(w, "a", a);
  fileInfo(w, "b", b);
  w.key("paired").integer(int64_t(c.paired));
  w.key("equal").integer(int64_t(c.equal));
  strings(w, "onlyInA", c.onlyInA);
  strings(w, "onlyInB", c.onlyInB);
  w.key("differ").beginArray();
  for (const ExportDifference &d : c.differ) {
    w.beginObject();
    w.key("key").string(d.key);
    w.key("a").integer(int64_t(d.a + 1));
    w.key("b").integer(int64_t(d.b + 1));
    strings(w, "what", d.what);
    w.endObject();
  }
  w.endArray();
  strings(w, "importsOnlyInA", c.importsOnlyInA);
  strings(w, "importsOnlyInB", c.importsOnlyInB);
  w.key("same").boolean(c.onlyInA.empty() && c.onlyInB.empty() && c.differ.empty() &&
                        c.importsOnlyInA.empty() && c.importsOnlyInB.empty());
  w.endObject();
  return printResult(args, w.take());
}

} // namespace melevel::cli
