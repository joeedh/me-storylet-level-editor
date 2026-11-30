#include "app/voice_speakers.h"

#include "app/export_reader.h"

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

/** The placed BioStage on the `Stage` link of `spec`'s `startLike` start, or 0. */
ObjectIndex startStage(ExportReader &r, const ConversationSpec &spec)
{
  ObjectIndex start = r.startOf(spec.sequence, spec.startLike);
  for (ObjectIndex var : start ? r.linked(start, "Stage") : std::vector<ObjectIndex>{}) {
    const Property *obj = r.find(var, "ObjValue");
    if (obj && r.className(obj->value.i) == "BioStage" && r.location(obj->value.i)) {
      return obj->value.i;
    }
  }
  return 0;
}

} // namespace

Result<std::vector<VoiceActor>> levelVoices(const GraphLevel &level, const Package &host,
                                            Schemas &schemas, const Probe &probe)
{
  ExportReader r(host, schemas);
  std::vector<VoiceActor> out;
  std::map<std::string, size_t> byTag;
  std::map<std::string, std::array<float, 3>> probed;
  for (const ConversationSpec &c : level.conversations) {
    auto p = probe.find(c.package + "." + c.name);
    for (const SpeakerSpec &sp : c.speakers) {
      if (sp.binding != "voice") {
        continue;
      }
      std::string key = lowerAscii(sp.tag);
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
      if (ObjectIndex stage = startStage(r, c)) {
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
  ExportReader r(host, schemas);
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
    pp->push_back(prop("location",
                       structValue("Vector", {prop("X", floatValue(v.location[0])),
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
  ExportReader r(level, schemas);
  UE3_TRY_ASSIGN(std::vector<ObjectIndex> actors, r.actors());
  for (const VoiceActor &v : voices) {
    std::string what = "voice " + v.tag;
    std::vector<ObjectIndex> found;
    for (ObjectIndex a : actors) {
      if (a > 0 && r.tag(a) == lowerAscii(v.tag)) {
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
  ExportReader h(host, schemas), l(level, schemas);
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
    tags[lowerAscii(v.tag)] = 0;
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
