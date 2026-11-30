#include "app/mod_strings.h"

#include "ue3/reader.h"

#include <algorithm>
#include <map>
#include <set>

namespace melevel::app {

using ue3::Error;
using ue3::Status;
using ue3::TlkEntry;
using ue3::TlkFile;
using ue3::tlkOrder;

namespace {

constexpr size_t kMountTlkIdAt = 0x1C;

std::vector<int32_t> ids(const std::vector<TlkEntry> &entries)
{
  std::vector<int32_t> out;
  for (const TlkEntry &e : entries) {
    out.push_back(e.id);
  }
  return out;
}

/** The entries whose `tlkOrder` isn't in `drop`, placeholders included. */
std::vector<TlkEntry> without(const std::vector<TlkEntry> &entries,
                              const std::set<uint32_t> &drop)
{
  std::vector<TlkEntry> out;
  for (const TlkEntry &e : entries) {
    if (!drop.count(tlkOrder(e.id))) {
      out.push_back(e);
    }
  }
  return out;
}

const TlkEntry *find(const std::vector<TlkEntry> &entries, int32_t id)
{
  for (const TlkEntry &e : entries) {
    if (tlkOrder(e.id) == tlkOrder(id)) {
      return &e;
    }
  }
  return nullptr;
}

/** Which languages' ids differ from the first's, or nothing. */
std::optional<std::string> sameIds(const std::vector<TlkFile> &files)
{
  for (size_t i = 1; i < files.size(); i++) {
    if (ids(files[i].male) != ids(files[0].male) ||
        ids(files[i].female) != ids(files[0].female)) {
      return std::string(kTlkLanguages[i]) + "'s TLK holds different ids from " +
             std::string(kTlkLanguages[0]) + "'s";
    }
  }
  return std::nullopt;
}

std::string text(const std::optional<std::u16string> &t)
{
  return t ? "\"" + ue3::tlkTextUtf8(*t) + "\"" : "no text";
}

} // namespace

ue3::Result<int32_t> mountTlkId(std::span<const uint8_t> mount)
{
  ue3::ByteReader r(mount);
  uint32_t version = r.u32(), fileVersion = r.u32();
  r.seek(kMountTlkIdAt);
  int32_t id = r.i32();
  UE3_TRY(r.status());
  if (version != 1 || fileVersion != 0x2AD) {
    return Error("not an LE3 Mount.dlc");
  }
  return id;
}

ue3::Result<ModStringsEdit> editModStrings(const std::vector<GraphLevel> &graph,
                                           int32_t kitId, std::vector<TlkFile> files)
{
  if (files.size() != kTlkLanguages.size()) {
    return Error("a mod needs a TLK for each of the " + std::to_string(kTlkLanguages.size()) +
                 " languages");
  }
  ModStringsEdit edit;
  std::set<int32_t> seen;
  for (const GraphLevel &level : graph) {
    for (const ConversationSpec &c : level.conversations) {
      for (const StringSpec &s : c.strings) {
        if (seen.insert(s.id).second) {
          edit.strings.push_back(s);
        }
      }
      if (c.silent) {
        edit.silent.push_back(*c.silent);
      }
    }
  }
  std::sort(edit.strings.begin(), edit.strings.end(),
            [](const StringSpec &a, const StringSpec &b) { return a.id < b.id; });

  // Before editing anything.
  if (std::optional<std::string> why = sameIds(files)) {
    return Error(*why + ", before any edit");
  }
  for (const StringSpec &s : edit.strings) {
    if (s.id >= kitId && s.id < kitId + kKitStrings) {
      return Error("string " + std::to_string(s.id) + " is one of the starter kit's, at the "
                   "Mount's TLK id " + std::to_string(kitId) + " and the three after it");
    }
  }
  for (int32_t id : edit.silent) {
    if (find(files[0].male, id) || find(files[0].female, id)) {
      return Error("the mod's TLKs hold the silent id " + std::to_string(id) +
                   ", so a silent node would show text");
    }
  }
  std::set<uint32_t> drop;
  for (const StringSpec &s : edit.strings) {
    drop.insert(tlkOrder(s.id));
    if (find(files[0].male, s.id) || find(files[0].female, s.id)) {
      edit.replaced.push_back(s.id);
    }
  }

  // The edit, the same in each language.
  std::vector<TlkEntry> male, female;
  for (const StringSpec &s : edit.strings) {
    UE3_TRY_ASSIGN(std::u16string m, ue3::tlkText(s.text));
    male.push_back({s.id, std::move(m)});
    if (s.female) {
      UE3_TRY_ASSIGN(std::u16string f, ue3::tlkText(*s.female));
      female.push_back({s.id, std::move(f)});
    }
  }
  auto byOrder = [](const TlkEntry &a, const TlkEntry &b) {
    return tlkOrder(a.id) < tlkOrder(b.id);
  };
  for (size_t i = 0; i < files.size(); i++) {
    TlkFile &f = files[i];
    f.male = without(f.male, drop);
    f.female = without(f.female, drop);
    f.male.insert(f.male.end(), male.begin(), male.end());
    f.female.insert(f.female.end(), female.begin(), female.end());
    std::stable_sort(f.male.begin(), f.male.end(), byOrder);
    std::stable_sort(f.female.begin(), f.female.end(), byOrder);
    if (Status st = ue3::checkTlkTables(f); !st.ok()) {
      return Error(st.error().message()).within(std::string(kTlkLanguages[i]) + "'s TLK");
    }
  }
  edit.files = std::move(files);
  return edit;
}

std::vector<std::string> checkModStrings(const ModStringsEdit &edit,
                                         const std::vector<TlkFile> &before,
                                         const std::vector<std::vector<uint8_t>> &written)
{
  std::vector<std::string> problems;
  if (written.size() != kTlkLanguages.size() || before.size() != kTlkLanguages.size()) {
    problems.push_back("not one TLK for each language");
    return problems;
  }
  std::set<uint32_t> graphIds;
  for (const StringSpec &s : edit.strings) {
    graphIds.insert(tlkOrder(s.id));
  }
  std::vector<TlkFile> read;
  for (size_t i = 0; i < written.size(); i++) {
    std::string lang(kTlkLanguages[i]);
    auto f = ue3::readTlk(written[i]);
    if (!f.ok()) {
      problems.push_back(lang + ": " + f.error().message());
      continue;
    }
    const TlkFile &file = f.value();
    for (const StringSpec &s : edit.strings) {
      std::string what = lang + " string " + std::to_string(s.id);
      const TlkEntry *m = find(file.male, s.id);
      const TlkEntry *fe = find(file.female, s.id);
      auto want = ue3::tlkText(s.text);
      if (!m || !want.ok() || m->text != want.value()) {
        problems.push_back(what + "'s male text is " + (m ? text(m->text) : "missing"));
      }
      if (s.female) {
        auto wantF = ue3::tlkText(*s.female);
        if (!fe || !wantF.ok() || fe->text != wantF.value()) {
          problems.push_back(what + "'s female text is " + (fe ? text(fe->text) : "missing"));
        }
      }
      else if (fe) {
        problems.push_back(what + " isn't gendered, but has a female entry");
      }
    }
    if (without(file.male, graphIds) != without(before[i].male, graphIds) ||
        without(file.female, graphIds) != without(before[i].female, graphIds) ||
        file.minVersion != before[i].minVersion) {
      problems.push_back(lang + ": entries besides the graph's changed");
    }
    for (int32_t id : edit.silent) {
      if (find(file.male, id) || find(file.female, id)) {
        problems.push_back(lang + " holds the silent id " + std::to_string(id));
      }
    }
    read.push_back(file);
  }
  if (read.size() == written.size()) {
    if (std::optional<std::string> why = sameIds(read)) {
      problems.push_back(*why);
    }
  }
  return problems;
}

} // namespace melevel::app
