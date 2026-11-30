#include "app/voice_speakers.h"

#include "kismet/builder.h"

#include "ue3/level.h"
#include "ue3/package_builder.h"
#include "ue3/properties.h"
#include "ue3/values.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace melevel::app {

using namespace ue3;
using namespace ue3::values;

namespace {

constexpr uint64_t kPoiFlags = 0x0207000100000000ull;
constexpr uint64_t kModuleFlags = 0x0007000100000000ull;
constexpr int32_t kNoNetIndex = -1;

std::string lower(std::string t)
{
  std::transform(t.begin(), t.end(), t.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return t;
}

/** Reads exports' properties as needed. */
class Reader {
public:
  Reader(const Package &p, Schemas &schemas) : p_(p), schemas_(schemas) {}

  Result<const std::vector<Property> *> props(ObjectIndex i)
  {
    if (i <= 0 || size_t(i) > p_.exports.size()) {
      return Error("no export " + std::to_string(i));
    }
    auto it = read_.find(i);
    if (it == read_.end()) {
      UE3_TRY_ASSIGN(ExportProperties r, readExportProperties(p_, size_t(i) - 1, schemas_));
      it = read_.emplace(i, std::move(r)).first;
    }
    return &it->second.props;
  }

  /** An export's binary, the bytes after its tagged list. */
  Result<std::span<const uint8_t>> binary(ObjectIndex i)
  {
    UE3_TRY(props(i).status());
    auto data = p_.exportData(size_t(i) - 1);
    return data.subspan(read_.at(i).end);
  }

  std::string className(ObjectIndex i) const
  {
    return i > 0 ? p_.className(p_.exports[size_t(i) - 1].classIndex) : "";
  }

  /** The `PersistentLevel` Level export. */
  Result<ObjectIndex> persistentLevel() const
  {
    ObjectIndex found = 0;
    for (size_t i = 0; i < p_.exports.size(); i++) {
      ObjectIndex at = ObjectIndex(i + 1);
      if (className(at) == "Level" && p_.objectName(at) == "PersistentLevel") {
        if (found) {
          return Error("the package has two PersistentLevels");
        }
        found = at;
      }
    }
    if (!found) {
      return Error("the package has no PersistentLevel");
    }
    return found;
  }

  Result<std::vector<ObjectIndex>> actors()
  {
    UE3_TRY_ASSIGN(ObjectIndex level, persistentLevel());
    UE3_TRY_ASSIGN(auto bin, binary(level));
    UE3_TRY_ASSIGN(LevelActors la, readLevelActors(bin));
    return la.actors;
  }

  /** An actor's tag, lower case, if it has one. */
  std::optional<std::string> tag(ObjectIndex i)
  {
    auto p = props(i);
    if (!p.ok()) {
      return std::nullopt;
    }
    const Property *t = find(*p.value(), "Tag");
    return t ? std::optional<std::string>(lower(p_.nameText(t->value.name))) : std::nullopt;
  }

  std::optional<std::array<float, 3>> location(ObjectIndex i)
  {
    auto p = props(i);
    if (!p.ok()) {
      return std::nullopt;
    }
    const Property *l = find(*p.value(), "location");
    if (!l) {
      return std::nullopt;
    }
    std::array<float, 3> out{};
    const char *axes[] = {"X", "Y", "Z"};
    for (size_t k = 0; k < 3; k++) {
      const Property *m = find(l->value.props, axes[k]);
      out[k] = m ? m->value.f : 0.f;
    }
    return out;
  }

  /** The placed BioStage on the `Stage` link of `spec`'s `startLike` start, or 0. */
  ObjectIndex startStage(const ConversationSpec &spec)
  {
    ObjectIndex seq = 0;
    for (size_t i = 0; i < p_.exports.size(); i++) {
      ObjectIndex at = ObjectIndex(i + 1);
      if (className(at) == "Sequence" && p_.objectName(at) == spec.sequence) {
        seq = seq ? -1 : at;
      }
    }
    auto sp = seq > 0 ? props(seq) : Result<const std::vector<Property> *>(Error("none"));
    const Property *objects = sp.ok() ? find(*sp.value(), "SequenceObjects") : nullptr;
    if (!objects) {
      return 0;
    }
    for (const Value &o : objects->value.items) {
      if (className(o.i) != "SFXSeqAct_StartConversation") {
        continue;
      }
      auto op = props(o.i);
      const Property *conv = op.ok() ? find(*op.value(), "Conv") : nullptr;
      if (!conv || conv->value.i == 0 || p_.objectName(conv->value.i) != spec.startLike) {
        continue;
      }
      const Property *vars = find(*op.value(), "VariableLinks");
      for (const Value &link : vars ? vars->value.items : std::vector<Value>{}) {
        const Property *desc = find(link.props, "LinkDesc");
        const Property *linked = find(link.props, "LinkedVariables");
        if (!desc || desc->value.str.text != "Stage" || !linked ||
            linked->value.items.empty()) {
          continue;
        }
        auto vp = props(linked->value.items[0].i);
        const Property *obj = vp.ok() ? find(*vp.value(), "ObjValue") : nullptr;
        if (obj && className(obj->value.i) == "BioStage" && location(obj->value.i)) {
          return obj->value.i;
        }
      }
    }
    return 0;
  }

private:
  const Package &p_;
  Schemas &schemas_;
  std::map<ObjectIndex, ExportProperties> read_;
};

} // namespace

Result<std::vector<VoiceActor>> levelVoices(const GraphLevel &level, const Package &host,
                                            Schemas &schemas, const Probe &probe)
{
  Reader r(host, schemas);
  std::vector<VoiceActor> out;
  std::map<std::string, size_t> byTag;
  std::map<std::string, std::array<float, 3>> probed;
  for (const ConversationSpec &c : level.conversations) {
    auto p = probe.find(c.package + "." + c.name);
    for (const SpeakerSpec &sp : c.speakers) {
      if (sp.binding != "voice") {
        continue;
      }
      std::string key = lower(sp.tag);
      if (p != probe.end()) {
        if (auto at = p->second.locations.find(sp.tag); at != p->second.locations.end()) {
          auto [it, added] = probed.emplace(key, at->second);
          if (!added && it->second != at->second) {
            return Error("the probe places the voice " + sp.tag + " in two places");
          }
        }
      }
      if (byTag.count(key)) {
        continue; // the graph reader has checked the names agree
      }
      VoiceActor v;
      v.tag = sp.tag;
      v.name = sp.name;
      v.placed = "origin";
      if (ObjectIndex stage = r.startStage(c)) {
        std::array<float, 3> at = *r.location(stage);
        at[2] += kVoiceAboveStage;
        v.location = at;
        v.placed = "stage";
      }
      byTag[key] = out.size();
      out.push_back(std::move(v));
    }
  }
  for (const auto &[key, at] : probed) {
    out[byTag.at(key)].location = at;
    out[byTag.at(key)].placed = "probe";
  }
  if (!out.empty()) {
    UE3_TRY_ASSIGN(std::vector<ObjectIndex> actors, r.actors());
    for (ObjectIndex a : actors) {
      std::optional<std::string> tag = a > 0 ? r.tag(a) : std::nullopt;
      if (tag && byTag.count(*tag)) {
        return Error("the voice " + out[byTag.at(*tag)].tag + "'s tag is already " +
                     host.objectPath(a) + "'s, in " + level.level);
      }
    }
  }
  return out;
}

Result<PackageEdits> writeVoiceActors(const std::vector<VoiceActor> &voices,
                                      const Package &host, Schemas &schemas)
{
  PackageBuilder b(host);
  kismet::KismetBuilder k(b, schemas);
  Reader r(host, schemas);
  UE3_TRY_ASSIGN(ObjectIndex level, r.persistentLevel());
  UE3_TRY_ASSIGN(ObjectIndex poiClass, k.ensureClass("SFXPointOfInterest", "SFXGame"));
  UE3_TRY_ASSIGN(ObjectIndex moduleClass, k.ensureClass("SFXSimpleUseModule", "SFXGame"));
  UE3_TRY(k.importPath("SFXGame.Default__SFXPointOfInterest", "SFXPointOfInterest", "SFXGame")
              .status());
  UE3_TRY_ASSIGN(ObjectIndex archetype,
                 k.importPath("SFXGame.Default__SFXPointOfInterest.tempSelectionModule",
                              "SFXSimpleUseModule", "SFXGame"));

  std::vector<ObjectIndex> added;
  for (const VoiceActor &v : voices) {
    ExportEntry poi;
    poi.classIndex = poiClass;
    poi.outer = level;
    poi.name = k.nextIndexedName("SFXPointOfInterest");
    poi.objectFlags = kPoiFlags;
    ObjectIndex at = b.addExport(poi, {}, ExportPrefix{kNoNetIndex, true});

    ExportEntry module;
    module.classIndex = moduleClass;
    module.outer = at;
    module.name = b.exactName("tempSelectionModule");
    module.archetype = archetype;
    module.objectFlags = kModuleFlags;
    std::vector<Property> moduleProps;
    if (v.name) {
      moduleProps.push_back(prop("m_srGameName", stringRefValue(*v.name)));
    }
    moduleProps.push_back(prop("m_bTargetable", boolValue(false)));
    ObjectIndex mod = b.addExport(module, std::move(moduleProps), ExportPrefix{kNoNetIndex});

    UE3_TRY_ASSIGN(std::vector<Property> * pp, b.properties(at, schemas));
    pp->push_back(prop("Modules", arrayValue({objectValue(mod)})));
    pp->push_back(prop("location", structValue("Vector", {prop("X", floatValue(v.location[0])),
                                                          prop("Y", floatValue(v.location[1])),
                                                          prop("Z", floatValue(v.location[2]))})));
    pp->push_back(prop("Tag", nameValue(b.nameRef(v.tag))));
    added.push_back(at);
  }
  UE3_TRY(b.editBinary(level, [added](std::vector<uint8_t> &binary) {
    return appendLevelActors(binary, added);
  }));
  return b.finish(schemas);
}

Result<std::vector<std::string>> checkVoiceActors(const std::vector<VoiceActor> &voices,
                                                  const Package &level, Schemas &schemas)
{
  std::vector<std::string> problems;
  if (voices.empty()) {
    return problems;
  }
  Reader r(level, schemas);
  UE3_TRY_ASSIGN(std::vector<ObjectIndex> actors, r.actors());
  for (const VoiceActor &v : voices) {
    std::string what = "voice " + v.tag;
    std::vector<ObjectIndex> found;
    for (ObjectIndex a : actors) {
      if (a > 0 && r.tag(a) == lower(v.tag)) {
        found.push_back(a);
      }
    }
    if (found.size() != 1) {
      problems.push_back(what + ": " + std::to_string(found.size()) +
                         " actors in the level's Actors have its tag, not one");
      continue;
    }
    ObjectIndex poi = found[0];
    if (r.className(poi) != "SFXPointOfInterest") {
      problems.push_back(what + "'s actor is a " + r.className(poi) + ", not a POI");
      continue;
    }
    if (r.location(poi) != v.location) {
      problems.push_back(what + "'s actor isn't where it was put");
    }
    UE3_TRY_ASSIGN(const std::vector<Property> *pp, r.props(poi));
    const Property *modules = find(*pp, "Modules");
    if (!modules || modules->value.items.size() != 1 ||
        r.className(modules->value.items[0].i) != "SFXSimpleUseModule") {
      problems.push_back(what + "'s actor doesn't have one SFXSimpleUseModule");
      continue;
    }
    UE3_TRY_ASSIGN(const std::vector<Property> *mp, r.props(modules->value.items[0].i));
    const Property *name = find(*mp, "m_srGameName");
    std::optional<int32_t> got = name ? std::optional<int32_t>(name->value.i) : std::nullopt;
    if (got != v.name) {
      problems.push_back(what + "'s module names " +
                         (got ? std::to_string(*got) : std::string("nothing")));
    }
    const Property *targetable = find(*mp, "m_bTargetable");
    if (!targetable || targetable->value.i != 0) {
      problems.push_back(what + "'s module leaves the actor targetable");
    }
  }
  return problems;
}

Result<bool> levelChangedOnlyByVoices(const std::vector<VoiceActor> &voices,
                                      const Package &host, const Package &level,
                                      Schemas &schemas)
{
  Reader h(host, schemas), l(level, schemas);
  UE3_TRY_ASSIGN(ObjectIndex at, h.persistentLevel());
  UE3_TRY_ASSIGN(ObjectIndex at2, l.persistentLevel());
  if (at != at2) {
    return false;
  }
  UE3_TRY_ASSIGN(auto hostBin, h.binary(at));
  UE3_TRY_ASSIGN(auto levelBin, l.binary(at));
  UE3_TRY_ASSIGN(LevelActors before, readLevelActors(hostBin));
  UE3_TRY_ASSIGN(LevelActors after, readLevelActors(levelBin));
  size_t n = before.actors.size();
  if (after.self != before.self || after.actors.size() < n ||
      !std::equal(before.actors.begin(), before.actors.end(), after.actors.begin())) {
    return false;
  }
  std::map<std::string, int> tags;
  for (const VoiceActor &v : voices) {
    tags[lower(v.tag)] = 0;
  }
  for (size_t k = n; k < after.actors.size(); k++) {
    ObjectIndex a = after.actors[k];
    std::optional<std::string> tag = l.tag(a);
    if (size_t(a) <= host.exports.size() || l.className(a) != "SFXPointOfInterest" || !tag ||
        !tags.count(*tag) || tags[*tag]++) {
      return false;
    }
  }
  // Everything after the actors, and everything before the binary, as it was.
  size_t hostRest = 8 + 4 * n, levelRest = 8 + 4 * after.actors.size();
  auto hostData = host.exportData(size_t(at) - 1);
  auto levelData = level.exportData(size_t(at) - 1);
  size_t hostPre = hostData.size() - hostBin.size(), levelPre = levelData.size() -
                                                                levelBin.size();
  return hostPre == levelPre &&
         std::equal(hostData.begin(), hostData.begin() + std::ptrdiff_t(hostPre),
                    levelData.begin()) &&
         std::equal(hostBin.begin() + std::ptrdiff_t(hostRest), hostBin.end(),
                    levelBin.begin() + std::ptrdiff_t(levelRest), levelBin.end());
}

} // namespace melevel::app
