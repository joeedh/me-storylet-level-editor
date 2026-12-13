// The probe reader and its fit to a graph, with no game files: a valid probe, then one
// change per refusal.

#include "app/conversation_probe.h"

#include "test_util.h"

#include <string>

test_init;

using melevel::app::checkProbe;
using melevel::app::entryNonTextLine;
using melevel::app::faceSetTag;
using melevel::app::EntrySpec;
using melevel::app::GraphLevel;
using melevel::app::NodeProbe;
using melevel::app::probeOf;
using melevel::app::readConversationGraph;
using melevel::app::readProbe;

namespace {

// Entries 1 and 5 are spoken and 2 silent; reply 3 is spoken and 4 silent.
const char *kGraph = R"({"version": 2, "levels": [{"level": "L.pcc", "conversations": [{
  "game": "le3", "package": "m_D", "name": "m_dlg", "resRefId": 1,
  "host": {"level": "L.pcc", "template": "T.pcc", "conversation": "t_D.t_dlg",
           "sequence": "Seq", "after": 847, "afterOutput": "False", "beforeStart": false,
           "startLike": "t_dlg", "stage": "owner"},
  "conditional": 9, "played": 30, "diagnostics": null, "speakers": [],
  "starts": [0], "silent": 99,
  "entries": [
    {"id": 1, "speaker": -1, "listener": -2, "text": 10, "seconds": 2.5, "skippable": true,
     "check": null, "sets": 31, "transition": null,
     "replies": [{"reply": 0, "paraphrase": 99, "category": "REPLY_CATEGORY_DEFAULT"}]},
    {"id": 2, "speaker": -1, "listener": -2, "text": null, "seconds": 0, "skippable": true,
     "check": null, "sets": null, "transition": null,
     "replies": [{"reply": 1, "paraphrase": 99, "category": "REPLY_CATEGORY_DEFAULT"}]},
    {"id": 5, "speaker": -1, "listener": -2, "text": 13, "seconds": 3, "skippable": false,
     "check": null, "sets": null, "transition": null, "replies": []}
  ],
  "replies": [
    {"id": 3, "type": "REPLY_STANDARD", "text": 12, "seconds": 1, "check": null,
     "sets": null, "transition": null, "entries": [1]},
    {"id": 4, "type": "REPLY_AUTOCONTINUE", "text": null, "seconds": 0, "check": null,
     "sets": null, "transition": null, "entries": [2]}
  ],
  "strings": [{"id": 10, "text": "a", "female": null}, {"id": 12, "text": "c", "female": null},
              {"id": 13, "text": "d", "female": null}]
}]}]})";

const char *kProbe = R"({"version": 2, "conversations": {"m_D.m_dlg": {"nodes": {
  "1": {"nonTextLine": true, "subtitle": 14, "voTrack": false, "completedSets": 32},
  "3": {"completedSets": 33}
}}}})";

std::vector<GraphLevel> graph()
{
  auto g = readConversationGraph(kGraph);
  test_assert(g.ok());
  return g.ok() ? g.value() : std::vector<GraphLevel>{};
}

/** The probe with `from` (which must occur once) replaced by `to`, read and fitted. */
bool fitsWith(const std::string &from, const std::string &to)
{
  std::string text = kProbe;
  size_t at = text.find(from);
  test_assert(at != std::string::npos && text.find(from, at + 1) == std::string::npos);
  text.replace(at, from.size(), to);
  auto probe = readProbe(text);
  return probe.ok() && checkProbe(probe.value(), graph()).ok();
}

void testValid()
{
  auto probe = readProbe(kProbe);
  test_assert(probe.ok());
  if (!probe.ok()) {
    return;
  }
  test_assert(checkProbe(probe.value(), graph()).ok());
  test_assert(probe.value().size() == 1 && probe.value().count("m_D.m_dlg"));
  const auto &c = probe.value().at("m_D.m_dlg");
  const NodeProbe &e = probeOf(&c, 1);
  test_assert(e.nonTextLine == true && e.subtitle == 14 && !e.voTrack &&
              e.completedSets == 32);
  test_assert((e.describe() == std::vector<std::string>{"nonTextLine=true", "subtitle=14",
                                                        "voTrack=false",
                                                        "completedSets=32"}));
  const NodeProbe &r = probeOf(&c, 3);
  test_assert(!r.nonTextLine && !r.subtitle && r.voTrack && r.completedSets == 33);
  // A node without settings, and no probe at all, are built plainly.
  test_assert(probeOf(&c, 5).describe().empty() && probeOf(nullptr, 1).describe().empty());
  // The writer's rule: a spoken skippable entry is a non-text line, unless a probe says.
  std::vector<GraphLevel> levels = graph();
  const auto &spec = levels[0].conversations[0];
  test_assert(entryNonTextLine(spec.entries[0], probeOf(nullptr, 1)));
  test_assert(!entryNonTextLine(spec.entries[1], probeOf(nullptr, 2))); // silent
  test_assert(!entryNonTextLine(spec.entries[2], probeOf(nullptr, 5))); // unskippable
  NodeProbe off;
  off.nonTextLine = false;
  test_assert(!entryNonTextLine(spec.entries[0], off));
  test_assert((off.describe() == std::vector<std::string>{"nonTextLine=false"}));
}

void testRefusals()
{
  test_assert(!fitsWith("\"version\": 2", "\"version\": 1"));
  test_assert(!fitsWith("{\"nodes\": {", "{\"extra\": 1, \"nodes\": {"));
  // Face sets may be given only to a speaker, and the graph has none.
  const std::string nodes = "{\"nodes\": {";
  test_assert(!fitsWith(nodes, "{\"faceSetsFrom\": {\"x\": \"y\"}, \"nodes\": {"));
  std::string from = kProbe;
  from.replace(from.find(nodes), nodes.size(),
               "{\"faceSetsFrom\": {\"x\": \"y\"}, \"nodes\": {");
  auto read = readProbe(from);
  test_assert(read.ok());
  if (read.ok()) {
    const auto &c = read.value().at("m_D.m_dlg");
    test_assert(faceSetTag(&c, "x") == "y" && faceSetTag(&c, "z") == "z" &&
                faceSetTag(nullptr, "x") == "x");
  }
  std::string empty = kProbe;
  empty.replace(empty.find(nodes), nodes.size(),
                "{\"faceSetsFrom\": {\"x\": \"\"}, \"nodes\": {");
  test_assert(!readProbe(empty).ok());
  test_assert(!fitsWith("\"completedSets\": 33", "\"completedSets\": 33, \"extra\": 1"));
  test_assert(!fitsWith("\"subtitle\": 14", "\"subtitle\": 0"));
  test_assert(!fitsWith("\"completedSets\": 32", "\"completedSets\": -1"));
  test_assert(!fitsWith("\"voTrack\": false", "\"voTrack\": 0"));
  test_assert(!fitsWith("\"3\": {", "\"x3\": {"));
  // Not in the graph.
  test_assert(!fitsWith("\"m_D.m_dlg\"", "\"n_D.m_dlg\""));
  test_assert(!fitsWith("\"3\": {", "\"6\": {"));
  // Silent nodes have no Kismet.
  test_assert(!fitsWith("\"3\": {", "\"2\": {"));
  test_assert(!fitsWith("\"3\": {", "\"4\": {"));
  // A reply takes only completedSets, switchCamera and audio.
  test_assert(!fitsWith("\"completedSets\": 33", "\"nonTextLine\": true"));
  test_assert(fitsWith("\"completedSets\": 33", "\"audio\": \"a.wav\""));
  // Audio is a file, or a male and a female one; vanilla's events can't be given (they
  // played nothing in game).
  const std::string one = "\"completedSets\": 32";
  test_assert(fitsWith(one, one + ", \"audio\": \"a.wav\""));
  const std::string both = ", \"audio\": {\"male\": \"m.wav\", \"female\": \"f.wav\"}";
  test_assert(fitsWith(one, one + both));
  test_assert(!fitsWith(one, one + ", \"audio\": \"\""));
  test_assert(!fitsWith(one, one + ", \"audio\": {\"male\": \"m.wav\"}"));
  test_assert(!fitsWith(one, one + ", \"audio\": {\"male\": \"m.wav\", \"female\": null}"));
  test_assert(!fitsWith(one, one + ", \"audio\": {\"male\": \"m.wav\", \"female\": \"\"}"));
  test_assert(!fitsWith(one, one + ", \"audio\": 1"));
  test_assert(!fitsWith(one, one + ", \"soundEvents\": [\"p.VO_1_m_Play\", \"p.VO_1_f_Play\"]"));
  // The sound objects' order, for a test.
  test_assert(fitsWith(nodes, "{\"reverseSoundObjects\": true, \"nodes\": {"));
  test_assert(!fitsWith(nodes, "{\"reverseSoundObjects\": 1, \"nodes\": {"));
  test_assert(!fitsWith("\"completedSets\": 33", "\"subtitle\": 15"));
  test_assert(!fitsWith("\"completedSets\": 33", "\"voTrack\": false"));
  test_assert(fitsWith("\"completedSets\": 33", "\"voTrack\": true"));
  test_assert(fitsWith("\"3\": {\"completedSets\": 33}", "\"5\": {\"subtitle\": 15}"));
}

} // namespace

int main()
{
  testValid();
  testRefusals();
  return test_end();
}
