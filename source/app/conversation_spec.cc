#include "app/conversation_spec.h"

#include "app/json_fields.h"

#include <algorithm>
#include <climits>
#include <initializer_list>
#include <set>

namespace melevel::app {

namespace {

using ue3::Error;
using ue3::Result;
using ue3::Status;

Status strings(const Json *v, const std::string &what, std::vector<std::string> &out)
{
  if (!v || v->kind() != Json::Kind::Array) {
    return Error(what + " isn't a list");
  }
  for (const Json &item : v->items()) {
    auto s = item.string();
    if (!s) {
      return Error(what + " holds something other than a string");
    }
    out.push_back(*s);
  }
  return Status();
}

Status readEntry(const Json &j, size_t i, EntrySpec &e)
{
  Fields f(j, "entry " + std::to_string(i));
  UE3_TRY(f.checkObject());
  UE3_TRY(f.only({"id", "text", "replies", "seconds", "sets", "skippable", "transition"}));
  UE3_TRY(f.int32("id", e.id));
  UE3_TRY(f.int32("text", e.text));
  UE3_TRY(f.float32("seconds", e.seconds));
  UE3_TRY(f.optionalInt32("sets", e.sets));
  UE3_TRY(f.boolean("skippable", e.skippable));
  UE3_TRY(f.optionalInt32("transition", e.transition));
  if (const Json *links = f.get("replies")) {
    if (links->kind() != Json::Kind::Array) {
      return Error(f.name() + "'s replies isn't a list");
    }
    for (size_t k = 0; k < links->items().size(); k++) {
      Fields lf(links->items()[k], f.name() + " reply link " + std::to_string(k));
      UE3_TRY(lf.checkObject());
      UE3_TRY(lf.only({"reply", "paraphrase", "category"}));
      ReplyLink link;
      UE3_TRY(lf.int32("reply", link.reply));
      UE3_TRY(lf.int32("paraphrase", link.paraphrase));
      UE3_TRY(lf.string("category", link.category));
      e.replies.push_back(std::move(link));
    }
  }
  return Status();
}

Status readReply(const Json &j, size_t i, ReplySpec &r)
{
  Fields f(j, "reply " + std::to_string(i));
  UE3_TRY(f.checkObject());
  UE3_TRY(f.only({"id", "text", "entries", "seconds", "sets", "type", "transition"}));
  UE3_TRY(f.int32("id", r.id));
  UE3_TRY(f.int32("text", r.text));
  UE3_TRY(f.float32("seconds", r.seconds));
  UE3_TRY(f.optionalInt32("sets", r.sets));
  UE3_TRY(f.string("type", r.type, false));
  UE3_TRY(f.optionalInt32("transition", r.transition));
  if (const Json *entries = f.get("entries")) {
    if (entries->kind() != Json::Kind::Array) {
      return Error(f.name() + "'s entries isn't a list");
    }
    for (const Json &e : entries->items()) {
      auto n = e.integer();
      if (!n || *n < INT32_MIN || *n > INT32_MAX) {
        return Error(f.name() + "'s entries holds something other than an index");
      }
      r.entries.push_back(int32_t(*n));
    }
  }
  return Status();
}

} // namespace

Status checkConversationSpec(const ConversationSpec &s)
{
  if (s.entries.empty()) {
    return Error("a conversation needs at least one entry");
  }
  std::set<int32_t> ids;
  for (const EntrySpec &e : s.entries) {
    if (!ids.insert(e.id).second) {
      return Error("node ids must differ: " + std::to_string(e.id) + " is given twice");
    }
  }
  for (const ReplySpec &r : s.replies) {
    if (!ids.insert(r.id).second) {
      return Error("node ids must differ: " + std::to_string(r.id) + " is given twice");
    }
  }
  for (const EntrySpec &e : s.entries) {
    for (const ReplyLink &l : e.replies) {
      if (l.reply < 0 || size_t(l.reply) >= s.replies.size()) {
        return Error("entry " + std::to_string(e.id) + " links to reply " +
                     std::to_string(l.reply) + ", which isn't there");
      }
    }
  }
  for (const ReplySpec &r : s.replies) {
    if (r.type != "REPLY_STANDARD" && r.type != "REPLY_AUTOCONTINUE") {
      return Error("reply " + std::to_string(r.id) +
                   ": type must be one of REPLY_STANDARD, REPLY_AUTOCONTINUE");
    }
    for (int32_t e : r.entries) {
      if (e < 0 || size_t(e) >= s.entries.size()) {
        return Error("reply " + std::to_string(r.id) + " links to entry " +
                     std::to_string(e) + ", which isn't there");
      }
    }
  }
  if (s.stage != "copy" && s.stage != "owner") {
    return Error("stage must be copy or owner");
  }
  if (s.beforeStart == (s.after.has_value() || s.afterOutput.has_value())) {
    return Error("give either after and afterOutput, or beforeStart");
  }
  if (!s.beforeStart && (!s.after || !s.afterOutput)) {
    return Error("after needs afterOutput");
  }
  auto positive = [](const std::optional<int32_t> &t) { return !t || *t > 0; };
  for (const EntrySpec &e : s.entries) {
    if (!positive(e.transition)) {
      return Error("transition " + std::to_string(*e.transition) + " must be a positive id");
    }
  }
  for (const ReplySpec &r : s.replies) {
    if (!positive(r.transition)) {
      return Error("transition " + std::to_string(*r.transition) + " must be a positive id");
    }
  }

  // Starts.
  if (s.starts.empty()) {
    return Error("a conversation needs a starting entry");
  }
  for (size_t i = 0; i < s.starts.size(); i++) {
    int32_t e = s.starts[i];
    if (e < 0 || size_t(e) >= s.entries.size()) {
      return Error("starts: there is no entry " + std::to_string(e));
    }
    if (i > 0 && e <= s.starts[i - 1]) {
      return Error("starts must be ascending, as vanilla's are, with no repeats");
    }
  }
  if (s.entries[size_t(s.starts.back())].check) {
    return Error("the last start must be unchecked: the start sets the played bool first, so "
                 "if every check failed, nothing would play");
  }

  // Checks.
  auto checkOk = [](const std::optional<NodeCheck> &c) { return !c || c->id >= 0; };
  for (const EntrySpec &e : s.entries) {
    if (!checkOk(e.check)) {
      return Error("entry " + std::to_string(e.id) + ": a check's id can't be negative");
    }
  }
  for (const ReplySpec &r : s.replies) {
    if (!checkOk(r.check)) {
      return Error("reply " + std::to_string(r.id) + ": a check's id can't be negative");
    }
  }

  // Silent nodes.
  bool spoken = false;
  auto silentNode = [&](const std::string &what, int32_t text, float seconds,
                        const std::optional<int32_t> &sets,
                        const std::optional<int32_t> &transition) -> Status {
    if (!s.silent || *s.silent <= 0) {
      return Error(what + " is silent, so the conversation needs a positive silent id");
    }
    if (text != *s.silent) {
      return Error(what + " is silent, so its text must be the silent id");
    }
    if (sets || transition) {
      return Error(what + " is silent, so it never fires its node: it can't set a bool or "
                          "run a transition");
    }
    if (seconds != 0) {
      return Error(what + " is silent, so it has no length");
    }
    return Status();
  };
  for (const EntrySpec &e : s.entries) {
    std::string what = "entry " + std::to_string(e.id);
    if (!e.silent) {
      spoken = true;
      continue;
    }
    UE3_TRY(silentNode(what, e.text, e.seconds, e.sets, e.transition));
    if (!e.skippable) {
      return Error(what + " is silent, so it must be skippable, as vanilla's all are");
    }
  }
  for (const ReplySpec &r : s.replies) {
    std::string what = "reply " + std::to_string(r.id);
    if (!r.silent) {
      spoken = true;
      continue;
    }
    if (r.type != "REPLY_AUTOCONTINUE") {
      return Error(what + " is silent, which only an auto-continue reply may be");
    }
    UE3_TRY(silentNode(what, r.text, r.seconds, r.sets, r.transition));
  }
  if (!spoken) {
    return Error("a conversation needs a node that isn't silent");
  }
  if (s.silent) {
    for (const EntrySpec &e : s.entries) {
      if (!e.silent && e.text == *s.silent) {
        return Error("entry " + std::to_string(e.id) + "'s text is the silent id");
      }
    }
    for (const ReplySpec &r : s.replies) {
      if (!r.silent && r.text == *s.silent) {
        return Error("reply " + std::to_string(r.id) + "'s text is the silent id");
      }
    }
  }
  return Status();
}

Result<ConversationSpec> readConversationSpec(std::string_view json)
{
  UE3_TRY_ASSIGN(Json doc, Json::parse(json));
  Fields f(doc, "the spec");
  UE3_TRY(f.checkObject());
  UE3_TRY(f.only({"level", "template", "templateConversation", "package", "name",
                  "resRefId", "sequence", "after", "afterOutput", "beforeStart", "startLike",
                  "stage", "conditional", "played", "diagnostics", "faceSets", "entries",
                  "replies"}));
  ConversationSpec s;
  UE3_TRY(f.string("level", s.level));
  UE3_TRY(f.string("template", s.templatePackage));
  UE3_TRY(f.string("templateConversation", s.templateConversation));
  UE3_TRY(f.string("package", s.package));
  UE3_TRY(f.string("name", s.name));
  UE3_TRY(f.int32("resRefId", s.resRefId));
  UE3_TRY(f.string("sequence", s.sequence));
  UE3_TRY(f.optionalInt32("after", s.after));
  if (f.get("afterOutput")) {
    std::string out;
    UE3_TRY(f.string("afterOutput", out));
    s.afterOutput = out;
  }
  UE3_TRY(f.boolean("beforeStart", s.beforeStart));
  UE3_TRY(f.string("startLike", s.startLike));
  UE3_TRY(f.string("stage", s.stage, false));
  UE3_TRY(f.int32("conditional", s.conditional));
  UE3_TRY(f.int32("played", s.played));

  if (const Json *d = f.get("diagnostics")) {
    Fields df(*d, "diagnostics");
    UE3_TRY(df.checkObject());
    UE3_TRY(df.only({"out", "failed", "preloadDone"}));
    Diagnostics diag;
    UE3_TRY(df.optionalInt32("out", diag.out));
    UE3_TRY(df.optionalInt32("failed", diag.failed));
    UE3_TRY(df.optionalInt32("preloadDone", diag.preloadDone));
    s.diagnostics = diag;
  }
  if (const Json *fs = f.get("faceSets")) {
    Fields ff(*fs, "faceSets");
    UE3_TRY(ff.checkObject());
    UE3_TRY(ff.only({"male", "female", "nonSpeaker"}));
    FaceSets sets;
    UE3_TRY(strings(ff.get("male"), "faceSets.male", sets.male));
    UE3_TRY(strings(ff.get("female"), "faceSets.female", sets.female));
    UE3_TRY(ff.string("nonSpeaker", sets.nonSpeaker));
    s.faceSets = std::move(sets);
  }

  const Json *entries = f.get("entries");
  if (!entries || entries->kind() != Json::Kind::Array) {
    return Error("the spec needs a list of entries");
  }
  for (size_t i = 0; i < entries->items().size(); i++) {
    EntrySpec e;
    UE3_TRY(readEntry(entries->items()[i], i, e));
    s.entries.push_back(std::move(e));
  }
  if (const Json *replies = f.get("replies")) {
    if (replies->kind() != Json::Kind::Array) {
      return Error("the spec's replies isn't a list");
    }
    for (size_t i = 0; i < replies->items().size(); i++) {
      ReplySpec r;
      UE3_TRY(readReply(replies->items()[i], i, r));
      s.replies.push_back(std::move(r));
    }
  }
  UE3_TRY(checkConversationSpec(s));
  return s;
}

} // namespace melevel::app
