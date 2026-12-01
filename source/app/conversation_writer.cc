#include "app/conversation_writer.h"

#include "kismet/builder.h"
#include "ue3/package_builder.h"
#include "ue3/properties.h"
#include "ue3/values.h"

#include <algorithm>
#include <set>

namespace melevel::app {

namespace {

using namespace ue3;
using namespace ue3::values;
using kismet::KismetBuilder;
using kismet::OutputLink;
namespace Flags = kismet::ObjectFlags;

// The flags every vanilla conversation, node sequence and conversation package carries.
constexpr uint64_t kConversationFlags = 0xF000400080000ull;
constexpr uint64_t kNodeSequenceFlags = 0xF000500080000ull;
constexpr uint32_t kConversationPackageFlags = 0x20000005;

bool equalsNoCase(std::string_view a, std::string_view b)
{
  return a.size() == b.size() &&
         std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           auto low = [](char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; };
           return low(x) == low(y);
         });
}

/** The template's entry and reply structs and its face sets, read from its package. */
struct Template {
  Value entry, reply;
  FaceSets faceSets;
};

/**
 * A speaker's face sets in the template package: `FXA_<conv>_<tag>_M` and `_F`, both in
 * the same `<conv>_D` package, the first such pair in table order. Vanilla names every
 * speaker's set so (`docs/plans/2026-11-26-speakers.md`).
 */
Result<std::pair<std::string, std::string>> speakerFaceSets(const Package &tpl,
                                                            const std::string &tag)
{
  for (size_t i = 0; i < tpl.exports.size(); i++) {
    const ExportEntry &x = tpl.exports[i];
    if (tpl.className(x.classIndex) != "FaceFXAnimSet" || x.outer <= 0) {
      continue;
    }
    std::string outer = tpl.objectName(x.outer);
    if (outer.size() < 2 || !equalsNoCase(outer.substr(outer.size() - 2), "_D")) {
      continue;
    }
    std::string stem = "FXA_" + outer.substr(0, outer.size() - 2) + "_" + tag;
    if (!equalsNoCase(tpl.objectName(ObjectIndex(i + 1)), stem + "_M")) {
      continue;
    }
    std::string male = tpl.objectPath(ObjectIndex(i + 1));
    std::string female = male.substr(0, male.size() - 2) + "_F";
    for (size_t k = 0; k < tpl.exports.size(); k++) {
      if (equalsNoCase(tpl.objectPath(ObjectIndex(k + 1)), female) &&
          tpl.className(tpl.exports[k].classIndex) == "FaceFXAnimSet") {
        return std::pair{male, tpl.objectPath(ObjectIndex(k + 1))};
      }
    }
  }
  return Error("the template package has no face sets for speaker " + tag + " (FXA_<conv>_" +
               tag + "_M and _F)");
}

Result<Template> readTemplate(const ConversationSpec &spec, const Package &tpl,
                              Schemas &schemas, const ConversationProbe *probe)
{
  size_t index = tpl.exports.size();
  for (size_t i = 0; i < tpl.exports.size(); i++) {
    if (equalsNoCase(tpl.objectPath(ObjectIndex(i + 1)), spec.templateConversation)) {
      index = i;
      break;
    }
  }
  if (index == tpl.exports.size()) {
    return Error(spec.templatePackage + ": no " + spec.templateConversation);
  }
  UE3_TRY_ASSIGN(ExportProperties read, readExportProperties(tpl, index, schemas));
  Template t;
  const Property *entries = find(read.props, "m_EntryList");
  const Property *replies = find(read.props, "m_ReplyList");
  bool haveEntry = false, haveReply = false;
  // The first entry with replies, and the first REPLY_STANDARD reply.
  for (const Value &e : entries ? entries->value.items : std::vector<Value>{}) {
    const Property *links = find(e.props, "ReplyListNew");
    if (links && !links->value.items.empty()) {
      t.entry = e;
      haveEntry = true;
      break;
    }
  }
  for (const Value &r : replies ? replies->value.items : std::vector<Value>{}) {
    const Property *type = find(r.props, "ReplyType");
    if (type && tpl.nameText(type->value.name) == "REPLY_STANDARD") {
      t.reply = r;
      haveReply = true;
      break;
    }
  }
  if (!haveEntry || !haveReply) {
    return Error(spec.templateConversation + " has no entry with replies, or no "
                                             "REPLY_STANDARD reply, to copy");
  }
  if (spec.faceSets) {
    t.faceSets = *spec.faceSets;
    return t;
  }
  const Property *male = find(read.props, "m_aMaleFaceSets");
  const Property *female = find(read.props, "m_aFemaleFaceSets");
  const Property *non = find(read.props, "m_pNonSpeakerFaceFXSet");
  if (!male || !female || !non) {
    return Error(spec.templateConversation + " has no face sets to copy: give them in the "
                                             "spec");
  }
  for (const Value &v : male->value.items) {
    t.faceSets.male.push_back(tpl.objectPath(v.i));
  }
  for (const Value &v : female->value.items) {
    t.faceSets.female.push_back(tpl.objectPath(v.i));
  }
  t.faceSets.nonSpeaker = tpl.objectPath(non->value.i);
  // With speakers: Shepard's and the owner's slots from the template, then one per speaker.
  if (!spec.speakers.empty()) {
    if (t.faceSets.male.size() < 2 || t.faceSets.female.size() < 2) {
      return Error(spec.templateConversation + " has fewer than two face set slots");
    }
    t.faceSets.male.resize(2);
    t.faceSets.female.resize(2);
    for (const SpeakerSpec &sp : spec.speakers) {
      auto sets = speakerFaceSets(tpl, faceSetTag(probe, sp.tag));
      if (!sets.ok() && sp.binding == "voice") {
        // A voice's actor has no face to animate, so it takes the owner's sets.
        t.faceSets.male.push_back(t.faceSets.male[1]);
        t.faceSets.female.push_back(t.faceSets.female[1]);
        continue;
      }
      if (!sets.ok()) {
        return std::move(sets).takeError();
      }
      t.faceSets.male.push_back(sets.value().first);
      t.faceSets.female.push_back(sets.value().second);
    }
  }
  return t;
}

class Writer {
public:
  Writer(const ConversationSpec &spec, const Package &host, const Package &tpl,
         Schemas &schemas, const ConversationProbe *probe, const ConversationAudio *audio)
      : spec_(spec), probe_(probe), audio_(audio), tpl_(tpl), schemas_(schemas),
        package_(host), k_(package_, schemas)
  {
  }

  Result<ConversationEdits> run()
  {
    UE3_TRY_ASSIGN(Template t, readTemplate(spec_, tpl_, schemas_, probe_));
    // The template's structs, with their names moved into the host's table.
    UE3_TRY_ASSIGN(t.entry, k_.translate(tpl_, t.entry, nullptr));
    UE3_TRY_ASSIGN(t.reply, k_.translate(tpl_, t.reply, nullptr));
    if (package_.findExport(spec_.package + "." + spec_.name)) {
      return Error(spec_.package + "." + spec_.name + " is already in the level");
    }
    UE3_TRY(addConversation(t));
    UE3_TRY(addStartBranch());
    UE3_TRY_ASSIGN(out_.edits, package_.finish(schemas_));
    return std::move(out_);
  }

private:
  NameRef name(std::string_view text) { return package_.exactName(text); }

  Status addConversation(const Template &t)
  {
    UE3_TRY_ASSIGN(ObjectIndex packageClass, k_.ensureClass("Package", "Core"));
    ObjectIndex pkg = k_.createExport(name(spec_.package), packageClass, 0,
                                      Flags::LoadForAll | Flags::Public, {},
                                      kismet::kForcedExport);
    package_.newExport(pkg).packageFlags = kConversationPackageFlags;

    UE3_TRY_ASSIGN(ObjectIndex convClass, k_.ensureClass("BioConversation", "SFXGame"));
    ObjectIndex conv =
        k_.createExport(name(spec_.name), convClass, pkg, kConversationFlags, {});
    UE3_TRY_ASSIGN(std::vector<Property> seqProps,
                   k_.sequenceObjectDefaults("Engine.Sequence"));
    UE3_TRY_ASSIGN(ObjectIndex seqClass, k_.ensureClass("Sequence", "Engine"));
    ObjectIndex nodeSeq = k_.createExport(name("Node_Data_Sequence"), seqClass, pkg,
                                          kNodeSequenceFlags, std::move(seqProps));
    out_.conversation = conv;
    out_.nodeSequence = nodeSeq;

    std::vector<Value> entries, replies;
    for (size_t i = 0; i < spec_.entries.size(); i++) {
      bool start = std::find(spec_.starts.begin(), spec_.starts.end(), int32_t(i)) !=
                   spec_.starts.end();
      UE3_TRY_ASSIGN(Value e, entryStruct(t.entry, spec_.entries[i],
                                          start ? startSpeakers(spec_, int32_t(i))
                                                : std::vector<int32_t>{}));
      entries.push_back(std::move(e));
    }
    std::vector<Value> starts;
    for (int32_t s : spec_.starts) {
      starts.push_back(intValue(s));
    }
    for (const ReplySpec &r : spec_.replies) {
      replies.push_back(replyStruct(t.reply, r));
    }
    auto faces = [&](const std::vector<std::string> &paths) -> Result<Value> {
      std::vector<Value> items;
      for (const std::string &path : paths) {
        UE3_TRY_ASSIGN(ObjectIndex f, k_.importPath(path, "FaceFXAnimSet", "Engine"));
        items.push_back(objectValue(f));
      }
      return arrayValue(std::move(items));
    };
    // With audio, vanilla's sound-object route: the events, and no face sets.
    bool spoken = audio_ && !audio_->empty();
    Value male, female, maleSounds, femaleSounds;
    ObjectIndex non = 0;
    if (spoken) {
      UE3_TRY_ASSIGN(auto events, writeAudio(k_, spec_, *audio_, tpl_, pkg));
      std::vector<Value> m, f;
      for (auto [me, fe] : events) {
        m.push_back(objectValue(me));
        f.push_back(objectValue(fe));
      }
      maleSounds = arrayValue(std::move(m));
      femaleSounds = arrayValue(std::move(f));
    }
    else {
      UE3_TRY_ASSIGN(male, faces(t.faceSets.male));
      UE3_TRY_ASSIGN(female, faces(t.faceSets.female));
      UE3_TRY_ASSIGN(non, k_.importPath(t.faceSets.nonSpeaker, "FaceFXAnimSet", "Engine"));
    }
    UE3_TRY_ASSIGN(std::vector<Property> * cp, k_.props(conv));
    *cp = {
        prop("m_StartingList", arrayValue(std::move(starts))),
        prop("m_EntryList", arrayValue(std::move(entries))),
        prop("m_ReplyList", arrayValue(std::move(replies))),
    };
    // Vanilla writes the speakers only when there are some, straight after the replies. A
    // tag is split as the engine splits names (gthleg_marine_1), so that it matches.
    if (!spec_.speakers.empty()) {
      std::vector<Value> tags;
      for (const SpeakerSpec &sp : spec_.speakers) {
        tags.push_back(nameValue(package_.nameRef(sp.tag)));
      }
      cp->push_back(prop("m_aSpeakerList", arrayValue(std::move(tags))));
    }
    if (spoken) {
      cp->push_back(prop("m_aMaleSoundObjects", std::move(maleSounds)));
      cp->push_back(prop("m_aFemaleSoundObjects", std::move(femaleSounds)));
      cp->push_back(prop("MatineeSequence", objectValue(nodeSeq)));
    }
    else {
      cp->push_back(prop("m_aMaleFaceSets", std::move(male)));
      cp->push_back(prop("m_aFemaleFaceSets", std::move(female)));
      cp->push_back(prop("MatineeSequence", objectValue(nodeSeq)));
      cp->push_back(prop("m_pNonSpeakerFaceFXSet", objectValue(non)));
    }
    cp->push_back(prop("m_nResRefID", intValue(spec_.resRefId)));

    // A silent node never fires, so it has no Kismet, as vanilla's have none.
    for (const EntrySpec &e : spec_.entries) {
      if (!e.silent) {
        UE3_TRY(addNode(nodeSeq, e.id, e.text, e.seconds, e.sets, probeOf(probe_, e.id)));
      }
    }
    for (const ReplySpec &r : spec_.replies) {
      if (!r.silent) {
        UE3_TRY(addNode(nodeSeq, r.id, r.text, r.seconds, r.sets, probeOf(probe_, r.id)));
      }
    }
    return Status();
  }

  /**
   * The node's check, as vanilla writes them: a bool with the value it must have as the
   * argument and bFireConditional false, a conditional with argument -1, or none. Then the
   * node runs `transition`, with no argument, if given.
   */
  void plot(std::vector<Property> &p, const std::optional<NodeCheck> &check,
            std::optional<int32_t> transition)
  {
    int32_t func = -1, param = -1;
    bool fire = true;
    if (check && check->kind == NodeCheck::Kind::Bool) {
      func = check->id;
      param = check->value ? 1 : 0;
      fire = false;
    }
    else if (check) {
      func = check->id;
    }
    set(p, "nConditionalFunc", intValue(func));
    set(p, "nConditionalParam", intValue(param));
    set(p, "bFireConditional", boolValue(fire));
    set(p, "nStateTransition", intValue(transition.value_or(-1)));
    set(p, "nStateTransitionParam", intValue(-1));
  }

  /** An entry's struct; `speakers` is its `aSpeakerList`, empty unless it's a start. */
  Result<Value> entryStruct(const Value &tmpl, const EntrySpec &e,
                            const std::vector<int32_t> &speakers)
  {
    Value s = tmpl;
    const Property *links = find(s.props, "ReplyListNew");
    if (!links || links->value.items.empty()) {
      return Error("the template entry has no reply to copy");
    }
    Value detailsTemplate = links->value.items[0];
    std::vector<Value> details;
    for (const ReplyLink &link : e.replies) {
      Value d = detailsTemplate;
      set(d.props, "nIndex", intValue(link.reply));
      set(d.props, "srParaphrase", stringRefValue(link.paraphrase));
      set(d.props, "sParaphrase", strValue(""));
      set(d.props, "Category", enumValue(name(link.category)));
      details.push_back(std::move(d));
    }
    std::vector<Property> &p = s.props;
    set(p, "ReplyListNew", arrayValue(std::move(details)));
    std::vector<Value> list;
    for (int32_t speaker : speakers) {
      list.push_back(intValue(speaker));
    }
    set(p, "aSpeakerList", arrayValue(std::move(list)));
    set(p, "nSpeakerIndex", intValue(e.speaker));
    set(p, "nListenerIndex", intValue(e.listener));
    set(p, "srText", stringRefValue(e.text));
    set(p, "sText", strValue(""));
    plot(p, e.check, e.transition);
    set(p, "nExportID", intValue(e.id));
    set(p, "bNonTextLine", boolValue(entryNonTextLine(e, probeOf(probe_, e.id))));
    set(p, "bSkippable", boolValue(e.skippable));
    return s;
  }

  Value replyStruct(const Value &tmpl, const ReplySpec &r)
  {
    Value s = tmpl;
    std::vector<Property> &p = s.props;
    std::vector<Value> next;
    for (int32_t e : r.entries) {
      next.push_back(intValue(e));
    }
    set(p, "EntryList", arrayValue(std::move(next)));
    set(p, "ReplyType", enumValue(name(r.type)));
    set(p, "srText", stringRefValue(r.text));
    set(p, "sText", strValue(""));
    plot(p, r.check, r.transition);
    set(p, "nExportID", intValue(r.id));
    set(p, "bNonTextLine", boolValue(false));
    return s;
  }

  /**
   * A node's ConvNode, Interp, EndCurrentConvNode and InterpData, and its bool. A probe
   * can leave out the VO track, add a subtitle track, and set a bool on Completed.
   */
  Status addNode(ObjectIndex seq, int32_t nodeId, int32_t strRef, float seconds,
                 std::optional<int32_t> sets, const NodeProbe &probe)
  {
    UE3_TRY_ASSIGN(ObjectIndex convNode,
                   k_.createSequenceObject(seq, "SFXGame.BioSeqEvt_ConvNode"));
    UE3_TRY(k_.set(convNode, "m_nNodeID", intValue(nodeId)));
    UE3_TRY(k_.set(convNode, "m_nConvResRefID", intValue(spec_.resRefId)));
    UE3_TRY(k_.set(convNode, "bClientSideOnly", boolValue(true)));

    UE3_TRY_ASSIGN(ObjectIndex interp, k_.createSequenceObject(seq, "Engine.SeqAct_Interp"));
    UE3_TRY(k_.set(interp, "bRewindOnPlay", boolValue(true)));
    UE3_TRY(k_.set(interp, "bClientSideOnly", boolValue(true)));
    UE3_TRY_ASSIGN(Value link, k_.defaultStruct("Engine.SequenceOp.SeqVarLink"));
    ObjectIndex seqVarObject = package_.findImport("Engine.SeqVar_Object");
    if (!seqVarObject) {
      return Error("no Engine.SeqVar_Object import");
    }
    set(link.props, "LinkDesc", strValue("Conversation"));
    set(link.props, "ExpectedType", objectValue(seqVarObject));
    set(link.props, "MinVars", intValue(0)); // vanilla's; LEX's recipe uses 1
    set(link.props, "MaxVars", intValue(255));
    UE3_TRY_ASSIGN(std::vector<Property> * ip, k_.props(interp));
    Property *varLinks = find(*ip, "VariableLinks");
    if (!varLinks) {
      return Error("a new SeqAct_Interp has no VariableLinks");
    }
    varLinks->value.items.push_back(std::move(link));

    UE3_TRY_ASSIGN(ObjectIndex end,
                   k_.createSequenceObject(seq, "SFXGame.BioSeqAct_EndCurrentConvNode"));

    UE3_TRY_ASSIGN(ObjectIndex data, k_.createSequenceObject(seq, "Engine.InterpData"));
    UE3_TRY(k_.set(data, "InterpLength", floatValue(seconds)));
    UE3_TRY_ASSIGN(ObjectIndex group, k_.addInterpGroup(data, "Conversation"));
    if (probe.voTrack) {
      UE3_TRY_ASSIGN(ObjectIndex vo, k_.addTrack(group, "SFXGame.BioEvtSysTrackVOElements"));
      UE3_TRY(k_.set(vo, "m_nStrRefID", intValue(strRef)));
      UE3_TRY(k_.set(vo, "m_aTrackKeys",
                     arrayValue({structValue("BioTrackKey",
                                             {prop("KeyName", nameValue(name("None"))),
                                              prop("fTime", floatValue(0))})})));
    }
    if (probe.subtitle) {
      // As vanilla's conversation subtitle tracks: one item and one key per subtitle.
      UE3_TRY_ASSIGN(ObjectIndex sub, k_.addTrack(group, "SFXGame.BioEvtSysTrackSubtitles"));
      UE3_TRY(k_.set(sub, "m_aSubtitleData",
                     arrayValue({structValue("BioSubtitleTrackData",
                                             {prop("nStrRefID", intValue(*probe.subtitle)),
                                              prop("fLength", floatValue(seconds)),
                                              prop("bShowAtTop", boolValue(false)),
                                              prop("bUseOnlyAsReplyWheelHint",
                                                   boolValue(false))})})));
      UE3_TRY(k_.set(sub, "m_aTrackKeys",
                     arrayValue({structValue("BioTrackKey",
                                             {prop("KeyName", nameValue(name("SubTitle"))),
                                              prop("fTime", floatValue(0))})})));
    }

    if (probe.switchCamera) {
      // As vanilla's: one camera and one "Camera" key at 0, in the Conversation group.
      UE3_TRY_ASSIGN(ObjectIndex cam,
                     k_.addTrack(group, "SFXGame.BioEvtSysTrackSwitchCamera"));
      UE3_TRY(k_.set(cam, "m_aCameras",
                     arrayValue({structValue(
                         "BioCameraSwitchData",
                         {prop("nmStageSpecificCam",
                               nameValue(package_.nameRef(*probe.switchCamera))),
                          prop("bForceCrossingLineOfAction", boolValue(false)),
                          prop("bUseForNextCamera", boolValue(false))})})));
      UE3_TRY(k_.set(cam, "m_aTrackKeys",
                     arrayValue({structValue("BioTrackKey",
                                             {prop("KeyName", nameValue(name("Camera"))),
                                              prop("fTime", floatValue(0))})})));
    }

    UE3_TRY(k_.addOutputLink(convNode, "Started", interp, 0));
    UE3_TRY(k_.addOutputLink(interp, "Completed", end, 0));
    UE3_TRY(k_.addOutputLink(interp, "Reversed", end, 0));
    UE3_TRY(k_.addVariableLink(interp, "Data", data));
    if (sets) {
      UE3_TRY_ASSIGN(ObjectIndex set, setBool(seq, *sets));
      UE3_TRY(k_.addOutputLink(convNode, "Started", set, 0));
    }
    if (probe.completedSets) {
      UE3_TRY_ASSIGN(ObjectIndex set, setBool(seq, *probe.completedSets));
      UE3_TRY(k_.addOutputLink(interp, "Completed", set, 0));
    }
    return Status();
  }

  /** A SetBool writing true to plot bool `id`. */
  Result<ObjectIndex> setBool(ObjectIndex seq, int32_t id)
  {
    UE3_TRY_ASSIGN(ObjectIndex set, k_.createSequenceObject(seq, "Engine.SeqAct_SetBool"));
    UE3_TRY_ASSIGN(ObjectIndex target,
                   k_.createSequenceObject(seq, "SFXGame.BioSeqVar_StoryManagerBool"));
    UE3_TRY(k_.set(target, "m_nIndex", intValue(id)));
    UE3_TRY_ASSIGN(ObjectIndex value, k_.createSequenceObject(seq, "Engine.SeqVar_Bool"));
    UE3_TRY(k_.set(value, "bValue", intValue(1)));
    UE3_TRY(k_.addVariableLink(set, "Target", target));
    UE3_TRY(k_.addVariableLink(set, "Value", value));
    return set;
  }

  Result<ObjectIndex> theSequence()
  {
    const Package &p = package_.package();
    std::vector<ObjectIndex> found;
    for (size_t i = 0; i < p.exports.size(); i++) {
      ObjectIndex at = ObjectIndex(i + 1);
      if (p.className(p.exports[i].classIndex) == "Sequence" &&
          p.objectName(at) == spec_.sequence) {
        found.push_back(at);
      }
    }
    if (found.size() != 1) {
      return Error("expected one sequence named " + spec_.sequence + ", found " +
                   std::to_string(found.size()));
    }
    return found[0];
  }

  /** The start of `spec.startLike` among a sequence's objects. */
  Result<ObjectIndex> startLike(const std::vector<ObjectIndex> &children)
  {
    const Package &p = package_.package();
    std::vector<ObjectIndex> like;
    for (ObjectIndex c : children) {
      if (k_.classNameOf(c) != "SFXSeqAct_StartConversation") {
        continue;
      }
      UE3_TRY_ASSIGN(std::vector<Property> * cp, k_.props(c));
      const Property *conv = find(*cp, "Conv");
      if (conv && conv->value.i != 0 && p.objectName(conv->value.i) == spec_.startLike) {
        like.push_back(c);
      }
    }
    if (like.size() != 1) {
      return Error("expected one start of " + spec_.startLike + " in " + spec_.sequence +
                   ", found " + std::to_string(like.size()));
    }
    return like[0];
  }

  Status addStartBranch()
  {
    UE3_TRY_ASSIGN(ObjectIndex seq, theSequence());
    UE3_TRY_ASSIGN(std::vector<ObjectIndex> children, k_.sequenceObjects(seq));
    UE3_TRY_ASSIGN(ObjectIndex like, startLike(children));

    UE3_TRY_ASSIGN(ObjectIndex check,
                   k_.createSequenceObject(seq, "SFXGame.BioSeqAct_PMCheckConditional"));
    UE3_TRY(k_.set(check, "m_nIndex", intValue(spec_.conditional)));
    UE3_TRY_ASSIGN(ObjectIndex played, setBool(seq, spec_.played));
    UE3_TRY_ASSIGN(ObjectIndex start,
                   k_.createSequenceObject(seq, "SFXGame.SFXSeqAct_StartConversation"));
    UE3_TRY(k_.set(start, "Conv", objectValue(out_.conversation)));
    UE3_TRY_ASSIGN(std::vector<Property> * lp, k_.props(like));
    // As many nodes as the links it copies: vanilla's count always matches its links.
    if (const Property *nodes = find(*lp, "m_nbNodes")) {
      UE3_TRY(k_.set(start, "m_nbNodes", intValue(nodes->value.i)));
    }
    const Property *likeVars = find(*lp, "VariableLinks");
    if (!likeVars) {
      return Error("the start of " + spec_.startLike + " has no VariableLinks");
    }
    Value varLinks = likeVars->value;
    if (spec_.stage != "copy") {
      for (Value &l : varLinks.items) {
        const Property *d = find(l.props, "LinkDesc");
        if (!d || d->value.str.text != "Owner") {
          set(l.props, "LinkedVariables", arrayValue({}));
        }
      }
    }
    UE3_TRY(k_.set(start, "VariableLinks", std::move(varLinks)));
    out_.start = start;
    out_.check = check;

    std::vector<OutputLink> before;
    if (spec_.beforeStart) {
      // Every link into the host's start now goes to the check; False goes on to the start,
      // at each input those links used.
      std::set<int32_t> inputs;
      bool any = false;
      for (ObjectIndex src : children) {
        UE3_TRY_ASSIGN(auto links, k_.outputLinks(src));
        bool linksHere = false;
        for (auto &output : links) {
          std::vector<OutputLink> moved;
          for (const OutputLink &l : output) {
            OutputLink m = l;
            if (l.op == like) {
              inputs.insert(l.input);
              linksHere = true;
              m = {check, 0};
            }
            if (std::find(moved.begin(), moved.end(), m) == moved.end()) {
              moved.push_back(m);
            }
          }
          output = std::move(moved);
        }
        if (linksHere) {
          any = true;
          UE3_TRY(k_.writeOutputLinks(src, links));
        }
      }
      if (!any) {
        return Error("nothing in " + spec_.sequence + " links to the start of " +
                     spec_.startLike);
      }
      for (int32_t i : inputs) {
        before.push_back({like, i});
      }
    }
    else {
      std::vector<ObjectIndex> after;
      for (ObjectIndex c : children) {
        if (k_.classNameOf(c) != "BioSeqAct_PMCheckConditional") {
          continue;
        }
        UE3_TRY_ASSIGN(std::vector<Property> * cp, k_.props(c));
        const Property *index = find(*cp, "m_nIndex");
        if (index && index->value.i == *spec_.after) {
          after.push_back(c);
        }
      }
      if (after.size() != 1) {
        return Error("expected one check of " + std::to_string(*spec_.after) + " in " +
                     spec_.sequence + ", found " + std::to_string(after.size()));
      }
      UE3_TRY_ASSIGN(auto afterLinks, k_.outputLinks(after[0]));
      UE3_TRY_ASSIGN(size_t out, k_.linkIndex(after[0], "OutputLinks", *spec_.afterOutput));
      before = afterLinks[out];
      afterLinks[out] = {{check, 0}};
      UE3_TRY(k_.writeOutputLinks(after[0], afterLinks));
    }

    UE3_TRY_ASSIGN(auto checkLinks, k_.outputLinks(check));
    UE3_TRY_ASSIGN(size_t isTrue, k_.linkIndex(check, "OutputLinks", "True"));
    UE3_TRY_ASSIGN(size_t isFalse, k_.linkIndex(check, "OutputLinks", "False"));
    checkLinks[isTrue] = {{played, 0}};
    checkLinks[isFalse] = before;
    UE3_TRY(k_.writeOutputLinks(check, checkLinks));

    if (spec_.beforeStart) {
      // Rejoin the host: our Out and Failed lead where its start's Out leads.
      UE3_TRY_ASSIGN(auto likeLinks, k_.outputLinks(like));
      UE3_TRY_ASSIGN(size_t likeOut, k_.linkIndex(like, "OutputLinks", "Out"));
      UE3_TRY_ASSIGN(auto startLinks, k_.outputLinks(start));
      for (const char *output : {"Out", "Failed"}) {
        UE3_TRY_ASSIGN(size_t o, k_.linkIndex(start, "OutputLinks", output));
        startLinks[o] = likeLinks[likeOut];
      }
      UE3_TRY(k_.writeOutputLinks(start, startLinks));
    }
    // Preload and play, from separate links, as this level's own starts are fired.
    UE3_TRY_ASSIGN(size_t preload, k_.linkIndex(start, "InputLinks", "Begin PreLoad"));
    UE3_TRY_ASSIGN(size_t play, k_.linkIndex(start, "InputLinks", "Play"));
    UE3_TRY(k_.addOutputLink(played, "Out", start, int32_t(preload)));
    UE3_TRY(k_.addOutputLink(played, "Out", start, int32_t(play)));

    if (spec_.diagnostics) {
      const Diagnostics &d = *spec_.diagnostics;
      const std::pair<const char *, std::optional<int32_t>> outcomes[] = {
          {"Out", d.out}, {"Failed", d.failed}, {"PreLoad Done", d.preloadDone}};
      for (const auto &[output, id] : outcomes) {
        if (id) {
          UE3_TRY_ASSIGN(ObjectIndex set, setBool(seq, *id));
          UE3_TRY(k_.addOutputLink(start, output, set, 0));
        }
      }
    }
    return Status();
  }

  const ConversationSpec &spec_;
  const ConversationProbe *probe_;
  const ConversationAudio *audio_;
  const Package &tpl_;
  Schemas &schemas_;
  PackageBuilder package_;
  KismetBuilder k_;
  ConversationEdits out_;
};

} // namespace

Result<ConversationEdits> writeConversation(const ConversationSpec &spec, const Package &host,
                                            const Package &templatePackage, Schemas &schemas,
                                            const ConversationProbe *probe,
                                            const ConversationAudio *audio)
{
  return Writer(spec, host, templatePackage, schemas, probe, audio).run();
}

} // namespace melevel::app
