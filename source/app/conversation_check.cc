#include "app/conversation_check.h"

#include "ue3/package_builder.h"
#include "ue3/properties.h"
#include "ue3/values.h"

#include <algorithm>
#include <map>
#include <memory>
#include <set>

namespace melevel::app {

namespace {

using namespace ue3;
using values::find;

bool equalsNoCase(std::string_view a, std::string_view b)
{
  return a.size() == b.size() &&
         std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           auto low = [](char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; };
           return low(x) == low(y);
         });
}

/** A level's Kismet, read as needed. */
class Level {
public:
  Level(const Package &p, Schemas &schemas) : p_(p), schemas_(schemas) {}

  const Package &package() const { return p_; }

  Result<const std::vector<Property> *> props(ObjectIndex i)
  {
    if (i <= 0 || size_t(i) > p_.exports.size()) {
      return Error("no export " + std::to_string(i));
    }
    auto it = read_.find(i);
    if (it == read_.end()) {
      UE3_TRY_ASSIGN(ExportProperties r, readExportProperties(p_, size_t(i) - 1, schemas_));
      it = read_.emplace(i, std::move(r.props)).first;
    }
    return &it->second;
  }

  std::string className(ObjectIndex i) const
  {
    return i > 0 ? p_.className(p_.exports[size_t(i) - 1].classIndex) : "";
  }

  /** An int property's value, if the export has it. */
  std::optional<int32_t> intOf(ObjectIndex i, std::string_view name)
  {
    auto p = props(i);
    if (!p.ok()) {
      return std::nullopt;
    }
    const Property *q = find(*p.value(), name);
    return q ? std::optional<int32_t>(q->value.i) : std::nullopt;
  }

  /** The ops an output, found by name, links to. */
  std::vector<ObjectIndex> targets(ObjectIndex node, std::string_view desc)
  {
    std::vector<ObjectIndex> out;
    for (const Value *output : linksNamed(node, "OutputLinks", desc)) {
      if (const Property *links = find(output->props, "Links")) {
        for (const Value &l : links->value.items) {
          const Property *op = find(l.props, "LinkedOp");
          if (op && op->value.i > 0) {
            out.push_back(op->value.i);
          }
        }
      }
    }
    return out;
  }

  /** The variables a variable link, found by name, holds. */
  std::vector<ObjectIndex> variables(ObjectIndex node, std::string_view desc)
  {
    std::vector<ObjectIndex> out;
    for (const Value *link : linksNamed(node, "VariableLinks", desc)) {
      if (const Property *vars = find(link->props, "LinkedVariables")) {
        for (const Value &v : vars->value.items) {
          out.push_back(v.i);
        }
      }
    }
    return out;
  }

  /** Whether any output of `node` links to `target`. */
  bool linksTo(ObjectIndex node, ObjectIndex target)
  {
    auto p = props(node);
    if (!p.ok()) {
      return false;
    }
    const Property *outputs = find(*p.value(), "OutputLinks");
    if (!outputs) {
      return false;
    }
    for (const Value &output : outputs->value.items) {
      if (const Property *links = find(output.props, "Links")) {
        for (const Value &l : links->value.items) {
          const Property *op = find(l.props, "LinkedOp");
          if (op && op->value.i == target) {
            return true;
          }
        }
      }
    }
    return false;
  }

  /** The plot bool a SetBool sets, or nothing if `op` isn't one. */
  std::optional<int32_t> setsBool(ObjectIndex op)
  {
    if (className(op) != "SeqAct_SetBool") {
      return std::nullopt;
    }
    std::vector<ObjectIndex> target = variables(op, "Target");
    if (target.size() != 1) {
      return std::nullopt;
    }
    return intOf(target[0], "m_nIndex");
  }

  /** The exports whose outer is `outer`, in table order. */
  std::vector<ObjectIndex> children(ObjectIndex outer) const
  {
    std::vector<ObjectIndex> out;
    for (size_t i = 0; i < p_.exports.size(); i++) {
      if (p_.exports[i].outer == outer) {
        out.push_back(ObjectIndex(i + 1));
      }
    }
    return out;
  }

  /** A sequence's objects (`SequenceObjects`, none skipped). */
  std::vector<ObjectIndex> sequenceObjects(ObjectIndex seq)
  {
    std::vector<ObjectIndex> out;
    auto p = props(seq);
    if (p.ok()) {
      if (const Property *objects = find(*p.value(), "SequenceObjects")) {
        for (const Value &v : objects->value.items) {
          if (v.i != 0) {
            out.push_back(v.i);
          }
        }
      }
    }
    return out;
  }

private:
  /** The first link in `list` named `desc`, as the builder finds them; or none. */
  std::vector<const Value *> linksNamed(ObjectIndex node, std::string_view list,
                                        std::string_view desc)
  {
    std::vector<const Value *> out;
    auto p = props(node);
    if (!p.ok()) {
      return out;
    }
    const Property *links = find(*p.value(), list);
    if (!links) {
      return out;
    }
    for (const Value &l : links->value.items) {
      const Property *d = find(l.props, "LinkDesc");
      if (d && d->value.str.text == desc) {
        out.push_back(&l);
        break;
      }
    }
    return out;
  }

  const Package &p_;
  Schemas &schemas_;
  std::map<ObjectIndex, std::vector<Property>> read_;
};

/** The start of `spec.startLike` among `objects`, if exactly one. */
ObjectIndex startLike(Level &level, const ConversationSpec &spec,
                      const std::vector<ObjectIndex> &objects)
{
  std::vector<ObjectIndex> like;
  for (ObjectIndex o : objects) {
    if (level.className(o) != "SFXSeqAct_StartConversation") {
      continue;
    }
    std::optional<int32_t> conv = level.intOf(o, "Conv");
    if (conv && *conv != 0 && level.package().objectName(*conv) == spec.startLike) {
      like.push_back(o);
    }
  }
  return like.size() == 1 ? like[0] : 0;
}

} // namespace

Result<std::vector<std::string>> checkConversation(const ConversationSpec &spec,
                                                   const Package &p, Schemas &schemas,
                                                   const ConversationProbe *probe,
                                                   bool spoken)
{
  Level level(p, schemas);
  std::vector<std::string> problems;
  auto expect = [&](bool ok, const std::string &what) {
    if (!ok) {
      problems.push_back(what);
    }
  };

  ObjectIndex conv = 0;
  for (size_t i = 0; i < p.exports.size(); i++) {
    if (equalsNoCase(p.objectPath(ObjectIndex(i + 1)), spec.package + "." + spec.name)) {
      conv = ObjectIndex(i + 1);
    }
  }
  if (!conv) {
    return Error("the conversation didn't read back");
  }
  UE3_TRY_ASSIGN(const std::vector<Property> *cp, level.props(conv));
  const Property *entries = find(*cp, "m_EntryList");
  const Property *replies = find(*cp, "m_ReplyList");
  if (!entries || !replies) {
    return Error("the conversation has no entry or reply list");
  }
  const std::vector<Value> &es = entries->value.items, &rs = replies->value.items;
  expect(es.size() == spec.entries.size() && rs.size() == spec.replies.size(), "node counts");

  auto intIn = [](const Value &s, std::string_view name) {
    const Property *q = find(s.props, name);
    return q ? q->value.i : INT32_MIN;
  };
  auto transition = [&](const Value &s, std::optional<int32_t> want, const std::string &what) {
    expect(intIn(s, "nStateTransition") == want.value_or(-1), what + ": transition");
    expect(intIn(s, "nStateTransitionParam") == -1, what + ": transition argument");
  };
  // The check, as the writer writes it (conversation_writer.cc, `plot`).
  auto checked = [&](const Value &s, const std::optional<NodeCheck> &want,
                     const std::string &what) {
    bool isBool = want && want->kind == NodeCheck::Kind::Bool;
    int32_t func = want ? want->id : -1;
    int32_t param = isBool ? (want->value ? 1 : 0) : -1;
    expect(intIn(s, "nConditionalFunc") == func && intIn(s, "nConditionalParam") == param &&
               intIn(s, "bFireConditional") == (isBool ? 0 : 1),
           what + ": check");
  };
  auto intsIn = [](const std::vector<Property> &props, std::string_view name) {
    std::vector<int32_t> out;
    if (const Property *q = find(props, name)) {
      for (const Value &v : q->value.items) {
        out.push_back(v.i);
      }
    }
    return out;
  };
  expect(intsIn(*cp, "m_StartingList") == spec.starts, "the starting list");

  // The speakers, written only when there are some, each split as the engine splits names;
  // and the face sets: Shepard's, the owner's, then one named after each speaker's tag.
  const Property *speakerList = find(*cp, "m_aSpeakerList");
  expect(spec.speakers.empty() == !speakerList, "the speaker list is there or not");
  if (speakerList) {
    bool same = speakerList->value.items.size() == spec.speakers.size();
    for (size_t k = 0; same && k < spec.speakers.size(); k++) {
      NameRef n = speakerList->value.items[k].name;
      auto [base, number] = splitNumber(spec.speakers[k].tag);
      same = n.index >= 0 && size_t(n.index) < p.names.size() &&
             p.names[size_t(n.index)].text == base && n.number == number;
    }
    expect(same, "the speaker list's tags");
  }
  // A conversation with audio has none (voice_audio.h checks that).
  if (!spec.speakers.empty() && !spoken) {
    for (const char *list : {"m_aMaleFaceSets", "m_aFemaleFaceSets"}) {
      const Property *sets = find(*cp, list);
      bool ok = sets && sets->value.items.size() == spec.speakers.size() + 2;
      std::string suffix = std::string(list) == "m_aMaleFaceSets" ? "_M" : "_F";
      for (size_t k = 0; ok && k < spec.speakers.size(); k++) {
        std::string want = "_" + faceSetTag(probe, spec.speakers[k].tag) + suffix;
        std::string got = p.objectName(sets->value.items[k + 2].i);
        ok = got.size() >= want.size() &&
             equalsNoCase(got.substr(got.size() - want.size()), want);
        // A voice with no face sets of its own takes the owner's.
        ok = ok || (spec.speakers[k].binding == "voice" &&
                    sets->value.items[k + 2].i == sets->value.items[1].i);
      }
      expect(ok, std::string(list) + ": one per speaker, after Shepard's and the owner's");
    }
  }
  for (size_t i = 0; i < std::min(es.size(), spec.entries.size()); i++) {
    const Value &e = es[i];
    const EntrySpec &want = spec.entries[i];
    std::string what = "entry " + std::to_string(want.id);
    expect(intIn(e, "nExportID") == want.id, "entry " + std::to_string(i) + ": id");
    expect(intIn(e, "srText") == want.text, what + ": text");
    expect(intIn(e, "bSkippable") == (want.skippable ? 1 : 0), what + ": skippable");
    bool nonText = entryNonTextLine(want, probeOf(probe, want.id));
    expect(intIn(e, "bNonTextLine") == (nonText ? 1 : 0),
           what + ": non-text line");
    const Property *links = find(e.props, "ReplyListNew");
    bool same = links && links->value.items.size() == want.replies.size();
    for (size_t k = 0; same && k < want.replies.size(); k++) {
      const Value &d = links->value.items[k];
      const Property *category = find(d.props, "Category");
      same = intIn(d, "nIndex") == want.replies[k].reply &&
             intIn(d, "srParaphrase") == want.replies[k].paraphrase && category &&
             p.nameText(category->value.name) == want.replies[k].category;
    }
    expect(same, what + ": replies");
    transition(e, want.transition, what);
    checked(e, want.check, what);
    bool start = std::find(spec.starts.begin(), spec.starts.end(), int32_t(i)) !=
                 spec.starts.end();
    expect(intsIn(e.props, "aSpeakerList") == (start ? startSpeakers(spec, int32_t(i))
                                               : std::vector<int32_t>{}),
           what + ": speakers (a start's are those it reaches; no other entry has any)");
    expect(intIn(e, "nSpeakerIndex") == want.speaker, what + ": speaker");
    expect(intIn(e, "nListenerIndex") == want.listener, what + ": listener");
  }
  for (size_t i = 0; i < std::min(rs.size(), spec.replies.size()); i++) {
    const Value &r = rs[i];
    const ReplySpec &want = spec.replies[i];
    std::string what = "reply " + std::to_string(want.id);
    expect(intIn(r, "nExportID") == want.id, "reply " + std::to_string(i) + ": id");
    expect(intIn(r, "srText") == want.text, what + ": text");
    const Property *type = find(r.props, "ReplyType");
    expect(type && p.nameText(type->value.name) == want.type, what + ": type");
    expect(intIn(r, "bNonTextLine") == 0, what + ": non-text line");
    const Property *next = find(r.props, "EntryList");
    std::vector<int32_t> got;
    for (const Value &v : next ? next->value.items : std::vector<Value>{}) {
      got.push_back(v.i);
    }
    expect(got == want.entries, what + ": entries");
    transition(r, want.transition, what);
    checked(r, want.check, what);
  }

  // Each node's Kismet: its line and length, and the bool it sets.
  std::optional<int32_t> nodeSeq = level.intOf(conv, "MatineeSequence");
  std::map<int32_t, ObjectIndex> convNodes;
  std::map<std::string, size_t> nodeObjects;
  if (nodeSeq && *nodeSeq > 0) {
    UE3_TRY_ASSIGN(const std::vector<Property> *sp, level.props(*nodeSeq));
    if (const Property *objects = find(*sp, "SequenceObjects")) {
      for (const Value &v : objects->value.items) {
        nodeObjects[level.className(v.i)]++;
        if (level.className(v.i) == "BioSeqEvt_ConvNode") {
          if (std::optional<int32_t> id = level.intOf(v.i, "m_nNodeID")) {
            convNodes[*id] = v.i;
          }
        }
      }
    }
  }
  struct Node {
    int32_t id, text;
    float seconds;
    std::optional<int32_t> sets;
  };
  // Silent nodes have no Kismet at all; every spoken node has one of each object.
  std::vector<Node> nodes;
  std::vector<int32_t> silent;
  for (const EntrySpec &e : spec.entries) {
    if (e.silent) {
      silent.push_back(e.id);
    }
    else {
      nodes.push_back({e.id, e.text, e.seconds, e.sets});
    }
  }
  for (const ReplySpec &r : spec.replies) {
    if (r.silent) {
      silent.push_back(r.id);
    }
    else {
      nodes.push_back({r.id, r.text, r.seconds, r.sets});
    }
  }
  for (const char *cls : {"BioSeqEvt_ConvNode", "SeqAct_Interp", "InterpData",
                          "BioSeqAct_EndCurrentConvNode"}) {
    expect(nodeObjects[cls] == nodes.size(), std::to_string(nodeObjects[cls]) + " " + cls +
                                                 " for " + std::to_string(nodes.size()) +
                                                 " spoken nodes");
  }
  for (int32_t id : silent) {
    expect(!convNodes.count(id),
           "node " + std::to_string(id) + " is silent but has a ConvNode");
  }
  for (const Node &n : nodes) {
    std::string what = "node " + std::to_string(n.id);
    auto it = convNodes.find(n.id);
    if (it == convNodes.end()) {
      problems.push_back(what + ": no ConvNode");
      continue;
    }
    ObjectIndex cn = it->second;
    expect(level.intOf(cn, "m_nConvResRefID") == spec.resRefId, what + ": res ref");
    std::vector<ObjectIndex> started = level.targets(cn, "Started");
    std::vector<ObjectIndex> interps;
    std::copy_if(started.begin(), started.end(), std::back_inserter(interps),
                 [&](ObjectIndex o) { return level.className(o) == "SeqAct_Interp"; });
    ObjectIndex interp = interps.size() == 1 ? interps[0] : 0;
    std::vector<ObjectIndex> data =
        interp ? level.variables(interp, "Data") : std::vector<ObjectIndex>{};
    ObjectIndex d = data.size() == 1 ? data[0] : 0;
    float length = -1;
    std::vector<int32_t> lines;
    std::vector<ObjectIndex> subtitles, cameras;
    if (d > 0) {
      UE3_TRY_ASSIGN(const std::vector<Property> *dp, level.props(d));
      if (const Property *l = find(*dp, "InterpLength")) {
        length = l->value.f;
      }
      for (ObjectIndex group : level.children(d)) {
        for (ObjectIndex track : level.children(group)) {
          if (level.className(track) == "BioEvtSysTrackVOElements") {
            lines.push_back(level.intOf(track, "m_nStrRefID").value_or(INT32_MIN));
          }
          if (level.className(track) == "BioEvtSysTrackSubtitles") {
            subtitles.push_back(track);
          }
          if (level.className(track) == "BioEvtSysTrackSwitchCamera") {
            cameras.push_back(track);
          }
        }
      }
    }
    const NodeProbe &probed = probeOf(probe, n.id);
    expect(length == n.seconds, what + ": length");
    expect(lines == (probed.voTrack ? std::vector<int32_t>{n.text} : std::vector<int32_t>{}),
           what + ": line");
    expect(subtitles.size() == (probed.subtitle ? 1u : 0u), what + ": subtitle tracks");
    if (probed.subtitle && subtitles.size() == 1) {
      UE3_TRY_ASSIGN(const std::vector<Property> *tp, level.props(subtitles[0]));
      const Property *items = find(*tp, "m_aSubtitleData");
      const Property *keys = find(*tp, "m_aTrackKeys");
      bool ok = items && keys && items->value.items.size() == 1 &&
                keys->value.items.size() == 1;
      if (ok) {
        const Value &item = items->value.items[0], &key = keys->value.items[0];
        const Property *f = find(item.props, "fLength");
        const Property *t = find(key.props, "fTime");
        const Property *k = find(key.props, "KeyName");
        ok = intIn(item, "nStrRefID") == *probed.subtitle && f && f->value.f == n.seconds &&
             intIn(item, "bShowAtTop") == 0 && intIn(item, "bUseOnlyAsReplyWheelHint") == 0 &&
             t && t->value.f == 0 && k && p.nameText(k->value.name) == "SubTitle";
      }
      expect(ok, what + ": the subtitle track's string, length or key");
    }
    expect(cameras.size() == (probed.switchCamera ? 1u : 0u), what + ": camera tracks");
    if (probed.switchCamera && cameras.size() == 1) {
      UE3_TRY_ASSIGN(const std::vector<Property> *tp, level.props(cameras[0]));
      const Property *cams = find(*tp, "m_aCameras");
      const Property *keys = find(*tp, "m_aTrackKeys");
      bool ok = cams && keys && cams->value.items.size() == 1 &&
                keys->value.items.size() == 1;
      if (ok) {
        const Value &cam = cams->value.items[0], &key = keys->value.items[0];
        const Property *c = find(cam.props, "nmStageSpecificCam");
        const Property *t = find(key.props, "fTime");
        const Property *k = find(key.props, "KeyName");
        ok = c && p.nameText(c->value.name) == *probed.switchCamera &&
             intIn(cam, "bForceCrossingLineOfAction") == 0 &&
             intIn(cam, "bUseForNextCamera") == 0 && t && t->value.f == 0 && k &&
             p.nameText(k->value.name) == "Camera";
      }
      expect(ok, what + ": the camera track's camera or key");
    }
    std::vector<ObjectIndex> completed = interp ? level.targets(interp, "Completed")
                                                : std::vector<ObjectIndex>{};
    expect(std::any_of(completed.begin(), completed.end(),
                       [&](ObjectIndex o) {
                         return level.className(o) == "BioSeqAct_EndCurrentConvNode";
                       }),
           what + ": Completed doesn't end the node");
    std::vector<int32_t> completedBools;
    for (ObjectIndex o : completed) {
      if (std::optional<int32_t> b = level.setsBool(o)) {
        completedBools.push_back(*b);
      }
    }
    expect(completedBools == (probed.completedSets ? std::vector<int32_t>{*probed.completedSets}
                                                   : std::vector<int32_t>{}),
           what + ": sets the wrong bools on Completed");
    std::vector<int32_t> bools;
    for (ObjectIndex o : started) {
      if (std::optional<int32_t> b = level.setsBool(o)) {
        bools.push_back(*b);
      }
    }
    expect(bools == (n.sets ? std::vector<int32_t>{*n.sets} : std::vector<int32_t>{}),
           what + ": sets the wrong bools");
  }

  // The start branch.
  std::vector<ObjectIndex> checks;
  for (size_t i = 0; i < p.exports.size(); i++) {
    ObjectIndex o = ObjectIndex(i + 1);
    if (level.className(o) == "BioSeqAct_PMCheckConditional" &&
        level.intOf(o, "m_nIndex") == spec.conditional) {
      checks.push_back(o);
    }
  }
  expect(checks.size() == 1, std::to_string(checks.size()) + " checks of " +
                                 std::to_string(spec.conditional));
  if (checks.size() == 1) {
    ObjectIndex check = checks[0];
    std::vector<ObjectIndex> siblings = level.children(p.exports[size_t(check) - 1].outer);
    std::string cond = std::to_string(spec.conditional);
    if (spec.beforeStart) {
      ObjectIndex like = startLike(level, spec, siblings);
      std::vector<ObjectIndex> linking;
      for (ObjectIndex s : siblings) {
        if (level.linksTo(s, like)) {
          linking.push_back(s);
        }
      }
      expect(like && linking == std::vector<ObjectIndex>{check},
             "something other than the check still links to the start of " + spec.startLike);
      expect(level.targets(check, "False") == std::vector<ObjectIndex>{like},
             cond + " False doesn't go to " + spec.startLike);
    }
    else {
      std::vector<ObjectIndex> after;
      for (ObjectIndex s : siblings) {
        if (level.className(s) == "BioSeqAct_PMCheckConditional" &&
            level.intOf(s, "m_nIndex") == spec.after) {
          after.push_back(s);
        }
      }
      expect(after.size() == 1 && level.targets(after[0], *spec.afterOutput) ==
                                      std::vector<ObjectIndex>{check},
             std::to_string(*spec.after) + " " + *spec.afterOutput +
                 " doesn't go to the check");
    }
    std::vector<ObjectIndex> played = level.targets(check, "True");
    expect(played.size() == 1 && level.setsBool(played[0]) == spec.played,
           cond + " True doesn't set " + std::to_string(spec.played));
    std::vector<ObjectIndex> start = played.size() == 1 ? level.targets(played[0], "Out")
                                                        : std::vector<ObjectIndex>{};
    bool starts = start.size() == 2 && start[0] == start[1] &&
                  level.className(start[0]) == "SFXSeqAct_StartConversation" &&
                  level.intOf(start[0], "Conv") == conv;
    expect(starts, "the played bool doesn't start the conversation");
    if (ObjectIndex like = starts ? startLike(level, spec, siblings) : 0) {
      // What it binds: all of startLike's links for "copy", else Owner only.
      auto ours = level.props(start[0]);
      auto theirs = level.props(like);
      const Property *a = ours.ok() ? find(*ours.value(), "VariableLinks") : nullptr;
      const Property *b = theirs.ok() ? find(*theirs.value(), "VariableLinks") : nullptr;
      bool same = a && b && a->value.items.size() == b->value.items.size();
      for (size_t k = 0; same && k < a->value.items.size(); k++) {
        const Property *d = find(b->value.items[k].props, "LinkDesc");
        std::string desc = d ? d->value.str.text : "";
        bool kept = spec.stage == "copy" || desc == "Owner";
        const Property *x = find(a->value.items[k].props, "LinkedVariables");
        const Property *y = find(b->value.items[k].props, "LinkedVariables");
        size_t want = kept && y ? y->value.items.size() : 0;
        same = x && x->value.items.size() == want;
        for (size_t v = 0; same && v < want; v++) {
          same = x->value.items[v].i == y->value.items[v].i;
        }
      }
      expect(same, "the start doesn't bind what stage " + spec.stage + " binds of " +
                       spec.startLike + "'s");
      expect(level.intOf(start[0], "m_nbNodes") == level.intOf(like, "m_nbNodes"),
             "the start's m_nbNodes isn't " + spec.startLike + "'s");
    }
    if (spec.beforeStart && starts) {
      ObjectIndex like = startLike(level, spec, siblings);
      std::vector<ObjectIndex> rejoin = level.targets(like, "Out");
      for (const char *output : {"Out", "Failed"}) {
        std::vector<ObjectIndex> ours = level.targets(start[0], output);
        expect(std::all_of(rejoin.begin(), rejoin.end(),
                           [&](ObjectIndex o) {
                             return std::find(ours.begin(), ours.end(), o) != ours.end();
                           }),
               std::string("our start's ") + output + " doesn't rejoin " + spec.startLike +
                   "'s Out");
      }
    }
  }
  return problems;
}

Result<std::vector<std::string>> checkSplicePriority(
    const std::vector<ConversationSpec> &conversations, const Package &p, Schemas &schemas)
{
  Level level(p, schemas);
  auto checkOf = [&](int32_t conditional) -> ObjectIndex {
    for (size_t i = 0; i < p.exports.size(); i++) {
      ObjectIndex o = ObjectIndex(i + 1);
      if (level.className(o) == "BioSeqAct_PMCheckConditional" &&
          level.intOf(o, "m_nIndex") == conditional) {
        return o;
      }
    }
    return 0;
  };
  auto sameSplice = [](const ConversationSpec &a, const ConversationSpec &b) {
    if (a.sequence != b.sequence || a.beforeStart != b.beforeStart) {
      return false;
    }
    return a.beforeStart ? a.startLike == b.startLike
                         : a.after == b.after && a.afterOutput == b.afterOutput;
  };
  std::vector<std::string> problems;
  for (size_t i = 0; i < conversations.size(); i++) {
    for (size_t j = i + 1; j < conversations.size(); j++) {
      const ConversationSpec &a = conversations[i], &b = conversations[j];
      if (!sameSplice(a, b)) {
        continue;
      }
      // Follow False from a's check; each step is one check, so the chain is short.
      ObjectIndex at = checkOf(a.conditional), want = checkOf(b.conditional);
      bool reached = false;
      for (size_t step = 0; at && step < conversations.size() && !reached; step++) {
        std::vector<ObjectIndex> next = level.targets(at, "False");
        at = next.size() == 1 && level.className(next[0]) == "BioSeqAct_PMCheckConditional"
                 ? next[0]
                 : 0;
        reached = at && at == want;
      }
      if (!reached) {
        problems.push_back(a.package + " splices in where " + b.package +
                           " does, but isn't tried first");
      }
    }
  }
  return problems;
}

Result<std::vector<std::string>> checkHostChanges(const ConversationSpec &spec,
                                                  const Package &host,
                                                  const PackageComparison &c,
                                                  Schemas &schemas)
{
  std::vector<std::string> problems;
  for (const std::string &key : c.onlyInA) {
    problems.push_back("export removed: " + key);
  }
  for (const std::string &key : c.importsOnlyInA) {
    problems.push_back("import removed: " + key);
  }
  Level level(host, schemas);
  // Before a start, the objects that linked to it may change.
  std::set<ObjectIndex> relinked;
  if (spec.beforeStart) {
    for (size_t i = 0; i < host.exports.size(); i++) {
      ObjectIndex o = ObjectIndex(i + 1);
      if (level.className(o) == "Sequence" && host.objectName(o) == spec.sequence) {
        std::vector<ObjectIndex> objects = level.sequenceObjects(o);
        ObjectIndex like = startLike(level, spec, objects);
        for (ObjectIndex s : objects) {
          if (like && level.linksTo(s, like)) {
            relinked.insert(s);
          }
        }
      }
    }
  }
  for (const ExportDifference &d : c.differ) {
    ObjectIndex o = ObjectIndex(d.a + 1);
    std::string cls = level.className(o);
    bool allowed = cls == "ShaderCache" ||
                   (cls == "Sequence" && host.objectName(o) == spec.sequence) ||
                   relinked.count(o) ||
                   (spec.after && cls == "BioSeqAct_PMCheckConditional" &&
                    level.intOf(o, "m_nIndex") == spec.after);
    if (!allowed) {
      problems.push_back("changed outside the splice: " + d.key);
    }
  }
  return problems;
}

} // namespace melevel::app
