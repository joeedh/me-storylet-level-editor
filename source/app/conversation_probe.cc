#include "app/conversation_probe.h"

#include "app/json_fields.h"

#include <charconv>

namespace melevel::app {

namespace {

using ue3::Error;
using ue3::Result;
using ue3::Status;

constexpr int64_t kProbeVersion = 1;

Result<NodeProbe> readNode(const Json &value, const std::string &where)
{
  Fields f(value, where);
  UE3_TRY(f.checkObject());
  UE3_TRY(f.only({"nonTextLine", "subtitle", "voTrack", "completedSets"}));
  NodeProbe n;
  if (f.get("nonTextLine")) {
    bool b = false;
    UE3_TRY(f.boolean("nonTextLine", b));
    n.nonTextLine = b;
  }
  UE3_TRY(f.optionalInt32("subtitle", n.subtitle));
  UE3_TRY(f.boolean("voTrack", n.voTrack));
  UE3_TRY(f.optionalInt32("completedSets", n.completedSets));
  if ((n.subtitle && *n.subtitle <= 0) || (n.completedSets && *n.completedSets < 0)) {
    return Error(where + ": a string id must be positive, and a bool not negative");
  }
  return n;
}

} // namespace

std::vector<std::string> NodeProbe::describe() const
{
  std::vector<std::string> out;
  if (nonTextLine) {
    out.push_back(*nonTextLine ? "nonTextLine=true" : "nonTextLine=false");
  }
  if (subtitle) {
    out.push_back("subtitle=" + std::to_string(*subtitle));
  }
  if (!voTrack) {
    out.push_back("voTrack=false");
  }
  if (completedSets) {
    out.push_back("completedSets=" + std::to_string(*completedSets));
  }
  return out;
}

Result<Probe> readProbe(std::string_view json)
{
  UE3_TRY_ASSIGN(Json doc, Json::parse(json));
  Fields top(doc, "the probe");
  UE3_TRY(top.checkObject());
  UE3_TRY(top.exactly({"version", "conversations"}));
  std::optional<int32_t> version;
  UE3_TRY(top.optionalInt32("version", version));
  if (version != kProbeVersion) {
    return Error("the probe's version must be " + std::to_string(kProbeVersion));
  }
  const Json *convs = top.get("conversations");
  if (!convs || convs->kind() != Json::Kind::Object) {
    return Error("the probe's conversations aren't an object");
  }
  Probe out;
  for (const auto &[name, nodes] : convs->members()) {
    if (out.count(name)) {
      return Error("the probe gives " + name + " twice");
    }
    if (nodes.kind() != Json::Kind::Object) {
      return Error("the probe's " + name + " isn't an object");
    }
    ConversationProbe &c = out[name];
    for (const auto &[key, value] : nodes.members()) {
      int32_t id = 0;
      auto [end, ec] = std::from_chars(key.data(), key.data() + key.size(), id);
      if (ec != std::errc() || end != key.data() + key.size()) {
        return Error("the probe's " + name + " has a key that isn't a node id: " + key);
      }
      if (c.count(id)) {
        return Error("the probe's " + name + " gives node " + key + " twice");
      }
      UE3_TRY_ASSIGN(c[id], readNode(value, name + " node " + key));
    }
  }
  return out;
}

Status checkProbe(const Probe &probe, const std::vector<GraphLevel> &levels)
{
  for (const auto &[name, nodes] : probe) {
    const ConversationSpec *spec = nullptr;
    for (const GraphLevel &level : levels) {
      for (const ConversationSpec &c : level.conversations) {
        if (c.package + "." + c.name == name) {
          spec = &c;
        }
      }
    }
    if (!spec) {
      return Error("the probe's " + name + " isn't in the graph");
    }
    for (const auto &[id, node] : nodes) {
      std::string what = name + " node " + std::to_string(id);
      const EntrySpec *entry = nullptr;
      const ReplySpec *reply = nullptr;
      for (const EntrySpec &e : spec->entries) {
        entry = e.id == id ? &e : entry;
      }
      for (const ReplySpec &r : spec->replies) {
        reply = r.id == id ? &r : reply;
      }
      if (entry && reply) {
        return Error("the probe's " + what + " is both an entry and a reply");
      }
      if (!entry && !reply) {
        return Error("the probe's " + what + " isn't in the conversation");
      }
      if (entry ? entry->silent : reply->silent) {
        return Error("the probe's " + what + " is silent, so it has no Kismet to probe");
      }
      if (reply && (node.nonTextLine || node.subtitle || !node.voTrack)) {
        return Error("the probe's " + what + " is a reply: only completedSets applies");
      }
    }
  }
  return Status();
}

bool entryNonTextLine(const EntrySpec &entry, const NodeProbe &probe)
{
  return probe.nonTextLine.value_or(entry.skippable && !entry.silent);
}

const NodeProbe &probeOf(const ConversationProbe *probe, int32_t node)
{
  static const NodeProbe plain;
  if (!probe) {
    return plain;
  }
  auto it = probe->find(node);
  return it == probe->end() ? plain : it->second;
}

} // namespace melevel::app
