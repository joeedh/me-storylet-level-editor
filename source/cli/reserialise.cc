// melevel reserialise: reads every export's tagged properties and writes them again from
// the schemas (ue3/property_writer.h), comparing the bytes with the export's own. Where
// they differ, the written data is read back: an export whose values are the same, in
// another order, is "reordered" (LEC writes properties in the order they were set). With
// --built, it also names the classes a builder created or changed in the built package,
// and says whether every export of those classes here came out byte-equal.
//
// A property the class's schema lacks can't be written. LEC writes some (the editor-only
// SequenceObject.ObjName, which cooking strips from the schema): such an export is written
// without them and compared by value, and the extras are listed by name.

#include "cli/commands.h"
#include "cli/load.h"

#include "ue3/compare.h"
#include "ue3/file.h"
#include "ue3/offsets.h"
#include "ue3/package.h"
#include "ue3/package_diff.h"
#include "ue3/properties.h"
#include "ue3/property_writer.h"
#include "ue3/schema.h"

#include "coredcc/base/json_writer.h"

#include <algorithm>
#include <map>
#include <set>

namespace melevel::cli {

namespace {

using coredcc::JsonWriter;
using namespace ue3;

/** Mismatches listed per class; the rest are only counted. */
constexpr size_t kListed = 5;

struct Mismatch {
  size_t index = 0;
  std::string why;
  /** Where the bytes first differ in the export's data, and the property there. */
  int64_t at = -1;
  std::string property;
  /** The bytes from a little before `at`, in the export and as written. */
  std::string want, got;
};

struct ClassResult {
  int64_t exports = 0;
  int64_t equal = 0;
  int64_t reordered = 0;
  int64_t withExtras = 0;
  int64_t unread = 0;
  std::vector<Mismatch> mismatches;
};

/** `n` bytes of `b` from `at`, as hex. */
std::string hex(std::span<const uint8_t> b, size_t at, size_t n)
{
  static const char kDigits[] = "0123456789abcdef";
  std::string out;
  for (size_t k = at; k < b.size() && k < at + n; k++) {
    out += kDigits[b[k] >> 4];
    out += kDigits[b[k] & 15];
  }
  return out;
}

/** The top-level property whose bytes hold `at`, or "" if it is before or after the list. */
std::string propertyAt(const ExportProperties &read, size_t at)
{
  std::string name;
  if (at < read.start || at >= read.end) {
    return name;
  }
  for (const Property &prop : read.props) {
    if (prop.at <= at) {
      name = prop.name;
    }
  }
  return name;
}

/** The classes of exports that `built` adds to `host`, or whose data it replaces. */
Result<std::set<std::string>> builderClasses(const Package &host, const Package &built,
                                             Schemas &schemas)
{
  UE3_TRY_ASSIGN(StoredOffsets offsets, findStoredOffsets(host, schemas));
  UE3_TRY_ASSIGN(PackageEdits edits, diffPackages(host, built, offsets));
  std::set<std::string> classes;
  for (const auto &added : edits.exports) {
    classes.insert(built.className(added.entry.classIndex));
  }
  for (const auto &replaced : edits.replaced) {
    classes.insert(host.className(host.exports[replaced.index].classIndex));
  }
  return classes;
}

} // namespace

int reserialise(const Args &args)
{
  if (args.positional.size() != 1) {
    return printError("usage: melevel reserialise <package> [--built <package built from "
                      "it>] [--game <LE3 game dir>] [--out <file>]");
  }
  auto loaded = loadPackage(args, args.positional[0]);
  if (!loaded.ok()) {
    return printError(loaded.error().message());
  }
  const LoadedPackage &l = loaded.value();
  if (!l.game) {
    return printError("reserialise needs the game folder (--game, or MELEVEL_LE3_DIR), "
                      "whose script packages hold the schemas");
  }
  const Package &p = l.package;
  Schemas schemas(*l.game, l.oodle ? &*l.oodle : nullptr);

  std::optional<std::set<std::string>> required;
  if (auto builtArg = args.option("built")) {
    auto built = loadPackage(args, *builtArg);
    if (!built.ok()) {
      return printError(built.error().message());
    }
    auto classes = builderClasses(p, built.value().package, schemas);
    if (!classes.ok()) {
      return printError(Error(classes.error().message()).within(*builtArg).message());
    }
    required = std::move(classes).value();
  }

  NameIndex names(p);
  // Written data is read back from this copy.
  Package work = p;
  std::map<std::string, ClassResult> byClass;
  int64_t classExports = 0, equal = 0, reordered = 0, withExtras = 0, written = 0, unread = 0;
  // "Class.Property" for properties the schema lacks, and how many exports hold each.
  std::map<std::string, int64_t> extras;
  for (size_t i = 0; i < p.exports.size(); i++) {
    if (p.exports[i].classIndex == 0) {
      classExports++;
      continue;
    }
    ClassResult &c = byClass[p.className(p.exports[i].classIndex)];
    c.exports++;
    auto read = readExportProperties(p, i, schemas);
    if (!read.ok()) {
      // The reader's own gaps are its test's business (le3_reader_matches_lec).
      c.unread++;
      unread++;
      continue;
    }
    written++;
    // The properties to write: all, unless the schema lacks some.
    std::vector<Property> values;
    std::vector<std::string> lacking;
    auto def = schemas.classOfExport(p, i);
    for (const Property &prop : read.value().props) {
      if (def.ok() && !def.value()->nativeOnly && prop.type != "None" &&
          !def.value()->find(prop.name)) {
        lacking.push_back(p.className(p.exports[i].classIndex) + "." + prop.name);
      }
      else {
        values.push_back(prop);
      }
    }
    auto out = writeExportProperties(p, i, schemas, names, read.value(), values);
    auto data = p.exportData(i);
    Mismatch m;
    m.index = i;
    if (!out.ok()) {
      m.why = out.error().message();
    }
    else if (!lacking.empty() ||
             !std::equal(data.begin(), data.end(), out.value().begin(), out.value().end())) {
      Package::DataState old = work.replaceExportData(i, out.value());
      auto back = readExportProperties(work, i, schemas);
      std::string where;
      bool same = back.ok() && sameValues(values, back.value().props, &where);
      work.restoreExportData(i, std::move(old));
      if (same && !lacking.empty()) {
        c.withExtras++;
        withExtras++;
        for (const std::string &name : lacking) {
          extras[name]++;
        }
        continue;
      }
      if (same) {
        c.reordered++;
        reordered++;
        continue;
      }
      auto diff = std::mismatch(data.begin(), data.end(), out.value().begin(),
                                out.value().end());
      m.at = int64_t(diff.first - data.begin());
      m.property = propertyAt(read.value(), size_t(m.at));
      size_t from = size_t(m.at) < 8 ? 0 : size_t(m.at) - 8;
      m.want = hex(data, from, 32);
      m.got = hex(out.value(), from, 32);
      m.why = !back.ok() ? "the written data doesn't read back: " + back.error().message()
                         : "the values differ at " + (where.empty() ? "?" : where);
    }
    else {
      c.equal++;
      equal++;
      continue;
    }
    if (c.mismatches.size() < kListed) {
      c.mismatches.push_back(std::move(m));
    }
  }

  bool requiredEqual = true;
  if (required) {
    for (const std::string &name : *required) {
      auto it = byClass.find(name);
      if (it != byClass.end() && it->second.equal != it->second.exports) {
        requiredEqual = false;
      }
    }
  }

  JsonWriter w;
  w.beginObject();
  w.key("tool").string(toolVersion());
  w.key("file").beginObject();
  w.key("name").string(pathText(l.path.filename()));
  w.key("size").integer(int64_t(l.fileSize));
  w.key("sha256").string(l.sha256);
  w.endObject();
  w.key("exports").integer(int64_t(p.exports.size()));
  w.key("classExports").integer(classExports);
  w.key("unread").integer(unread);
  w.key("written").integer(written);
  w.key("equal").integer(equal);
  w.key("reordered").integer(reordered);
  w.key("withExtras").integer(withExtras);
  w.key("extraProperties").beginObject();
  for (const auto &[name, n] : extras) {
    w.key(name).integer(n);
  }
  w.endObject();
  w.key("classes").beginObject();
  for (const auto &[name, c] : byClass) {
    w.key(name).beginObject();
    w.key("exports").integer(c.exports);
    w.key("equal").integer(c.equal);
    if (c.reordered) {
      w.key("reordered").integer(c.reordered);
    }
    if (c.withExtras) {
      w.key("withExtras").integer(c.withExtras);
    }
    if (c.unread) {
      w.key("unread").integer(c.unread);
    }
    if (!c.mismatches.empty()) {
      w.key("mismatches").beginArray();
      for (const Mismatch &m : c.mismatches) {
        w.beginObject();
        w.key("index").integer(int64_t(m.index + 1));
        w.key("path").string(p.objectPath(ObjectIndex(m.index + 1)));
        w.key("why").string(m.why);
        if (m.at >= 0) {
          w.key("at").integer(m.at);
          w.key("property").string(m.property);
          w.key("want").string(m.want);
          w.key("got").string(m.got);
        }
        w.endObject();
      }
      w.endArray();
    }
    w.endObject();
  }
  w.endObject();
  if (required) {
    w.key("builderClasses").beginArray();
    for (const std::string &name : *required) {
      w.string(name);
    }
    w.endArray();
    w.key("builderClassesEqual").boolean(requiredEqual);
  }
  w.key("ok").boolean(equal + reordered + withExtras == written && requiredEqual);
  w.endObject();
  return printResult(args, w.take());
}

} // namespace melevel::cli
