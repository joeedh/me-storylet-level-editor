// melevel build-conversations: builds a conversation-graph.json (app/conversation_graph.h).
// Each level is loaded once, every conversation in it is written as undoable commands, and
// the level is written once, uncompressed, to the output folder. Where two conversations'
// starts splice in at the same place, the earlier in the file is tried first (see `order`).
// Then the checks: each conversation against its graph, on the level as it stood after
// it; the level read back against the one in memory; the host's changes, which must each
// be one some conversation makes; and every command undone and redone.
//
// A level's voice speakers (app/voice_speakers.h) are added first, once for all its
// conversations, and checked on the finished level.
//
// `--probe <file>` adds settings for single nodes that the graph doesn't have
// (app/conversation_probe.h). The output lists them, so a probe level can't pass for a
// plain one. Lines the probe gives audio (app/voice_audio.h) have their WEMs in one AFC per
// level, written beside it, and are checked through to its bytes.

#include "cli/commands.h"
#include "cli/load.h"
#include "cli/report.h"

#include "app/conversation_check.h"
#include "app/conversation_graph.h"
#include "app/conversation_probe.h"
#include "app/conversation_writer.h"
#include "app/voice_audio.h"
#include "app/voice_camera.h"
#include "app/voice_speakers.h"
#include "level/editor.h"
#include "ue3/compare.h"
#include "ue3/file.h"
#include "ue3/offsets.h"
#include "ue3/package.h"
#include "ue3/schema.h"
#include "ue3/sha256.h"

#include "coredcc/base/json_writer.h"
#include "coredcc/base/runtime.h"

#include <algorithm>
#include <filesystem>
#include <map>

namespace melevel::cli {

namespace {

using coredcc::JsonWriter;
using namespace ue3;

struct BuiltConversation {
  std::string name;
  size_t names = 0, imports = 0, exports = 0, replaced = 0;
  std::vector<std::string> problems;
  /** The probe's settings, as `node <id>: key=value`. */
  std::vector<std::string> probed;
  /** The camera chosen for each voice line, or none and why. */
  std::vector<app::VoiceCamera> cameras;
  /** The lines with audio. */
  app::ConversationAudio audio;
};

/** One level built, checked and written; `ok` if every check passed. */
struct BuiltLevel {
  std::string level, path, sha256;
  size_t size = 0;
  /** The AFC, if any line has new audio. */
  std::string afcPath, afcSha256;
  size_t afcSize = 0;
  std::vector<BuiltConversation> conversations;
  std::vector<std::string> host, readBack, priority;
  std::vector<app::VoiceActor> voices;
  std::vector<std::string> voiceProblems;
  size_t voiceExports = 0;
  int commands = 0;
  bool undoes = false, redoes = false;
  bool ok() const
  {
    bool convs = std::all_of(conversations.begin(), conversations.end(),
                             [](const BuiltConversation &c) { return c.problems.empty(); });
    return convs && host.empty() && readBack.empty() && priority.empty() &&
           voiceProblems.empty() && undoes && redoes;
  }
};

/** The problems every one of `lists` reports: a change is allowed if any allows it. */
std::vector<std::string> common(const std::vector<std::vector<std::string>> &lists)
{
  std::vector<std::string> out = lists.empty() ? std::vector<std::string>{} : lists[0];
  for (size_t i = 1; i < lists.size(); i++) {
    std::erase_if(out, [&](const std::string &p) {
      return std::find(lists[i].begin(), lists[i].end(), p) == lists[i].end();
    });
  }
  return out;
}

/**
 * The order to write a level's conversations in, so that the earlier in the file is tried
 * first where two splice in at the same place. A `beforeStart` splice goes behind the ones
 * already there, so those keep the file's order; an `after` splice goes in front, so those
 * are written in reverse, after the others.
 */
std::vector<size_t> order(const std::vector<app::ConversationSpec> &conversations)
{
  std::vector<size_t> out;
  for (size_t i = 0; i < conversations.size(); i++) {
    if (conversations[i].beforeStart) {
      out.push_back(i);
    }
  }
  for (size_t i = conversations.size(); i-- > 0;) {
    if (!conversations[i].beforeStart) {
      out.push_back(i);
    }
  }
  return out;
}

Result<BuiltLevel> buildLevel(const Args &args, const app::GraphLevel &graph,
                              const app::Probe &probe, const std::filesystem::path &probeFolder,
                              const std::filesystem::path &game,
                              const std::filesystem::path &outFolder)
{
  std::filesystem::path bioGame = game / "BioGame";
  UE3_TRY_ASSIGN(LoadedPackage host,
                 loadPackage(args, pathText(bioGame / argPath(graph.level))));
  std::filesystem::path outPath = outFolder / host.path.filename();
  if (std::optional<std::string> why = refuseOutput(outPath, host.path)) {
    return Error(*why);
  }
  Schemas schemas(game, host.oodle ? &*host.oodle : nullptr);
  std::map<std::string, LoadedPackage> templates;

  BuiltLevel out;
  out.level = graph.level;
  Package work = host.package;
  coredcc::Runtime rt;
  level::PackageEditor editor(rt, work);
  out.conversations.resize(graph.conversations.size());
  // The level's AFC: every new line's WEM, named after the first conversation with one.
  std::vector<uint8_t> afc;
  std::string afcName;
  std::map<int32_t, std::string> voiced;
  UE3_TRY_ASSIGN(out.voices, app::levelVoices(graph, host.package, schemas, probe));
  if (!out.voices.empty()) {
    auto voiceEdits = app::writeVoiceActors(out.voices, work, schemas);
    if (!voiceEdits.ok()) {
      return Error(voiceEdits.error().message()).within("adding the voices");
    }
    out.voiceExports = voiceEdits.value().exports.size();
    if (coredcc::Status st = editor.apply(std::move(voiceEdits).value()); !st.ok()) {
      return Error(st.message()).within("applying the voices");
    }
  }
  for (size_t index : order(graph.conversations)) {
    const app::ConversationSpec &spec = graph.conversations[index];
    BuiltConversation c;
    c.name = spec.package + "." + spec.name;
    auto t = templates.find(spec.templatePackage);
    if (t == templates.end()) {
      UE3_TRY_ASSIGN(LoadedPackage tpl,
                     loadPackage(args, pathText(bioGame / argPath(spec.templatePackage))));
      t = templates.emplace(spec.templatePackage, std::move(tpl)).first;
    }
    auto p = probe.find(c.name);
    const app::ConversationProbe *probed = p == probe.end() ? nullptr : &p->second;
    static const app::ConversationProbe plain;
    for (const auto &[id, node] : (probed ? *probed : plain).nodes) {
      for (const std::string &s : node.describe()) {
        c.probed.push_back("node " + std::to_string(id) + ": " + s);
      }
    }
    for (const auto &[tag, from] : (probed ? *probed : plain).faceSetsFrom) {
      c.probed.push_back("speaker " + tag + ": faceSetsFrom=" + from);
    }
    for (int32_t id : (probed ? *probed : plain).externalText) {
      c.probed.push_back("string " + std::to_string(id) + ": external");
    }
    if (probed && probed->reverseSoundObjects) {
      c.probed.push_back("reverseSoundObjects");
    }
    // Voice lines' cameras go to the writer and the check as if probed.
    UE3_TRY_ASSIGN(c.cameras, app::voiceCameras(spec, host.package, t->second.package,
                                                schemas, probed));
    app::ConversationProbe withCameras = app::withVoiceCameras(probed, c.cameras);
    if (!c.cameras.empty()) {
      probed = &withCameras;
    }
    // Lines with audio: their lengths, and not non-text lines, as if probed.
    auto lines = app::readLineAudio(spec, probed, probeFolder);
    if (!lines.ok()) {
      return Error(lines.error().message()).within(c.name);
    }
    c.audio.lines = std::move(lines).value();
    for (app::LineAudio &l : c.audio.lines) {
      // Two banks loaded together mustn't have one event id.
      if (auto [at, added] = voiced.emplace(l.strRef, c.name); !added) {
        return Error(c.name + " node " + std::to_string(l.node) + " voices string " +
                     std::to_string(l.strRef) + ", which " + at->second + " voices too");
      }
      afcName = afcName.empty() ? spec.package + "_VO_Int" : afcName;
      for (app::Recording *rec : {&l.male, l.female ? &*l.female : nullptr}) {
        if (rec) {
          rec->offset = uint32_t(afc.size());
          afc.insert(afc.end(), rec->wem.begin(), rec->wem.end());
        }
      }
    }
    c.audio.afc = afcName;
    app::ConversationSpec timed = app::withAudioLengths(spec, c.audio.lines);
    app::ConversationProbe withAudio = app::withAudioProbe(probed, c.audio.lines);
    if (!c.audio.empty()) {
      probed = &withAudio;
    }
    auto written = app::writeConversation(timed, work, t->second.package, schemas, probed,
                                          &c.audio);
    if (!written.ok()) {
      return Error(written.error().message()).within("building " + c.name);
    }
    PackageEdits &edits = written.value().edits;
    c.names = edits.names.size();
    c.imports = edits.imports.size();
    c.exports = edits.exports.size();
    c.replaced = edits.replaced.size();
    if (coredcc::Status st = editor.apply(std::move(edits)); !st.ok()) {
      return Error(st.message()).within("applying " + c.name);
    }
    // Checked now, before a later conversation splices in front of its start.
    UE3_TRY_ASSIGN(c.problems, app::checkConversation(timed, work, schemas, probed,
                                                      !c.audio.empty()));
    out.conversations[index] = std::move(c);
  }

  auto write = [&](const Package &p) -> Result<std::vector<uint8_t>> {
    UE3_TRY_ASSIGN(StoredOffsets o, findStoredOffsets(p, schemas));
    return p.writeUncompressed(&o);
  };
  UE3_TRY_ASSIGN(std::vector<uint8_t> bytes, write(work));
  std::error_code ec;
  std::filesystem::create_directories(outPath.parent_path(), ec);
  UE3_TRY(writeFile(outPath, bytes));
  out.path = pathText(outPath);
  out.size = bytes.size();
  out.sha256 = hexBytes(sha256(bytes));
  if (!afc.empty()) {
    std::filesystem::path afcPath = outFolder / (afcName + ".afc");
    UE3_TRY(writeFile(afcPath, afc));
    out.afcPath = pathText(afcPath);
    out.afcSize = afc.size();
    out.afcSha256 = hexBytes(sha256(afc));
  }

  // Read back, the level must be the one in memory; against the host, every change one
  // some conversation makes.
  UE3_TRY_ASSIGN(Package back, Package::read(bytes, nullptr));
  UE3_TRY_ASSIGN(PackageComparison same, comparePackages(work, back, schemas));
  for (const ExportDifference &d : same.differ) {
    out.readBack.push_back("differs once read back: " + d.key);
  }
  for (const auto *list : {&same.onlyInA, &same.onlyInB, &same.importsOnlyInA,
                           &same.importsOnlyInB}) {
    for (const std::string &key : *list) {
      out.readBack.push_back("not read back the same: " + key);
    }
  }
  UE3_TRY_ASSIGN(PackageComparison vsHost, comparePackages(host.package, back, schemas));
  std::vector<std::vector<std::string>> perSpec;
  for (const app::ConversationSpec &spec : graph.conversations) {
    UE3_TRY_ASSIGN(std::vector<std::string> p,
                   app::checkHostChanges(spec, host.package, vsHost, schemas));
    perSpec.push_back(std::move(p));
  }
  out.host = common(perSpec);
  // The voices change the Level export, by appending to its actors and nothing else.
  UE3_TRY_ASSIGN(out.voiceProblems, app::checkVoiceActors(out.voices, back, schemas));
  if (!out.voices.empty()) {
    UE3_TRY_ASSIGN(bool onlyVoices,
                   app::levelChangedOnlyByVoices(out.voices, host.package, back, schemas));
    for (const ExportDifference &d : vsHost.differ) {
      const ExportEntry &x = host.package.exports[d.a];
      if (onlyVoices && host.package.className(x.classIndex) == "Level") {
        std::erase(out.host, "changed outside the splice: " + d.key);
      }
    }
    if (!onlyVoices) {
      out.voiceProblems.push_back("the Level changed by more than its new voices");
    }
  }
  UE3_TRY_ASSIGN(out.priority, app::checkSplicePriority(graph.conversations, back, schemas));
  // Each line's audio, through the bank to its bytes in the AFC as written.
  for (size_t i = 0; i < graph.conversations.size(); i++) {
    BuiltConversation &c = out.conversations[i];
    const app::ConversationSpec &spec = graph.conversations[i];
    UE3_TRY_ASSIGN(std::vector<std::string> p,
                   app::checkAudio(spec, c.audio, back,
                                   templates.at(spec.templatePackage).package, schemas, afc));
    c.problems.insert(c.problems.end(), p.begin(), p.end());
  }

  // Undoing every command gives back the host as melevel writes it; redoing, the level.
  out.commands = editor.steps();
  UE3_TRY_ASSIGN(std::vector<uint8_t> hostBytes, write(host.package));
  int undone = 0, redone = 0;
  while (editor.canUndo() && editor.undo().ok()) {
    undone++;
  }
  auto afterUndo = write(work);
  while (editor.canRedo() && editor.redo().ok()) {
    redone++;
  }
  auto afterRedo = write(work);
  out.undoes = undone == out.commands && afterUndo.ok() && afterUndo.value() == hostBytes;
  out.redoes = redone == out.commands && afterRedo.ok() && afterRedo.value() == bytes;
  return out;
}

} // namespace

int buildConversations(const Args &args)
{
  if (args.positional.size() != 2) {
    return printError("usage: melevel build-conversations <conversation-graph.json> <output "
                      "folder> [--game <LE3 game dir>] [--probe <probe.json>] [--out <file>]");
  }
  std::optional<std::filesystem::path> game = gameDir(args);
  if (!game) {
    return printError("build-conversations needs the game folder (--game, or "
                      "MELEVEL_LE3_DIR)");
  }
  auto text = readFile(argPath(args.positional[0]));
  if (!text.ok()) {
    return printError(text.error().message());
  }
  app::Probe probe;
  std::optional<std::string> probeArg = args.option("probe");
  if (probeArg) {
    auto probeText = readFile(argPath(*probeArg));
    if (!probeText.ok()) {
      return printError(probeText.error().message());
    }
    const std::vector<uint8_t> &pt = probeText.value();
    auto read = app::readProbe(
        std::string_view(reinterpret_cast<const char *>(pt.data()), pt.size()));
    if (!read.ok()) {
      return printError(Error(read.error().message()).within(*probeArg).message());
    }
    probe = std::move(read).value();
  }
  // The probe first, since its external text ids are ones the graph needn't hold.
  const std::vector<uint8_t> &t = text.value();
  auto graph = app::readConversationGraph(
      std::string_view(reinterpret_cast<const char *>(t.data()), t.size()),
      app::externalText(probe));
  if (!graph.ok()) {
    return printError(Error(graph.error().message()).within(args.positional[0]).message());
  }
  if (probeArg) {
    if (ue3::Status st = app::checkProbe(probe, graph.value()); !st.ok()) {
      return printError(Error(st.error().message()).within(*probeArg).message());
    }
  }

  std::vector<BuiltLevel> built;
  for (const app::GraphLevel &level : graph.value()) {
    std::filesystem::path probeFolder =
        probeArg ? argPath(*probeArg).parent_path() : std::filesystem::path();
    auto b = buildLevel(args, level, probe, probeFolder, *game, argPath(args.positional[1]));
    if (!b.ok()) {
      return printError(Error(b.error().message()).within(level.level).message());
    }
    built.push_back(std::move(b).value());
  }

  JsonWriter w;
  w.beginObject();
  w.key("tool").string(toolVersion());
  w.key("levels").beginArray();
  bool ok = true;
  for (const BuiltLevel &b : built) {
    ok = ok && b.ok();
    w.beginObject();
    w.key("level").string(b.level);
    w.key("output").beginObject();
    w.key("path").string(b.path);
    w.key("size").integer(int64_t(b.size));
    w.key("sha256").string(b.sha256);
    w.endObject();
    if (!b.afcPath.empty()) {
      w.key("afc").beginObject();
      w.key("path").string(b.afcPath);
      w.key("size").integer(int64_t(b.afcSize));
      w.key("sha256").string(b.afcSha256);
      w.endObject();
    }
    w.key("conversations").beginArray();
    for (const BuiltConversation &c : b.conversations) {
      w.beginObject();
      w.key("name").string(c.name);
      w.key("edits").beginObject();
      w.key("names").integer(int64_t(c.names));
      w.key("imports").integer(int64_t(c.imports));
      w.key("exports").integer(int64_t(c.exports));
      w.key("replacedData").integer(int64_t(c.replaced));
      w.endObject();
      writeStrings(w, "problems", c.problems);
      if (!c.probed.empty()) {
        writeStrings(w, "probed", c.probed);
      }
      if (!c.audio.empty()) {
        w.key("audio").beginArray();
        for (const app::LineAudio &l : c.audio.lines) {
          w.beginObject();
          w.key("node").integer(l.node);
          w.key("seconds").number(l.seconds());
          for (int g = 0; g < (l.female ? 2 : 1); g++) {
            const app::Recording &rec = l.of(g);
            w.key(g ? "female" : "male").beginObject();
            w.key("seconds").number(rec.info.seconds());
            w.key("codec").string(rec.info.plugin == ue3::wwise::kPcm ? "pcm" : "vorbis");
            w.key("bytes").integer(int64_t(rec.wem.size()));
            w.key("offset").integer(int64_t(rec.offset));
            w.endObject();
          }
          w.endObject();
        }
        w.endArray();
      }
      if (!c.cameras.empty()) {
        w.key("voiceCameras").beginArray();
        for (const app::VoiceCamera &v : c.cameras) {
          w.beginObject();
          w.key("node").integer(v.node);
          if (v.choice.camera.empty()) {
            w.key("camera").null();
          }
          else {
            w.key("camera").string(v.choice.camera);
          }
          w.key("reason").string(v.choice.reason);
          if (v.choice.reason == "vanilla") {
            w.key("uses").integer(v.choice.uses);
          }
          w.endObject();
        }
        w.endArray();
      }
      w.endObject();
    }
    w.endArray();
    if (!b.voices.empty()) {
      w.key("voices").beginArray();
      for (const app::VoiceActor &v : b.voices) {
        w.beginObject();
        w.key("tag").string(v.tag);
        if (v.name) {
          w.key("name").integer(*v.name);
        }
        else {
          w.key("name").null();
        }
        w.key("placed").string(v.placed);
        w.key("location").beginArray();
        for (float f : v.location) {
          w.number(f);
        }
        w.endArray();
        w.endObject();
      }
      w.endArray();
      w.key("voiceExports").integer(int64_t(b.voiceExports));
    }
    w.key("checks").beginObject();
    writeStrings(w, "voices", b.voiceProblems);
    writeStrings(w, "readBack", b.readBack);
    writeStrings(w, "host", b.host);
    writeStrings(w, "priority", b.priority);
    w.key("commands").integer(b.commands);
    w.key("undoGivesHost").boolean(b.undoes);
    w.key("redoGivesLevel").boolean(b.redoes);
    w.endObject();
    w.key("ok").boolean(b.ok());
    w.endObject();
  }
  w.endArray();
  w.key("ok").boolean(ok);
  w.endObject();
  int code = printResult(args, w.take());
  return ok ? code : 1;
}

} // namespace melevel::cli
