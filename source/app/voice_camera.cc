#include "app/voice_camera.h"

#include "app/export_reader.h"

#include "ue3/values.h"

#include <algorithm>
#include <set>
#include <tuple>

namespace melevel::app {

using namespace ue3;

namespace {

/** Digits at `at`, as a number, moving `at` past them; none if there are none. */
std::optional<int32_t> digits(std::string_view s, size_t &at)
{
  int64_t n = 0;
  size_t from = at;
  while (at < s.size() && s[at] >= '0' && s[at] <= '9' && at - from < 9) {
    n = n * 10 + (s[at] - '0');
    at++;
  }
  return at > from ? std::optional<int32_t>(int32_t(n)) : std::nullopt;
}

/** The variant as a number when it is all digits, for ordering. */
std::optional<int32_t> numericVariant(const std::string &variant)
{
  size_t at = 0;
  std::optional<int32_t> n = digits(variant, at);
  return n && at == variant.size() ? n : std::nullopt;
}

/** The stage's cameras, its nodes and vanilla's shots on its start. */
struct Staging {
  /** Why there are no cameras, if there are none. */
  std::string problem;
  std::vector<std::string> cameras;
  std::optional<int32_t> playerNode, ownerNode;
  std::map<std::string, int32_t> tagNodes;
  std::map<std::string, int32_t> playerUses, ownerUses;
};

/** The tag a variable finds or holds, lower case. */
std::optional<std::string> variableTag(ExportReader &r, ObjectIndex var)
{
  if (const Property *find = r.find(var, "m_sObjectTagToFind")) {
    return lowerAscii(r.package().nameText(find->value.name));
  }
  if (const Property *obj = r.find(var, "ObjValue"); obj && obj->value.i > 0) {
    return r.tag(obj->value.i);
  }
  return std::nullopt;
}

/** The placed stage on `start`'s Stage link, or 0. */
ObjectIndex boundStage(ExportReader &r, ObjectIndex start)
{
  for (ObjectIndex var : r.linked(start, "Stage")) {
    const Property *obj = r.find(var, "ObjValue");
    if (obj && r.className(obj->value.i) == "BioStage" && r.location(obj->value.i)) {
      return obj->value.i;
    }
  }
  return 0;
}

std::vector<std::string> stageCameras(ExportReader &r, ObjectIndex stage)
{
  ObjectIndex arch = r.package().exports[size_t(stage) - 1].archetype;
  const Property *list = arch > 0 ? r.find(arch, "m_aCameraList") : nullptr;
  if (!list) {
    list = r.find(stage, "m_aCameraList");
  }
  std::vector<std::string> out;
  for (const Value &c : list ? list->value.items : std::vector<Value>{}) {
    if (const Property *tag = values::find(c.props, "nmCameraTag")) {
      out.push_back(r.package().nameText(tag->value.name));
    }
  }
  return out;
}

void readNodes(ExportReader &r, ObjectIndex start, Staging &s)
{
  std::vector<ObjectIndex> owner = r.linked(start, "Owner");
  std::optional<std::string> ownerTag;
  if (!owner.empty()) {
    ownerTag = variableTag(r, owner[0]);
  }
  const Property *links = r.find(start, "VariableLinks");
  for (const Value &link : links ? links->value.items : std::vector<Value>{}) {
    const Property *d = values::find(link.props, "LinkDesc");
    const Property *vars = values::find(link.props, "LinkedVariables");
    std::string_view desc = d ? std::string_view(d->value.str.text) : "";
    size_t at = 4;
    std::optional<int32_t> node =
        desc.starts_with("Node") ? digits(desc, at) : std::optional<int32_t>();
    if (!node || at != desc.size() || !vars) {
      continue;
    }
    for (const Value &v : vars->value.items) {
      std::optional<std::string> tag = variableTag(r, v.i);
      if (r.className(v.i) == "SeqVar_Player" && !s.playerNode) {
        s.playerNode = node;
      }
      bool isOwner = std::find(owner.begin(), owner.end(), v.i) != owner.end() ||
                     (ownerTag && tag == ownerTag);
      if (isOwner && !s.ownerNode) {
        s.ownerNode = node;
      }
      if (tag) {
        s.tagNodes.emplace(*tag, *node);
      }
    }
  }
}

/** The first camera of each switch track on a node's InterpData, up to 4 links on. */
std::vector<std::string> nodeCameras(ExportReader &r, ObjectIndex convNode)
{
  std::vector<std::string> out;
  std::vector<ObjectIndex> frontier{convNode};
  std::set<ObjectIndex> seen;
  for (int depth = 0; depth < 4 && !frontier.empty(); depth++) {
    std::vector<ObjectIndex> next;
    for (ObjectIndex x : frontier) {
      if (!seen.insert(x).second) {
        continue;
      }
      if (r.className(x) != "SeqAct_Interp") {
        for (ObjectIndex o : r.outputs(x)) {
          next.push_back(o);
        }
        continue;
      }
      for (ObjectIndex data : r.linked(x, "Data")) {
        const Property *groups = r.className(data) == "InterpData"
                                     ? r.find(data, "InterpGroups")
                                     : nullptr;
        for (const Value &g : groups ? groups->value.items : std::vector<Value>{}) {
          const Property *tracks = r.find(g.i, "InterpTracks");
          for (const Value &t : tracks ? tracks->value.items : std::vector<Value>{}) {
            if (r.className(t.i) != "BioEvtSysTrackSwitchCamera") {
              continue;
            }
            const Property *cams = r.find(t.i, "m_aCameras");
            if (cams && !cams->value.items.empty()) {
              const Property *n =
                  values::find(cams->value.items[0].props, "nmStageSpecificCam");
              if (n) {
                out.push_back(r.package().nameText(n->value.name));
              }
            }
          }
        }
      }
    }
    frontier = std::move(next);
  }
  return out;
}

int32_t intOf(const std::vector<Property> &props, std::string_view name, int32_t otherwise)
{
  const Property *p = values::find(props, name);
  return p ? p->value.i : otherwise;
}

bool boolOf(const std::vector<Property> &props, std::string_view name)
{
  const Property *p = values::find(props, name);
  return p && p->value.i != 0;
}

/** The `BioSeqEvt_ConvNode`s of conversation `res` in `r`'s package, by node id. */
std::map<int32_t, ObjectIndex> convNodes(ExportReader &r, int32_t res)
{
  std::map<int32_t, ObjectIndex> nodes;
  for (size_t i = 0; i < r.package().exports.size(); i++) {
    ObjectIndex at = ObjectIndex(i + 1);
    if (r.className(at) != "BioSeqEvt_ConvNode") {
      continue;
    }
    auto p = r.props(at);
    if (p.ok() && intOf(*p.value(), "m_nConvResRefID", -1) == res) {
      nodes.emplace(intOf(*p.value(), "m_nNodeID", -1), at);
    }
  }
  return nodes;
}

/**
 * Vanilla's camera uses on the owner's entries and Shepard's replies. The conversation's
 * node Kismet is in its own package, beside it in the template (vanilla's `_LOC_`
 * packages hold both); the host is tried too.
 */
void readVanillaShots(ExportReader &host, ExportReader &tpl, const std::string &startLike,
                      Staging &s)
{
  ObjectIndex conv = 0;
  const Package &t = tpl.package();
  for (size_t i = 0; i < t.exports.size() && !conv; i++) {
    ObjectIndex at = ObjectIndex(i + 1);
    if (tpl.className(at) == "BioConversation" &&
        lowerAscii(t.objectName(at)) == lowerAscii(startLike)) {
      conv = at;
    }
  }
  const Property *res = conv ? tpl.find(conv, "m_nResRefID") : nullptr;
  if (!res) {
    return;
  }
  ExportReader *in = &tpl;
  std::map<int32_t, ObjectIndex> nodes = convNodes(tpl, res->value.i);
  if (nodes.empty()) {
    in = &host;
    nodes = convNodes(host, res->value.i);
  }
  std::map<std::string, std::string> known;
  for (const std::string &c : s.cameras) {
    known.emplace(lowerAscii(c), c);
  }
  auto count = [&](const Value &line, std::map<std::string, int32_t> &uses) {
    auto node = nodes.find(intOf(line.props, "nExportID", -1));
    if (node == nodes.end() || boolOf(line.props, "bAmbient")) {
      return;
    }
    std::vector<std::string> cams = nodeCameras(*in, node->second);
    for (const std::string &c : cams) {
      if (auto k = known.find(lowerAscii(c)); k != known.end()) {
        uses[k->second]++;
        return;
      }
    }
  };
  if (const Property *entries = tpl.find(conv, "m_EntryList")) {
    for (const Value &e : entries->value.items) {
      if (intOf(e.props, "nSpeakerIndex", 0) == kOwnerSpeaker) {
        count(e, s.ownerUses);
      }
    }
  }
  if (const Property *replies = tpl.find(conv, "m_ReplyList")) {
    for (const Value &rep : replies->value.items) {
      count(rep, s.playerUses);
    }
  }
}

} // namespace

std::optional<CameraName> readCameraName(std::string_view name)
{
  std::string n = lowerAscii(name);
  if (!n.starts_with("cam")) {
    return std::nullopt;
  }
  size_t at = 3;
  std::optional<int32_t> a = digits(n, at);
  if (!a || at >= n.size() || n[at] != '_') {
    return std::nullopt;
  }
  at++;
  std::optional<int32_t> b = digits(n, at);
  if (!b || at + 1 >= n.size() || n[at] != '_') {
    return std::nullopt;
  }
  return CameraName{*a, *b, std::string(name.substr(at + 1))};
}

CameraChoice chooseCamera(const CameraCandidates &c)
{
  if (!c.vanillaUses.empty()) {
    std::vector<std::pair<std::string, int32_t>> pool;
    for (const auto &[name, uses] : c.vanillaUses) {
      std::optional<CameraName> n = readCameraName(name);
      if (c.node && n && n->framed == *c.node) {
        pool.emplace_back(name, uses);
      }
    }
    if (pool.empty()) {
      pool.assign(c.vanillaUses.begin(), c.vanillaUses.end());
    }
    // The map's order is by name, and max_element keeps the first of equals.
    auto best = std::max_element(pool.begin(), pool.end(), [](const auto &x, const auto &y) {
      return x.second < y.second;
    });
    return {best->first, "vanilla", best->second};
  }
  for (auto [target, partner] : {std::pair(c.node, c.other), std::pair(c.other, c.node)}) {
    if (!target) {
      continue;
    }
    std::vector<std::optional<int32_t>> pasts{0, std::nullopt};
    if (partner) {
      pasts.insert(pasts.begin(), partner);
    }
    for (std::optional<int32_t> past : pasts) {
      std::vector<std::tuple<bool, int32_t, std::string>> pool;
      for (const std::string &name : c.cameras) {
        std::optional<CameraName> n = readCameraName(name);
        if (!n || n->framed != *target || (past && n->past != *past)) {
          continue;
        }
        std::optional<int32_t> v = numericVariant(n->variant);
        pool.emplace_back(!v, v.value_or(0), name);
      }
      if (!pool.empty()) {
        return {std::get<2>(*std::min_element(pool.begin(), pool.end())), "name", 0};
      }
    }
  }
  return {"", "no camera frames the listener", 0};
}

Result<std::vector<VoiceCamera>> voiceCameras(const ConversationSpec &spec,
                                              const Package &host,
                                              const Package &templatePackage,
                                              Schemas &schemas,
                                              const ConversationProbe *probe)
{
  std::vector<const EntrySpec *> lines;
  for (const EntrySpec &e : spec.entries) {
    bool voice = e.speaker >= 0 && size_t(e.speaker) < spec.speakers.size() &&
                 spec.speakers[size_t(e.speaker)].binding == "voice";
    if (voice && !e.silent && !probeOf(probe, e.id).switchCamera) {
      lines.push_back(&e);
    }
  }
  std::vector<VoiceCamera> out;
  if (lines.empty()) {
    return out;
  }
  Staging s;
  ExportReader h(host, schemas);
  ObjectIndex start = h.startOf(spec.sequence, spec.startLike);
  if (!start) {
    return Error("no single start of " + spec.startLike + " in " + spec.sequence);
  }
  ObjectIndex stage = boundStage(h, start);
  if (spec.stage == "owner") {
    s.problem = "no stage bound";
  } else if (!stage) {
    s.problem = "no stage in the level";
  } else {
    s.cameras = stageCameras(h, stage);
    if (s.cameras.empty()) {
      s.problem = "no cameras";
    }
  }
  if (s.problem.empty()) {
    readNodes(h, start, s);
    ExportReader t(templatePackage, schemas);
    readVanillaShots(h, t, spec.startLike, s);
  }
  for (const EntrySpec *e : lines) {
    VoiceCamera v;
    v.node = e->id;
    if (!s.problem.empty()) {
      v.choice.reason = s.problem;
      out.push_back(std::move(v));
      continue;
    }
    CameraCandidates c;
    c.cameras = s.cameras;
    if (e->listener == kPlayerSpeaker) {
      c.node = s.playerNode, c.other = s.ownerNode, c.vanillaUses = s.playerUses;
    } else if (e->listener == kOwnerSpeaker) {
      c.node = s.ownerNode, c.other = s.playerNode, c.vanillaUses = s.ownerUses;
    } else if (e->listener >= 0 && size_t(e->listener) < spec.speakers.size()) {
      auto n = s.tagNodes.find(lowerAscii(spec.speakers[size_t(e->listener)].tag));
      if (n != s.tagNodes.end()) {
        c.node = n->second;
      }
      c.other = s.playerNode;
    }
    v.choice = chooseCamera(c);
    out.push_back(std::move(v));
  }
  return out;
}

ConversationProbe withVoiceCameras(const ConversationProbe *probe,
                                   const std::vector<VoiceCamera> &cameras)
{
  ConversationProbe out = probe ? *probe : ConversationProbe{};
  for (const VoiceCamera &v : cameras) {
    if (!v.choice.camera.empty()) {
      out.nodes[v.node].switchCamera = v.choice.camera;
    }
  }
  return out;
}

} // namespace melevel::app
