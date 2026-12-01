#include "app/conversation_probe.h"

#include "app/json_fields.h"

#include <algorithm>
#include <charconv>
#include <climits>

namespace melevel::app {

namespace {

using ue3::Error;
using ue3::Result;
using ue3::Status;

constexpr int64_t kProbeVersion = 2;

Result<NodeProbe> readNode(const Json &value, const std::string &where)
{
  Fields f(value, where);
  UE3_TRY(f.checkObject());
  UE3_TRY(f.only({"nonTextLine", "subtitle", "voTrack", "completedSets", "switchCamera",
                  "audio", "soundEvents"}));
  NodeProbe n;
  if (f.get("nonTextLine")) {
    bool b = false;
    UE3_TRY(f.boolean("nonTextLine", b));
    n.nonTextLine = b;
  }
  UE3_TRY(f.optionalInt32("subtitle", n.subtitle));
  UE3_TRY(f.boolean("voTrack", n.voTrack));
  UE3_TRY(f.optionalInt32("completedSets", n.completedSets));
  if (f.get("switchCamera")) {
    std::string cam;
    UE3_TRY(f.string("switchCamera", cam));
    if (cam.empty()) {
      return Error(where + ": switchCamera needs a camera's name");
    }
    n.switchCamera = cam;
  }
  if (f.get("audio")) {
    std::string file;
    UE3_TRY(f.string("audio", file));
    if (file.empty()) {
      return Error(where + ": audio needs a file");
    }
    n.audio = file;
  }
  if (const Json *events = f.get("soundEvents")) {
    for (const Json &e : events->items()) {
      if (!e.string() || e.string()->empty()) {
        return Error(where + ": soundEvents are events' paths");
      }
      n.soundEvents.push_back(std::string(*e.string()));
    }
    if (events->kind() != Json::Kind::Array || n.soundEvents.size() != 2) {
      return Error(where + ": soundEvents needs two paths, the male event's and the "
                           "female's");
    }
  }
  if (n.audio && !n.soundEvents.empty()) {
    return Error(where + ": audio and soundEvents both give the line's audio");
  }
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
  if (switchCamera) {
    out.push_back("switchCamera=" + *switchCamera);
  }
  if (audio) {
    out.push_back("audio=" + *audio);
  }
  if (!soundEvents.empty()) {
    out.push_back("soundEvents=" + soundEvents[0] + "," + soundEvents[1]);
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
    Fields cf(nodes, "the probe's " + name);
    UE3_TRY(cf.checkObject());
    UE3_TRY(cf.only({"nodes", "faceSetsFrom", "externalText", "locations"}));
    ConversationProbe &c = out[name];
    if (const Json *from = cf.get("faceSetsFrom")) {
      if (from->kind() != Json::Kind::Object) {
        return Error(cf.name() + "'s faceSetsFrom isn't an object");
      }
      for (const auto &[tag, other] : from->members()) {
        auto t = other.string();
        if (!t || t->empty()) {
          return Error(cf.name() + "'s faceSetsFrom gives " + tag + " no tag");
        }
        c.faceSetsFrom[tag] = *t;
      }
    }
    if (const Json *ext = cf.get("externalText")) {
      if (ext->kind() != Json::Kind::Array) {
        return Error(cf.name() + "'s externalText isn't a list");
      }
      for (const Json &item : ext->items()) {
        auto n = item.integer();
        if (!n || *n <= 0 || *n > INT32_MAX) {
          return Error(cf.name() + "'s externalText holds something other than a string id");
        }
        c.externalText.insert(int32_t(*n));
      }
    }
    if (const Json *locs = cf.get("locations")) {
      if (locs->kind() != Json::Kind::Object) {
        return Error(cf.name() + "'s locations isn't an object");
      }
      for (const auto &[tag, xyz] : locs->members()) {
        std::array<float, 3> at{};
        bool ok = xyz.kind() == Json::Kind::Array && xyz.items().size() == 3;
        for (size_t k = 0; ok && k < 3; k++) {
          auto v = xyz.items()[k].number();
          ok = v.has_value();
          at[k] = ok ? float(*v) : 0.f;
        }
        if (!ok) {
          return Error(cf.name() + "'s location for " + tag + " isn't [x, y, z]");
        }
        c.locations[tag] = at;
      }
    }
    const Json *nodeList = cf.get("nodes");
    if (nodeList && nodeList->kind() != Json::Kind::Object) {
      return Error(cf.name() + "'s nodes aren't an object");
    }
    for (const auto &[key, value] : nodeList ? nodeList->members()
                                             : std::vector<std::pair<std::string, Json>>{}) {
      int32_t id = 0;
      auto [end, ec] = std::from_chars(key.data(), key.data() + key.size(), id);
      if (ec != std::errc() || end != key.data() + key.size()) {
        return Error("the probe's " + name + " has a key that isn't a node id: " + key);
      }
      if (c.nodes.count(id)) {
        return Error("the probe's " + name + " gives node " + key + " twice");
      }
      UE3_TRY_ASSIGN(c.nodes[id], readNode(value, name + " node " + key));
    }
  }
  return out;
}

Status checkProbe(const Probe &probe, const std::vector<GraphLevel> &levels)
{
  for (const auto &[name, conv] : probe) {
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
    for (const auto &[tag, from] : conv.faceSetsFrom) {
      bool listed = std::any_of(spec->speakers.begin(), spec->speakers.end(),
                                [&](const SpeakerSpec &sp) { return sp.tag == tag; });
      if (!listed) {
        return Error("the probe's " + name + " gives face sets to " + tag +
                     ", which isn't a speaker");
      }
    }
    for (const auto &[tag, at] : conv.locations) {
      bool voice = std::any_of(spec->speakers.begin(), spec->speakers.end(),
                               [&](const SpeakerSpec &sp) {
                                 return sp.tag == tag && sp.binding == "voice";
                               });
      if (!voice) {
        return Error("the probe's " + name + " places " + tag + ", which isn't a voice");
      }
    }
    for (int32_t id : conv.externalText) {
      bool own = std::any_of(spec->strings.begin(), spec->strings.end(),
                             [&](const StringSpec &str) { return str.id == id; });
      if (own) {
        return Error("the probe's " + name + " gives " + std::to_string(id) +
                     " as external text, but the graph has a string for it");
      }
    }
    for (const auto &[id, node] : conv.nodes) {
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
      if (reply && (node.nonTextLine || node.subtitle || !node.voTrack || node.audio ||
                    !node.soundEvents.empty())) {
        return Error("the probe's " + what + " is a reply: only completedSets and "
                                             "switchCamera apply");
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
  auto it = probe->nodes.find(node);
  return it == probe->nodes.end() ? plain : it->second;
}

std::set<int32_t> externalText(const Probe &probe)
{
  std::set<int32_t> out;
  for (const auto &[name, conv] : probe) {
    out.insert(conv.externalText.begin(), conv.externalText.end());
  }
  return out;
}

std::string faceSetTag(const ConversationProbe *probe, const std::string &tag)
{
  if (probe) {
    auto it = probe->faceSetsFrom.find(tag);
    if (it != probe->faceSetsFrom.end()) {
      return it->second;
    }
  }
  return tag;
}

} // namespace melevel::app
