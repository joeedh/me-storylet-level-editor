// melevel replay: rebuilds a package from the one it was built from, through undoable
// edits. It finds the edits between the two (ue3/package_diff.h), runs each as a coredcc
// command (level/editor.h), and writes the result. Then it checks three files against
// melevel's resaves: the edited package must be the built one; with every edit undone,
// the source; and with every edit redone, the built one again.

#include "cli/commands.h"
#include "cli/load.h"

#include "level/editor.h"
#include "ue3/file.h"
#include "ue3/offsets.h"
#include "ue3/package.h"
#include "ue3/package_diff.h"
#include "ue3/schema.h"
#include "ue3/sha256.h"

#include "coredcc/base/json_writer.h"
#include "coredcc/base/runtime.h"

#include <algorithm>

namespace melevel::cli {

namespace {

using coredcc::JsonWriter;
using namespace ue3;

/** The package as melevel writes it, with its stored offsets set. */
Result<std::vector<uint8_t>> write(const Package &p, Schemas &schemas)
{
  UE3_TRY_ASSIGN(StoredOffsets offsets, findStoredOffsets(p, schemas));
  return p.writeUncompressed(&offsets);
}

/** Writes {"equal", "bytes", ...}: whether `got` is `want`, and if not, where it differs. */
bool compare(JsonWriter &w, const char *name, const std::vector<uint8_t> &want,
             const std::vector<uint8_t> &got)
{
  bool equal = want == got;
  w.key(name).beginObject();
  w.key("equal").boolean(equal);
  w.key("bytes").integer(int64_t(want.size()));
  if (!equal) {
    w.key("writtenBytes").integer(int64_t(got.size()));
    auto diff = std::mismatch(want.begin(), want.end(), got.begin(), got.end());
    w.key("firstDifference").integer(int64_t(diff.first - want.begin()));
  }
  w.endObject();
  return equal;
}

void fileInfo(JsonWriter &w, const char *key, const LoadedPackage &l)
{
  w.key(key).beginObject();
  w.key("name").string(pathText(l.path.filename()));
  w.key("size").integer(int64_t(l.fileSize));
  w.key("sha256").string(l.sha256);
  w.endObject();
}

} // namespace

int replay(const Args &args)
{
  if (args.positional.size() != 3) {
    return printError("usage: melevel replay <source package> <built package> <output "
                      "package> [--game <LE3 game dir>] [--out <file>]");
  }
  auto fromLoaded = loadPackage(args, args.positional[0]);
  if (!fromLoaded.ok()) {
    return printError(fromLoaded.error().message());
  }
  auto toLoaded = loadPackage(args, args.positional[1]);
  if (!toLoaded.ok()) {
    return printError(toLoaded.error().message());
  }
  const LoadedPackage &a = fromLoaded.value(), &b = toLoaded.value();
  if (!a.game) {
    return printError("replay needs the game folder (--game, or MELEVEL_LE3_DIR), whose "
                      "script packages say where each export's properties end");
  }
  std::filesystem::path outPath = argPath(args.positional[2]);
  for (const LoadedPackage *l : {&a, &b}) {
    if (std::optional<std::string> why = refuseOutput(outPath, l->path)) {
      return printError(*why);
    }
  }
  auto failed = [&](const Error &e, const char *what) {
    return printError(Error(e.message()).within(what).message());
  };

  Schemas schemas(*a.game, a.oodle ? &*a.oodle : nullptr);
  auto fromOffsets = findStoredOffsets(a.package, schemas);
  if (!fromOffsets.ok()) {
    return failed(fromOffsets.error(), "the source package");
  }
  auto edits = diffPackages(a.package, b.package, fromOffsets.value());
  if (!edits.ok()) {
    return failed(edits.error(), "comparing the packages");
  }
  auto source = a.package.writeUncompressed(&fromOffsets.value());
  if (!source.ok()) {
    return failed(source.error(), "writing the source package");
  }
  auto built = write(b.package, schemas);
  if (!built.ok()) {
    return failed(built.error(), "writing the built package");
  }

  // Run the edits as commands on a copy of the source.
  Package work = a.package;
  coredcc::Runtime rt;
  level::PackageEditor editor(rt, work);
  std::string editError;
  auto note = [&](coredcc::Status s, const std::string &what) {
    if (!s.ok() && editError.empty()) {
      editError = what + ": " + s.message();
    }
  };
  PackageEdits &e = edits.value();
  for (const FString &n : e.names) {
    note(editor.addName(n), "adding name " + n.text);
  }
  for (const ImportEntry &im : e.imports) {
    note(editor.addImport(im), "adding an import");
  }
  for (PackageEdits::AddedExport &x : e.exports) {
    note(editor.addExport(x.entry, std::move(x.data)),
         "adding export " + std::to_string(work.exports.size() + 1));
  }
  for (PackageEdits::ReplacedData &r : e.replaced) {
    note(editor.replaceExportData(r.index, std::move(r.data)),
         "replacing export " + std::to_string(r.index + 1) + "'s data");
  }
  if (!editError.empty()) {
    return printError(editError);
  }
  int steps = editor.steps();
  uint64_t memoryUsed = editor.memoryUsed();

  auto edited = write(work, schemas);
  if (!edited.ok()) {
    return failed(edited.error(), "writing the edited package");
  }
  std::string outHash = hexBytes(sha256(edited.value()));
  if (Status s = writeFile(outPath, edited.value()); !s.ok()) {
    return printError(s.error().message());
  }

  int undone = 0, redone = 0;
  while (editor.canUndo() && editor.undo().ok()) {
    undone++;
  }
  auto afterUndo = write(work, schemas);
  if (!afterUndo.ok()) {
    return failed(afterUndo.error(), "writing the package with every edit undone");
  }
  while (editor.canRedo() && editor.redo().ok()) {
    redone++;
  }
  auto afterRedo = write(work, schemas);
  if (!afterRedo.ok()) {
    return failed(afterRedo.error(), "writing the package with every edit redone");
  }

  JsonWriter w;
  w.beginObject();
  w.key("tool").string(toolVersion());
  fileInfo(w, "source", a);
  fileInfo(w, "built", b);
  w.key("edits").beginObject();
  w.key("names").integer(int64_t(e.names.size()));
  w.key("imports").integer(int64_t(e.imports.size()));
  w.key("exports").integer(int64_t(e.exports.size()));
  w.key("replacedData").beginArray();
  for (const PackageEdits::ReplacedData &r : e.replaced) {
    w.integer(int64_t(r.index + 1));
  }
  w.endArray();
  w.endObject();
  w.key("history").beginObject();
  w.key("steps").integer(steps);
  w.key("memoryUsed").integer(int64_t(memoryUsed));
  w.key("undone").integer(undone);
  w.key("redone").integer(redone);
  w.endObject();
  w.key("output").beginObject();
  w.key("path").string(args.positional[2]);
  w.key("size").integer(int64_t(edited.value().size()));
  w.key("sha256").string(outHash);
  w.endObject();

  bool ok = undone == steps && redone == steps;
  w.key("checks").beginObject();
  ok = compare(w, "edited", built.value(), edited.value()) && ok;
  ok = compare(w, "undone", source.value(), afterUndo.value()) && ok;
  ok = compare(w, "redone", built.value(), afterRedo.value()) && ok;
  w.endObject();
  w.key("ok").boolean(ok);
  w.endObject();

  int code = printResult(args, w.take());
  return ok ? code : 1;
}

} // namespace melevel::cli
