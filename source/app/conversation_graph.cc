#include "app/conversation_graph.h"

#include "app/json_fields.h"

#include "ue3/tlk.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace melevel::app {

namespace {

using ue3::Error;
using ue3::Result;
using ue3::Status;

/** Version 3 gives every speaker a `name`; version 2, which has none, is still read. */
constexpr int64_t kGraphVersion = 3;
constexpr int64_t kOldestGraphVersion = 2;

Status list(const Fields &f, std::string_view key, const Json *&out)
{
  out = f.get(key);
  if (!out || out->kind() != Json::Kind::Array) {
    return Error(f.name() + "'s " + std::string(key) + " isn't a list");
  }
  return Status();
}

Status ints(const Fields &f, std::string_view key, std::vector<int32_t> &out)
{
  const Json *v = nullptr;
  UE3_TRY(list(f, key, v));
  for (const Json &item : v->items()) {
    auto n = item.integer();
    if (!n || *n < INT32_MIN || *n > INT32_MAX) {
      return Error(f.name() + "'s " + std::string(key) + " holds something other than an "
                                                          "integer");
    }
    out.push_back(int32_t(*n));
  }
  return Status();
}

Status readCheck(const Fields &node, std::optional<NodeCheck> &out)
{
  const Json *v = node.get("check");
  if (!v) {
    return Status();
  }
  Fields f(*v, node.name() + "'s check");
  UE3_TRY(f.checkObject());
  UE3_TRY(f.only({"bool", "value", "conditional"}));
  NodeCheck c;
  if (f.get("conditional")) {
    if (f.get("bool") || f.get("value")) {
      return Error(f.name() + " is either a bool with a value, or a conditional");
    }
    c.kind = NodeCheck::Kind::Conditional;
    UE3_TRY(f.int32("conditional", c.id));
  }
  else {
    if (!f.get("value")) {
      return Error(f.name() + " needs the value its bool must have");
    }
    c.kind = NodeCheck::Kind::Bool;
    UE3_TRY(f.int32("bool", c.id));
    UE3_TRY(f.boolean("value", c.value));
  }
  out = c;
  return Status();
}

/** A node's text, or silent for null (the text is set to the silent id later). */
Status readText(const Fields &f, int32_t &text, bool &silent)
{
  silent = f.isNull("text");
  return silent ? Status() : f.int32("text", text);
}

Status readEntry(const Json &j, const std::string &where, EntrySpec &e)
{
  Fields f(j, where);
  UE3_TRY(f.checkObject());
  UE3_TRY(f.exactly({"id", "speaker", "listener", "text", "seconds", "skippable", "check",
                     "sets", "transition", "replies"}));
  UE3_TRY(f.int32("id", e.id));
  // Their ranges are checked with the speakers, in checkConversationSpec.
  UE3_TRY(f.int32("speaker", e.speaker));
  UE3_TRY(f.int32("listener", e.listener));
  UE3_TRY(readText(f, e.text, e.silent));
  UE3_TRY(f.float32("seconds", e.seconds));
  UE3_TRY(f.boolean("skippable", e.skippable));
  UE3_TRY(readCheck(f, e.check));
  UE3_TRY(f.optionalInt32("sets", e.sets));
  UE3_TRY(f.optionalInt32("transition", e.transition));
  const Json *links = nullptr;
  UE3_TRY(list(f, "replies", links));
  for (size_t k = 0; k < links->items().size(); k++) {
    Fields lf(links->items()[k], where + " reply link " + std::to_string(k));
    UE3_TRY(lf.checkObject());
    UE3_TRY(lf.exactly({"reply", "paraphrase", "category"}));
    ReplyLink link;
    UE3_TRY(lf.int32("reply", link.reply));
    UE3_TRY(lf.int32("paraphrase", link.paraphrase));
    UE3_TRY(lf.string("category", link.category));
    e.replies.push_back(std::move(link));
  }
  return Status();
}

Status readReply(const Json &j, const std::string &where, ReplySpec &r)
{
  Fields f(j, where);
  UE3_TRY(f.checkObject());
  UE3_TRY(f.exactly({"id", "type", "text", "seconds", "check", "sets", "transition",
                     "entries"}));
  UE3_TRY(f.int32("id", r.id));
  UE3_TRY(f.string("type", r.type));
  if (r.type == "REPLY_DIALOGEND") {
    return Error(where + ": REPLY_DIALOGEND can't be built yet");
  }
  UE3_TRY(readText(f, r.text, r.silent));
  UE3_TRY(f.float32("seconds", r.seconds));
  UE3_TRY(readCheck(f, r.check));
  UE3_TRY(f.optionalInt32("sets", r.sets));
  UE3_TRY(f.optionalInt32("transition", r.transition));
  return ints(f, "entries", r.entries);
}

/** Every string the conversation uses is in its list, and the silent id isn't. */
/** String ids at or above this show as `$<id>` in game (study `modding.md`). */
constexpr int32_t kStringIdLimit = 1 << 27;

Status checkStrings(const Fields &f, ConversationSpec &s, const std::string &where,
                    const std::set<int32_t> &externalText)
{
  const Json *v = nullptr;
  UE3_TRY(list(f, "strings", v));
  std::set<int32_t> ids;
  for (size_t i = 0; i < v->items().size(); i++) {
    Fields sf(v->items()[i], where + " string " + std::to_string(i));
    UE3_TRY(sf.checkObject());
    UE3_TRY(sf.exactly({"id", "text", "female"}));
    StringSpec str;
    UE3_TRY(sf.int32("id", str.id));
    UE3_TRY(sf.string("text", str.text));
    if (str.id <= 0 || str.id >= kStringIdLimit || !ids.insert(str.id).second) {
      return Error(sf.name() + ": ids must be positive, below 2^27, and given once");
    }
    if (!sf.isNull("female")) {
      std::string female;
      UE3_TRY(sf.string("female", female));
      if (female.empty() || female == str.text) {
        return Error(sf.name() + ": a female text must be non-empty and differ from the "
                                 "male one");
      }
      str.female = std::move(female);
    }
    for (const std::string *t : {&str.text, str.female ? &*str.female : nullptr}) {
      if (t) {
        if (auto u = ue3::tlkText(*t); !u.ok()) {
          return Error(u.error().message()).within(sf.name());
        }
      }
    }
    s.strings.push_back(std::move(str));
  }
  auto need = [&](int32_t id, const std::string &what) -> Status {
    if (!ids.count(id) && !externalText.count(id)) {
      return Error(where + ": " + what + " " + std::to_string(id) + " has no string");
    }
    return Status();
  };
  for (const EntrySpec &e : s.entries) {
    if (!e.silent) {
      UE3_TRY(need(e.text, "entry " + std::to_string(e.id) + "'s text"));
    }
    for (const ReplyLink &l : e.replies) {
      if (!s.silent || l.paraphrase != *s.silent) {
        UE3_TRY(need(l.paraphrase, "entry " + std::to_string(e.id) + "'s paraphrase"));
      }
    }
  }
  for (const ReplySpec &r : s.replies) {
    if (!r.silent) {
      UE3_TRY(need(r.text, "reply " + std::to_string(r.id) + "'s text"));
    }
  }
  for (const SpeakerSpec &sp : s.speakers) {
    if (sp.name) {
      UE3_TRY(need(*sp.name, "speaker " + sp.tag + "'s name"));
    }
  }
  if (s.silent && ids.count(*s.silent)) {
    return Error(where + ": the silent id " + std::to_string(*s.silent) +
                 " has a string, so it isn't silent");
  }
  return Status();
}

Result<ConversationSpec> readConversation(const Json &j, const std::string &where,
                                          const std::set<int32_t> &externalText,
                                          int64_t version)
{
  Fields f(j, where);
  UE3_TRY(f.checkObject());
  UE3_TRY(f.exactly({"game", "package", "name", "resRefId", "host", "conditional", "played",
                     "diagnostics", "speakers", "starts", "entries", "replies", "silent",
                     "strings"}));
  ConversationSpec s;
  std::string game;
  UE3_TRY(f.string("game", game));
  if (game != "le3") {
    return Error(where + ": only LE3 conversations can be built yet");
  }
  UE3_TRY(f.string("package", s.package));
  UE3_TRY(f.string("name", s.name));
  UE3_TRY(f.int32("resRefId", s.resRefId));
  UE3_TRY(f.int32("conditional", s.conditional));
  UE3_TRY(f.int32("played", s.played));
  UE3_TRY(f.optionalInt32("silent", s.silent));

  const Json *hostJson = f.get("host");
  if (!hostJson) {
    return Error(where + " needs a host");
  }
  Fields h(*hostJson, where + "'s host");
  UE3_TRY(h.checkObject());
  UE3_TRY(h.exactly({"level", "template", "conversation", "sequence", "after", "afterOutput",
                     "beforeStart", "startLike", "stage"}));
  UE3_TRY(h.string("level", s.level));
  UE3_TRY(h.string("template", s.templatePackage));
  UE3_TRY(h.string("conversation", s.templateConversation));
  UE3_TRY(h.string("sequence", s.sequence));
  UE3_TRY(h.optionalInt32("after", s.after));
  if (h.get("afterOutput")) {
    std::string out;
    UE3_TRY(h.string("afterOutput", out));
    s.afterOutput = out;
  }
  UE3_TRY(h.boolean("beforeStart", s.beforeStart));
  UE3_TRY(h.string("startLike", s.startLike));
  UE3_TRY(h.string("stage", s.stage));

  if (const Json *d = f.get("diagnostics")) {
    Fields df(*d, where + "'s diagnostics");
    UE3_TRY(df.checkObject());
    UE3_TRY(df.exactly({"out", "failed", "preloadDone"}));
    Diagnostics diag;
    int32_t out = 0, failed = 0, preloadDone = 0;
    UE3_TRY(df.int32("out", out));
    UE3_TRY(df.int32("failed", failed));
    UE3_TRY(df.int32("preloadDone", preloadDone));
    diag.out = out;
    diag.failed = failed;
    diag.preloadDone = preloadDone;
    s.diagnostics = diag;
  }
  const Json *speakers = nullptr;
  UE3_TRY(list(f, "speakers", speakers));
  for (size_t i = 0; i < speakers->items().size(); i++) {
    Fields sf(speakers->items()[i], where + " speaker " + std::to_string(i));
    UE3_TRY(sf.checkObject());
    SpeakerSpec sp;
    if (version >= 3) {
      UE3_TRY(sf.exactly({"tag", "binding", "name"}));
      if (!sf.isNull("name")) {
        int32_t name = 0;
        UE3_TRY(sf.int32("name", name));
        sp.name = name;
      }
    }
    else {
      UE3_TRY(sf.exactly({"tag", "binding"}));
    }
    UE3_TRY(sf.string("tag", sp.tag));
    UE3_TRY(sf.string("binding", sp.binding));
    s.speakers.push_back(std::move(sp));
  }
  s.starts.clear();
  UE3_TRY(ints(f, "starts", s.starts));

  const Json *entries = nullptr;
  UE3_TRY(list(f, "entries", entries));
  for (size_t i = 0; i < entries->items().size(); i++) {
    EntrySpec e;
    UE3_TRY(readEntry(entries->items()[i], where + " entry " + std::to_string(i), e));
    s.entries.push_back(std::move(e));
  }
  const Json *replies = nullptr;
  UE3_TRY(list(f, "replies", replies));
  for (size_t i = 0; i < replies->items().size(); i++) {
    ReplySpec r;
    UE3_TRY(readReply(replies->items()[i], where + " reply " + std::to_string(i), r));
    s.replies.push_back(std::move(r));
  }
  // A silent node's text is the silent id; checkConversationSpec refuses one without it.
  for (EntrySpec &e : s.entries) {
    if (e.silent) {
      e.text = s.silent.value_or(0);
    }
  }
  for (ReplySpec &r : s.replies) {
    if (r.silent) {
      r.text = s.silent.value_or(0);
    }
  }
  if (Status st = checkConversationSpec(s); !st.ok()) {
    return Error(st.error().message()).within(where);
  }
  UE3_TRY(checkStrings(f, s, where, externalText));
  return s;
}

} // namespace

Result<std::vector<GraphLevel>> readConversationGraph(std::string_view json,
                                                     const std::set<int32_t> &externalText)
{
  UE3_TRY_ASSIGN(Json doc, Json::parse(json));
  Fields f(doc, "the graph");
  UE3_TRY(f.checkObject());
  UE3_TRY(f.exactly({"version", "levels"}));
  int32_t version = 0;
  UE3_TRY(f.int32("version", version));
  if (version < kOldestGraphVersion || version > kGraphVersion) {
    return Error("the graph is version " + std::to_string(version) + "; melevel reads " +
                 std::to_string(kGraphVersion));
  }
  const Json *levels = nullptr;
  UE3_TRY(list(f, "levels", levels));
  std::vector<GraphLevel> out;
  std::set<std::string> seen;
  for (size_t i = 0; i < levels->items().size(); i++) {
    Fields lf(levels->items()[i], "level " + std::to_string(i));
    UE3_TRY(lf.checkObject());
    UE3_TRY(lf.exactly({"level", "conversations"}));
    GraphLevel level;
    UE3_TRY(lf.string("level", level.level));
    if (!seen.insert(level.level).second) {
      return Error(level.level + " is given twice; each level is built once");
    }
    const Json *convs = nullptr;
    UE3_TRY(list(lf, "conversations", convs));
    if (convs->items().empty()) {
      return Error(level.level + " has no conversations");
    }
    std::set<std::string> packages;
    std::set<int32_t> resRefs, conditionals;
    for (size_t k = 0; k < convs->items().size(); k++) {
      std::string where = level.level + " conversation " + std::to_string(k);
      UE3_TRY_ASSIGN(ConversationSpec s,
                     readConversation(convs->items()[k], where, externalText, version));
      if (s.level != level.level) {
        return Error(where + "'s host is " + s.level + ", not its level");
      }
      if (!packages.insert(s.package).second || !resRefs.insert(s.resRefId).second ||
          !conditionals.insert(s.conditional).second) {
        return Error(where + " shares a package, resource id or conditional with another "
                             "conversation in the level");
      }
      level.conversations.push_back(std::move(s));
    }
    out.push_back(std::move(level));
  }
  if (out.empty()) {
    return Error("the graph has no levels");
  }
  // The strings go into one set of TLKs, so across the graph an id has one string, and no
  // conversation's silent id may show another's text.
  std::map<int32_t, const StringSpec *> strings;
  for (const GraphLevel &level : out) {
    for (const ConversationSpec &c : level.conversations) {
      for (const StringSpec &str : c.strings) {
        auto [it, added] = strings.emplace(str.id, &str);
        if (!added && (it->second->text != str.text || it->second->female != str.female)) {
          return Error("string " + std::to_string(str.id) +
                       " has different texts in two conversations");
        }
      }
    }
  }
  // A voice tag names one actor the level pass adds: never another speaker's tag in the
  // graph, and within a level, one name.
  auto lower = [](std::string t) {
    std::transform(t.begin(), t.end(), t.begin(),
                   [](unsigned char ch) { return char(std::tolower(ch)); });
    return t;
  };
  std::set<std::string> actorTags;
  for (const GraphLevel &level : out) {
    for (const ConversationSpec &c : level.conversations) {
      for (const SpeakerSpec &sp : c.speakers) {
        if (sp.binding != "voice") {
          actorTags.insert(lower(sp.tag));
        }
      }
    }
  }
  for (const GraphLevel &level : out) {
    std::map<std::string, std::optional<int32_t>> voices;
    for (const ConversationSpec &c : level.conversations) {
      for (const SpeakerSpec &sp : c.speakers) {
        if (sp.binding != "voice") {
          continue;
        }
        if (actorTags.count(lower(sp.tag))) {
          return Error(c.package + "." + c.name + "'s voice " + sp.tag +
                       " is also an existing or party speaker's tag in the graph");
        }
        auto [it, added] = voices.emplace(lower(sp.tag), sp.name);
        if (!added && it->second != sp.name) {
          return Error("the voice " + sp.tag + " has two names in " + level.level);
        }
      }
    }
  }
  for (const GraphLevel &level : out) {
    for (const ConversationSpec &c : level.conversations) {
      if (c.silent && strings.count(*c.silent)) {
        return Error(c.package + "." + c.name + "'s silent id " + std::to_string(*c.silent) +
                     " is another conversation's string");
      }
    }
  }
  return out;
}

} // namespace melevel::app
