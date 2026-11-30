// melevel write-strings: writes a conversation graph's strings, male and female, into a
// DLC mod's talk files (app/mod_strings.h). All eight languages are read, edited, written
// to bytes and checked in memory first; the files are written only when every check
// passes, so a failure leaves nothing half written.

#include "cli/commands.h"
#include "cli/load.h"

#include "app/conversation_graph.h"
#include "app/conversation_probe.h"
#include "app/mod_strings.h"

#include "ue3/file.h"
#include "ue3/sha256.h"
#include "ue3/tlk.h"

#include "coredcc/base/json_writer.h"

#include <filesystem>

namespace melevel::cli {

using ue3::Error;

namespace {

std::string_view asText(const std::vector<uint8_t> &bytes)
{
  return std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size());
}

/** The folder's `<prefix>_<LANG>.tlk` for each language, all with one prefix. */
ue3::Result<std::vector<std::filesystem::path>> findTlks(const std::filesystem::path &dir)
{
  std::vector<std::filesystem::path> out;
  std::string prefix;
  for (std::string_view lang : app::kTlkLanguages) {
    std::string suffix = "_" + std::string(lang) + ".tlk";
    std::vector<std::filesystem::path> found;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end;
         it.increment(ec)) {
      std::string name = ue3::pathText(it->path().filename());
      if (name.size() > suffix.size() && name.ends_with(suffix)) {
        found.push_back(it->path());
      }
    }
    if (ec) {
      return Error("can't list " + ue3::pathText(dir) + ": " + ec.message());
    }
    if (found.size() != 1) {
      return Error(ue3::pathText(dir) + " holds " + std::to_string(found.size()) + " *" +
                   suffix + " files, not one");
    }
    std::string name = ue3::pathText(found[0].filename());
    std::string p = name.substr(0, name.size() - suffix.size());
    if (!prefix.empty() && p != prefix) {
      return Error(ue3::pathText(dir) + "'s TLKs are named for both " + prefix + " and " + p);
    }
    prefix = p;
    out.push_back(found[0]);
  }
  return out;
}

} // namespace

int writeStrings(const Args &args)
{
  if (args.positional.size() != 3) {
    return printError("usage: melevel write-strings <graph> <mod CookedPCConsole> "
                      "<output folder> [--probe <file>] [--out <file>]");
  }
  std::filesystem::path in = argPath(args.positional[1]), out = argPath(args.positional[2]);
  if (std::optional<std::string> why = refuseOutput(out, in)) {
    return printError(*why);
  }

  app::Probe probe;
  if (std::optional<std::string> probeArg = args.option("probe")) {
    auto probeText = ue3::readFile(argPath(*probeArg));
    if (!probeText.ok()) {
      return printError(probeText.error().message());
    }
    auto read = app::readProbe(asText(probeText.value()));
    if (!read.ok()) {
      return printError(Error(read.error().message()).within(*probeArg).message());
    }
    probe = std::move(read).value();
  }
  auto graphText = ue3::readFile(argPath(args.positional[0]));
  if (!graphText.ok()) {
    return printError(graphText.error().message());
  }
  auto graph = app::readConversationGraph(asText(graphText.value()), app::externalText(probe));
  if (!graph.ok()) {
    return printError(Error(graph.error().message()).within(args.positional[0]).message());
  }

  auto mount = ue3::readFile(in / "Mount.dlc");
  if (!mount.ok()) {
    return printError(mount.error().message());
  }
  auto kitId = app::mountTlkId(mount.value());
  if (!kitId.ok()) {
    return printError(kitId.error().message());
  }
  auto paths = findTlks(in);
  if (!paths.ok()) {
    return printError(paths.error().message());
  }
  std::vector<ue3::TlkFile> before;
  for (const std::filesystem::path &p : paths.value()) {
    auto bytes = ue3::readFile(p);
    if (!bytes.ok()) {
      return printError(bytes.error().message());
    }
    auto file = ue3::readTlk(bytes.value());
    if (!file.ok()) {
      return printError(Error(file.error().message()).within(ue3::pathText(p)).message());
    }
    before.push_back(std::move(file).value());
  }

  auto edit = app::editModStrings(graph.value(), kitId.value(), before);
  if (!edit.ok()) {
    return printError(edit.error().message());
  }
  std::vector<std::vector<uint8_t>> written;
  for (size_t i = 0; i < edit.value().files.size(); i++) {
    auto bytes = ue3::writeTlk(edit.value().files[i]);
    if (!bytes.ok()) {
      return printError(Error(bytes.error().message())
                            .within(std::string(app::kTlkLanguages[i]) + "'s TLK")
                            .message());
    }
    written.push_back(std::move(bytes).value());
  }
  std::vector<std::string> problems = app::checkModStrings(edit.value(), before, written);
  if (problems.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(out, ec);
    for (size_t i = 0; i < written.size(); i++) {
      std::filesystem::path to = out / paths.value()[i].filename();
      if (ue3::Status st = ue3::writeFile(to, written[i]); !st.ok()) {
        problems.push_back(st.error().message());
      }
    }
  }

  const app::ModStringsEdit &e = edit.value();
  int64_t gendered = 0;
  for (const app::StringSpec &s : e.strings) {
    gendered += s.female.has_value();
  }
  coredcc::JsonWriter w;
  w.beginObject();
  w.key("tool").string(toolVersion());
  w.key("mountTlkId").integer(kitId.value());
  w.key("strings").integer(int64_t(e.strings.size()));
  w.key("gendered").integer(gendered);
  w.key("replaced").beginArray();
  for (int32_t id : e.replaced) {
    w.integer(id);
  }
  w.endArray();
  w.key("files").beginArray();
  for (size_t i = 0; i < written.size(); i++) {
    w.beginObject();
    w.key("language").string(std::string(app::kTlkLanguages[i]));
    w.key("path").string(ue3::pathText(out / paths.value()[i].filename()));
    w.key("size").integer(int64_t(written[i].size()));
    w.key("sha256").string(ue3::hexBytes(ue3::sha256(written[i])));
    w.key("male").integer(int64_t(e.files[i].male.size()));
    w.key("female").integer(int64_t(e.files[i].female.size()));
    w.endObject();
  }
  w.endArray();
  w.key("written").boolean(problems.empty());
  w.key("problems").beginArray();
  for (const std::string &p : problems) {
    w.string(p);
  }
  w.endArray();
  w.endObject();
  int code = printResult(args, w.take());
  return problems.empty() ? code : 1;
}

} // namespace melevel::cli
