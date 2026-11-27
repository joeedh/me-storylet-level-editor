// The conversation graph reader and the rules it shares with the spec reader, with no
// game files: a small valid graph, then one change per refusal.

#include "app/conversation_graph.h"

#include "test_util.h"

#include <string>

test_init;

using melevel::app::ConversationSpec;
using melevel::app::NodeCheck;
using melevel::app::readConversationGraph;

namespace {

// Entry 0 is a checked start, entry 1 a silent start carrying a wheel link, entry 2 the
// end; reply 0 a checked Shepard line, reply 1 a silent pass-through.
const char *kGraph = R"({"version": 2, "levels": [{"level": "L.pcc", "conversations": [{
  "game": "le3", "package": "m_D", "name": "m_dlg", "resRefId": 1,
  "host": {"level": "L.pcc", "template": "T.pcc", "conversation": "t_D.t_dlg",
           "sequence": "Seq", "after": 847, "afterOutput": "False", "beforeStart": false,
           "startLike": "t_dlg", "stage": "owner"},
  "conditional": 9, "played": 30, "diagnostics": null, "speakers": [],
  "starts": [0, 1], "silent": 99,
  "entries": [
    {"id": 1, "speaker": -1, "listener": -2, "text": 10, "seconds": 2.5, "skippable": false,
     "check": {"bool": 5, "value": true}, "sets": 31, "transition": null,
     "replies": [{"reply": 0, "paraphrase": 99, "category": "REPLY_CATEGORY_DEFAULT"}]},
    {"id": 2, "speaker": -1, "listener": -2, "text": null, "seconds": 0, "skippable": true,
     "check": null, "sets": null, "transition": null,
     "replies": [{"reply": 0, "paraphrase": 11, "category": "REPLY_CATEGORY_AGREE"}]},
    {"id": 5, "speaker": -1, "listener": -2, "text": 13, "seconds": 3, "skippable": false,
     "check": null, "sets": null, "transition": null,
     "replies": [{"reply": 1, "paraphrase": 99, "category": "REPLY_CATEGORY_DEFAULT"}]}
  ],
  "replies": [
    {"id": 3, "type": "REPLY_STANDARD", "text": 12, "seconds": 1, "check": {"conditional": 7},
     "sets": null, "transition": 9000, "entries": [2]},
    {"id": 4, "type": "REPLY_AUTOCONTINUE", "text": null, "seconds": 0, "check": null,
     "sets": null, "transition": null, "entries": []}
  ],
  "strings": [{"id": 10, "text": "a", "female": null}, {"id": 11, "text": "b", "female": null},
              {"id": 12, "text": "c", "female": null}, {"id": 13, "text": "d", "female": null}]
}]}]})";

/** The graph with `from` (which must occur once) replaced by `to`, read. */
bool readsWith(const std::string &from, const std::string &to)
{
  std::string text = kGraph;
  size_t at = text.find(from);
  test_assert(at != std::string::npos && text.find(from, at + 1) == std::string::npos);
  text.replace(at, from.size(), to);
  return readConversationGraph(text).ok();
}

void testValid()
{
  auto graph = readConversationGraph(kGraph);
  test_assert(graph.ok());
  if (!graph.ok()) {
    return;
  }
  test_assert(graph.value().size() == 1 && graph.value()[0].conversations.size() == 1);
  const ConversationSpec &s = graph.value()[0].conversations[0];
  test_assert(s.level == "L.pcc" && s.templateConversation == "t_D.t_dlg");
  test_assert((s.starts == std::vector<int32_t>{0, 1}) && s.silent == 99);
  test_assert(s.entries[0].check == (NodeCheck{NodeCheck::Kind::Bool, 5, true}));
  test_assert(s.entries[1].silent && s.entries[1].text == 99 && !s.entries[1].check);
  test_assert(s.replies[0].check == (NodeCheck{NodeCheck::Kind::Conditional, 7, true}));
  test_assert(s.replies[0].transition == 9000 && s.replies[1].silent);
  test_assert(!s.diagnostics && !s.faceSets);
}

void testRefusals()
{
  // The study's rules: every key, nothing unknown, version 2.
  test_assert(!readsWith("\"version\": 2", "\"version\": 1"));
  test_assert(!readsWith("\"text\": 13, ", ""));
  test_assert(!readsWith("\"starts\": [0, 1]", "\"starts\": [0, 1], \"extra\": 1"));
  test_assert(!readsWith("\"diagnostics\": null", "\"diagnostics\": {\"out\": 1, "
                                                  "\"failed\": null, \"preloadDone\": 3}"));
  test_assert(readsWith("\"diagnostics\": null", "\"diagnostics\": {\"out\": 1, "
                                                 "\"failed\": 2, \"preloadDone\": 3}"));
  // Not built yet.
  test_assert(!readsWith("\"game\": \"le3\"", "\"game\": \"le2\""));
  test_assert(!readsWith("\"speakers\": []", "\"speakers\": [{\"tag\": \"x\", "
                                             "\"binding\": \"existing\"}]"));
  test_assert(!readsWith("{\"id\": 5, \"speaker\": -1", "{\"id\": 5, \"speaker\": 0"));
  test_assert(!readsWith("\"id\": 5, \"speaker\": -1, \"listener\": -2",
                         "\"id\": 5, \"speaker\": -1, \"listener\": -1"));
  test_assert(!readsWith("\"type\": \"REPLY_AUTOCONTINUE\"", "\"type\": \"REPLY_DIALOGEND\""));
  // Starts.
  test_assert(!readsWith("\"starts\": [0, 1]", "\"starts\": []"));
  test_assert(!readsWith("\"starts\": [0, 1]", "\"starts\": [0, 3]"));
  test_assert(!readsWith("\"starts\": [0, 1]", "\"starts\": [1, 0]"));
  test_assert(!readsWith("\"starts\": [0, 1]", "\"starts\": [0, 0]"));
  test_assert(!readsWith("\"starts\": [0, 1]", "\"starts\": [0]")); // the last is checked
  test_assert(readsWith("\"starts\": [0, 1]", "\"starts\": [1, 2]"));
  // Checks.
  test_assert(!readsWith("{\"bool\": 5, \"value\": true}", "{\"bool\": -5, \"value\": true}"));
  test_assert(!readsWith("{\"bool\": 5, \"value\": true}", "{\"bool\": 5}"));
  test_assert(!readsWith("{\"bool\": 5, \"value\": true}",
                         "{\"bool\": 5, \"value\": true, \"conditional\": 7}"));
  test_assert(readsWith("{\"bool\": 5, \"value\": true}", "{\"bool\": 5, \"value\": false}"));
  // Silent nodes.
  test_assert(!readsWith("\"silent\": 99", "\"silent\": null"));
  test_assert(!readsWith("\"silent\": 99", "\"silent\": 0"));
  test_assert(!readsWith("\"text\": null, \"seconds\": 0, \"skippable\": true",
                         "\"text\": null, \"seconds\": 0, \"skippable\": false"));
  test_assert(!readsWith("\"text\": null, \"seconds\": 0, \"skippable\": true",
                         "\"text\": null, \"seconds\": 1, \"skippable\": true"));
  test_assert(!readsWith("\"skippable\": true,\n     \"check\": null, \"sets\": null",
                         "\"skippable\": true,\n     \"check\": null, \"sets\": 32"));
  test_assert(!readsWith("\"type\": \"REPLY_STANDARD\", \"text\": 12",
                         "\"type\": \"REPLY_STANDARD\", \"text\": null"));
  test_assert(!readsWith("\"text\": 13, \"seconds\": 3", "\"text\": 99, \"seconds\": 3"));
  // Strings.
  test_assert(!readsWith("{\"id\": 13, \"text\": \"d\", \"female\": null}",
                         "{\"id\": 14, \"text\": \"d\", \"female\": null}"));
  test_assert(!readsWith("{\"id\": 11, \"text\": \"b\", \"female\": null}",
                         "{\"id\": 14, \"text\": \"b\", \"female\": null}"));
  test_assert(!readsWith("{\"id\": 13, \"text\": \"d\", \"female\": null}",
                         "{\"id\": 13, \"text\": \"d\", \"female\": null}, "
                         "{\"id\": 99, \"text\": \"e\", \"female\": null}"));
  test_assert(!readsWith("{\"id\": 13, \"text\": \"d\", \"female\": null}",
                         "{\"id\": 13, \"text\": \"d\", \"female\": \"e\"}"));
  test_assert(!readsWith("{\"id\": 13, \"text\": \"d\", \"female\": null}",
                         "{\"id\": 12, \"text\": \"d\", \"female\": null}"));
  // Levels.
  test_assert(!readsWith("\"host\": {\"level\": \"L.pcc\"", "\"host\": {\"level\": \"M.pcc\""));
  test_assert(!readsWith("{\"version\": 2, \"levels\": [", "{\"version\": 2, \"levels\": ["
                         "{\"level\": \"L.pcc\", \"conversations\": []}, "));
}

/** Two copies of the conversation in one level: they must differ in package, resource id
 *  and conditional. */
void testTwoInALevel()
{
  std::string text = kGraph;
  size_t open = text.find("\"conversations\": [") + std::string("\"conversations\": [").size();
  size_t close = text.rfind("]}]}");
  std::string conv = text.substr(open, close - open);
  auto with = [&](const std::string &second) {
    std::string t = text;
    t.insert(close, ", " + second);
    return readConversationGraph(t).ok();
  };
  auto changed = [&](std::string c, const std::string &from, const std::string &to) {
    c.replace(c.find(from), from.size(), to);
    return c;
  };
  std::string other = changed(changed(changed(conv, "\"m_D\"", "\"n_D\""), "\"resRefId\": 1",
                                      "\"resRefId\": 2"),
                              "\"conditional\": 9", "\"conditional\": 8");
  test_assert(with(other));
  test_assert(!with(changed(other, "\"n_D\"", "\"m_D\"")));
  test_assert(!with(changed(other, "\"resRefId\": 2", "\"resRefId\": 1")));
  test_assert(!with(changed(other, "\"conditional\": 8", "\"conditional\": 9")));
}

} // namespace

int main()
{
  testValid();
  testRefusals();
  testTwoInALevel();
  return test_end();
}
