// melevel add-conversation: builds a spec's unvoiced conversation and its start into a copy
// of the host level (app/conversation_writer.h), as add-conversation in me-gamedata-export
// does. The edits run as undoable commands; the level is written uncompressed to the output
// folder. Then the checks: read back against the spec, compared with the host by value
// (app/conversation_check.h), and every command undone and redone. With --like, it is also
// compared with a level that add-conversation built from the same spec.

#include "cli/commands.h"
#include "cli/load.h"

#include "app/conversation_check.h"
#include "app/conversation_spec.h"
#include "app/conversation_writer.h"
#include "level/editor.h"
#include "ue3/compare.h"
#include "ue3/file.h"
#include "ue3/offsets.h"
#include "ue3/package.h"
#include "ue3/schema.h"
#include "ue3/sha256.h"

#include "coredcc/base/json_writer.h"
#include "coredcc/base/runtime.h"

#include <filesystem>
#include <map>
#include <string_view>

namespace melevel::cli {

namespace {

using coredcc::JsonWriter;
using namespace ue3;

void strings(JsonWriter &w, const char *key, const std::vector<std::string> &list)
{
  w.key(key).beginArray();
  for (const std::string &s : list) {
    w.string(s);
  }
  w.endArray();
}

void differences(JsonWriter &w, const char *key, const std::vector<ExportDifference> &list)
{
  w.key(key).beginArray();
  for (const ExportDifference &d : list) {
    w.beginObject();
    w.key("key").string(d.key);
    strings(w, "what", d.what);
    w.endObject();
  }
  w.endArray();
}

/** The class in an export key "path (class)". */
std::string_view keyClass(std::string_view key)
{
  size_t open = key.rfind(" (");
  return open == std::string_view::npos ? "" : key.substr(open + 2, key.size() - open - 3);
}

} // namespace

int addConversation(const Args &args)
{
  if (args.positional.size() != 2) {
    return printError("usage: melevel add-conversation <conversation-spec.json> <output "
                      "folder> [--like <level add-conversation built>] [--game <LE3 game "
                      "dir>] [--out <file>]");
  }
  std::optional<std::filesystem::path> game = gameDir(args);
  if (!game) {
    return printError("add-conversation needs the game folder (--game, or MELEVEL_LE3_DIR)");
  }
  auto specText = readFile(argPath(args.positional[0]));
  if (!specText.ok()) {
    return printError(specText.error().message());
  }
  const std::vector<uint8_t> &st = specText.value();
  auto spec = app::readConversationSpec(std::string_view(
      reinterpret_cast<const char *>(st.data()), st.size()));
  if (!spec.ok()) {
    return printError(Error(spec.error().message()).within(args.positional[0]).message());
  }
  const app::ConversationSpec &s = spec.value();

  std::filesystem::path bioGame = *game / "BioGame";
  auto hostLoaded = loadPackage(args, pathText(bioGame / argPath(s.level)));
  if (!hostLoaded.ok()) {
    return printError(hostLoaded.error().message());
  }
  auto tplLoaded = loadPackage(args, pathText(bioGame / argPath(s.templatePackage)));
  if (!tplLoaded.ok()) {
    return printError(tplLoaded.error().message());
  }
  const LoadedPackage &host = hostLoaded.value();
  std::filesystem::path outPath = argPath(args.positional[1]) / host.path.filename();
  if (std::optional<std::string> why = refuseOutput(outPath, host.path)) {
    return printError(*why);
  }
  auto failed = [&](const Error &e, const char *what) {
    return printError(Error(e.message()).within(what).message());
  };

  Schemas schemas(*game, host.oodle ? &*host.oodle : nullptr);
  auto written = app::writeConversation(s, host.package, tplLoaded.value().package, schemas);
  if (!written.ok()) {
    return failed(written.error(), "building the conversation");
  }
  PackageEdits &edits = written.value().edits;
  size_t names = edits.names.size(), imports = edits.imports.size(),
         exports = edits.exports.size(), replaced = edits.replaced.size();

  // The edits as commands, on a copy of the host.
  Package work = host.package;
  coredcc::Runtime rt;
  level::PackageEditor editor(rt, work);
  if (coredcc::Status st2 = editor.apply(std::move(edits)); !st2.ok()) {
    return printError(st2.message());
  }
  auto offsets = findStoredOffsets(work, schemas);
  if (!offsets.ok()) {
    return failed(offsets.error(), "finding the stored offsets");
  }
  auto bytes = work.writeUncompressed(&offsets.value());
  if (!bytes.ok()) {
    return failed(bytes.error(), "writing the level");
  }
  std::error_code ec;
  std::filesystem::create_directories(outPath.parent_path(), ec);
  if (Status ws = writeFile(outPath, bytes.value()); !ws.ok()) {
    return printError(ws.error().message());
  }
  std::string outHash = hexBytes(sha256(bytes.value()));

  // Read back, and compared with the host: nothing removed, and only the splice changed.
  auto back = Package::read(bytes.value(), nullptr);
  if (!back.ok()) {
    return failed(back.error(), "reading the written level back");
  }
  auto vsHost = comparePackages(host.package, back.value(), schemas);
  if (!vsHost.ok()) {
    return failed(vsHost.error(), "comparing with the host");
  }
  const PackageComparison &h = vsHost.value();
  auto specProblems = app::checkConversation(s, back.value(), schemas);
  if (!specProblems.ok()) {
    return failed(specProblems.error(), "checking the level against the spec");
  }
  auto hostProblems = app::checkHostChanges(s, host.package, h, schemas);
  if (!hostProblems.ok()) {
    return failed(hostProblems.error(), "checking the changes to the host");
  }

  // Undoing every command gives back the host as melevel writes it; redoing, the level.
  int steps = editor.steps(), undone = 0, redone = 0;
  auto write = [&](const Package &p) -> Result<std::vector<uint8_t>> {
    UE3_TRY_ASSIGN(StoredOffsets o, findStoredOffsets(p, schemas));
    return p.writeUncompressed(&o);
  };
  auto hostBytes = write(host.package);
  if (!hostBytes.ok()) {
    return failed(hostBytes.error(), "writing the host");
  }
  while (editor.canUndo() && editor.undo().ok()) {
    undone++;
  }
  auto afterUndo = write(work);
  while (editor.canRedo() && editor.redo().ok()) {
    redone++;
  }
  auto afterRedo = write(work);
  bool undoes = undone == steps && afterUndo.ok() && afterUndo.value() == hostBytes.value();
  bool redoes = redone == steps && afterRedo.ok() && afterRedo.value() == bytes.value();
  std::map<std::string, int64_t> addedByClass;
  for (const std::string &key : h.onlyInB) {
    addedByClass[std::string(keyClass(key))]++;
  }

  std::optional<PackageComparison> vsLike;
  std::optional<LoadedPackage> likeLoaded;
  if (auto likeArg = args.option("like")) {
    auto l = loadPackage(args, *likeArg);
    if (!l.ok()) {
      return printError(l.error().message());
    }
    likeLoaded = std::move(l).value();
    auto c = comparePackages(likeLoaded->package, back.value(), schemas);
    if (!c.ok()) {
      return failed(c.error(), "comparing with the --like level");
    }
    vsLike = std::move(c).value();
  }

  JsonWriter w;
  w.beginObject();
  w.key("tool").string(toolVersion());
  w.key("conversation").string(s.package + "." + s.name);
  w.key("host").beginObject();
  w.key("name").string(pathText(host.path.filename()));
  w.key("sha256").string(host.sha256);
  w.endObject();
  w.key("output").beginObject();
  w.key("path").string(pathText(outPath));
  w.key("size").integer(int64_t(bytes.value().size()));
  w.key("sha256").string(outHash);
  w.endObject();
  w.key("edits").beginObject();
  w.key("names").integer(int64_t(names));
  w.key("imports").integer(int64_t(imports));
  w.key("exports").integer(int64_t(exports));
  w.key("replacedData").integer(int64_t(replaced));
  w.key("commands").integer(steps);
  w.endObject();
  w.key("checks").beginObject();
  strings(w, "spec", specProblems.value());
  strings(w, "host", hostProblems.value());
  w.key("undoGivesHost").boolean(undoes);
  w.key("redoGivesLevel").boolean(redoes);
  w.endObject();
  w.key("againstHost").beginObject();
  w.key("added").beginObject();
  for (const auto &[cls, n] : addedByClass) {
    w.key(cls).integer(n);
  }
  w.endObject();
  strings(w, "importsAdded", h.importsOnlyInB);
  strings(w, "removed", h.onlyInA);
  strings(w, "importsRemoved", h.importsOnlyInA);
  differences(w, "changed", h.differ);
  w.endObject();
  if (vsLike) {
    w.key("againstLike").beginObject();
    w.key("sha256").string(likeLoaded->sha256);
    w.key("paired").integer(int64_t(vsLike->paired));
    w.key("equal").integer(int64_t(vsLike->equal));
    strings(w, "onlyInLike", vsLike->onlyInA);
    strings(w, "onlyInOurs", vsLike->onlyInB);
    strings(w, "importsOnlyInLike", vsLike->importsOnlyInA);
    strings(w, "importsOnlyInOurs", vsLike->importsOnlyInB);
    differences(w, "differ", vsLike->differ);
    w.endObject();
  }
  // A level that fails a check stays in the output folder, for inspection; the exit says so.
  bool ok = specProblems.value().empty() && hostProblems.value().empty() && undoes && redoes;
  w.key("ok").boolean(ok);
  w.endObject();
  int code = printResult(args, w.take());
  return ok ? code : 1;
}

} // namespace melevel::cli
