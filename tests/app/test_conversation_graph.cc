// The conversation graph reader and the rules it shares with the spec reader, with no
// game files: a small valid graph, then one change per refusal.

#include "app/conversation_graph.h"

#include "test_util.h"

#include <string>

test_init;

using melevel::app::ConversationSpec;
using melevel::app::NodeCheck;
using melevel::app::StringSpec;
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

/** The graph with each `from` (which must occur once) replaced by its `to`, read. */
bool readsWithAll(const std::vector<std::pair<std::string, std::string>> &changes)
{
  std::string text = kGraph;
  for (const auto &[from, to] : changes) {
    size_t at = text.find(from);
    test_assert(at != std::string::npos && text.find(from, at + 1) == std::string::npos);
    text.replace(at, from.size(), to);
  }
  return readConversationGraph(text).ok();
}

bool readsWith(const std::string &from, const std::string &to)
{
  return readsWithAll({{from, to}});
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
                         "{\"id\": 12, \"text\": \"d\", \"female\": null}"));
  // Levels.
  test_assert(!readsWith("\"host\": {\"level\": \"L.pcc\"", "\"host\": {\"level\": \"M.pcc\""));
  test_assert(!readsWith("{\"version\": 2, \"levels\": [", "{\"version\": 2, \"levels\": ["
                         "{\"level\": \"L.pcc\", \"conversations\": []}, "));
}

/** Speakers besides the owner: entry 5 spoken by speaker 0 to speaker 1, then each
 *  rule broken once. */
void testSpeakers()
{
  const std::pair<std::string, std::string> two = {
      "\"speakers\": []", "\"speakers\": [{\"tag\": \"nor_adams\", \"binding\": "
                          "\"existing\"}, {\"tag\": \"hench_tali\", \"binding\": \"party\"}]"};
  const std::pair<std::string, std::string> uses = {
      "{\"id\": 5, \"speaker\": -1, \"listener\": -2",
      "{\"id\": 5, \"speaker\": 0, \"listener\": 1"};
  test_assert(readsWithAll({two, uses}));
  auto graph = readConversationGraph([&] {
    std::string t = kGraph;
    for (const auto &[from, to] : {two, uses}) {
      t.replace(t.find(from), from.size(), to);
    }
    return t;
  }());
  test_assert(graph.ok());
  if (graph.ok()) {
    const ConversationSpec &s = graph.value()[0].conversations[0];
    test_assert(s.speakers.size() == 2 && s.speakers[0].tag == "nor_adams" &&
                s.speakers[1].binding == "party");
    test_assert(s.entries[2].speaker == 0 && s.entries[2].listener == 1);
    test_assert(s.entries[0].speaker == -1 && s.entries[0].listener == -2);
  }
  auto with = [&](const std::string &from, const std::string &to) {
    std::pair<std::string, std::string> changedTwo = two, changedUses = uses;
    for (auto *c : {&changedTwo, &changedUses}) {
      if (size_t at = c->second.find(from); at != std::string::npos) {
        c->second.replace(at, from.size(), to);
      }
    }
    return readsWithAll({changedTwo, changedUses});
  };
  // The owner may listen, and a speaker may be their own listener. Entry 1 then has a
  // speaker listen, so that both stay in use.
  const std::pair<std::string, std::string> first = {
      "{\"id\": 1, \"speaker\": -1, \"listener\": -2",
      "{\"id\": 1, \"speaker\": -1, \"listener\": 0"};
  test_assert(readsWithAll({two, first, {uses.first, "{\"id\": 5, \"speaker\": 1, "
                                                     "\"listener\": -1"}}));
  test_assert(readsWithAll({two, {first.first, "{\"id\": 1, \"speaker\": -1, "
                                               "\"listener\": 1"},
                            {uses.first, "{\"id\": 5, \"speaker\": 0, \"listener\": 0"}}));
  test_assert(!with("\"listener\": 1", "\"listener\": 0")); // hench_tali unused
  // A voice reads; version 2 gives it no name.
  test_assert(with("\"party\"", "\"voice\""));
  // Refused: a repeated tag (ignoring case), an empty tag, an unused speaker, Shepard or
  // an unknown index speaking, an unknown listener, and a name in version 2.
  test_assert(!with("\"party\"", "\"party\", \"name\": 10"));
  test_assert(!with("\"hench_tali\"", "\"NOR_Adams\""));
  test_assert(!with("\"hench_tali\"", "\"\""));
  test_assert(!with("\"speaker\": 0", "\"speaker\": -2"));
  test_assert(!with("\"speaker\": 0", "\"speaker\": 2"));
  test_assert(!with("\"listener\": 1", "\"listener\": 2"));
  test_assert(!with("\"listener\": 1", "\"listener\": -3"));
  test_assert(!readsWith("\"speakers\": []", "\"speakers\": [{\"tag\": \"x\", "
                                             "\"binding\": \"existing\"}]"));
  test_assert(!readsWith("{\"id\": 5, \"speaker\": -1", "{\"id\": 5, \"speaker\": 0"));
  test_assert(!with("\"binding\": \"existing\"}, ", "\"binding\": \"existing\", \"x\": 1}, "));
}

/** Version 3: every speaker has a name, a string id or null, and only a voice's may be one. */
void testVoices()
{
  const std::pair<std::string, std::string> v3 = {"\"version\": 2", "\"version\": 3"};
  const std::pair<std::string, std::string> uses = {
      "{\"id\": 5, \"speaker\": -1, \"listener\": -2",
      "{\"id\": 5, \"speaker\": 0, \"listener\": 1"};
  auto speakers = [&](const std::string &list) {
    return readsWithAll({v3, uses, {"\"speakers\": []", "\"speakers\": [" + list + "]"}});
  };
  const std::string adams =
      "{\"tag\": \"nor_adams\", \"binding\": \"existing\", \"name\": null}";
  const std::string voice = "{\"tag\": \"mod_x_voice\", \"binding\": \"voice\", \"name\": 13}";
  test_assert(speakers(adams + ", " + voice));
  {
    std::string t = kGraph;
    for (const auto &[from, to] :
         {v3, uses, {"\"speakers\": []", "\"speakers\": [" + adams + ", " + voice + "]"}}) {
      t.replace(t.find(from), from.size(), to);
    }
    auto graph = readConversationGraph(t);
    test_assert(graph.ok());
    if (graph.ok()) {
      const ConversationSpec &s = graph.value()[0].conversations[0];
      test_assert(!s.speakers[0].name && s.speakers[1].name == 13 &&
                  s.speakers[1].binding == "voice");
    }
  }
  // A voice with no name; a name with no string; a name on an existing speaker; no name
  // key in version 3.
  test_assert(speakers(adams + ", {\"tag\": \"mod_x_voice\", \"binding\": \"voice\", "
                               "\"name\": null}"));
  test_assert(!speakers(adams + ", {\"tag\": \"mod_x_voice\", \"binding\": \"voice\", "
                                "\"name\": 77}"));
  test_assert(!speakers("{\"tag\": \"nor_adams\", \"binding\": \"existing\", \"name\": 13}, " +
                        voice));
  test_assert(!speakers("{\"tag\": \"nor_adams\", \"binding\": \"existing\"}, " + voice));
}

/** Across conversations: a voice tag is never another speaker's, and has one name a level. */
void testVoicesAcross()
{
  std::string text = kGraph;
  text.replace(text.find("\"version\": 2"), 12, "\"version\": 3");
  size_t open = text.find("\"conversations\": [") + std::string("\"conversations\": [").size();
  size_t close = text.rfind("]}]}");
  std::string conv = text.substr(open, close - open);
  auto changed = [](std::string c, const std::string &from, const std::string &to) {
    c.replace(c.find(from), from.size(), to);
    return c;
  };
  auto withSpeaker = [&](std::string c, const std::string &speaker) {
    c = changed(c, "\"speakers\": []", "\"speakers\": [" + speaker + "]");
    return changed(c, "{\"id\": 5, \"speaker\": -1", "{\"id\": 5, \"speaker\": 0");
  };
  std::string other = changed(changed(changed(conv, "\"m_D\"", "\"n_D\""), "\"resRefId\": 1",
                                      "\"resRefId\": 2"),
                              "\"conditional\": 9", "\"conditional\": 8");
  const std::string voice = "{\"tag\": \"mod_x_voice\", \"binding\": \"voice\", \"name\": 13}";
  auto both = [&](const std::string &a, const std::string &b) {
    std::string t = text;
    t.replace(open, close - open, withSpeaker(conv, a) + ", " + withSpeaker(other, b));
    return readConversationGraph(t).ok();
  };
  test_assert(both(voice, voice)); // one voice, shared
  test_assert(!both(voice, "{\"tag\": \"MOD_X_VOICE\", \"binding\": \"voice\", \"name\": 12}"));
  test_assert(!both(voice, "{\"tag\": \"mod_x_voice\", \"binding\": \"existing\", "
                           "\"name\": null}"));
}

/**
 * A start's speakers: entry 0 (the owner) leads to entries 1 and 2, and entry 1 to entry 3,
 * which loops back to 0. Depth-first gives [-1, 0, 2, 1]; breadth-first would give
 * [-1, 0, 1, 2]. Entry 2 is silent and still counts; listeners don't.
 */
void testStartSpeakers()
{
  using melevel::app::EntrySpec;
  using melevel::app::ReplyLink;
  using melevel::app::ReplySpec;
  using melevel::app::startSpeakers;
  ConversationSpec s;
  auto entry = [](int32_t speaker, int32_t listener, std::vector<int32_t> replies) {
    EntrySpec e;
    e.speaker = speaker;
    e.listener = listener;
    for (int32_t r : replies) {
      e.replies.push_back(ReplyLink{r, 0, ""});
    }
    return e;
  };
  auto reply = [](std::vector<int32_t> entries) {
    ReplySpec r;
    r.entries = std::move(entries);
    return r;
  };
  s.entries = {entry(-1, -2, {0}), entry(0, 2, {1}), entry(1, -2, {}), entry(2, 0, {2})};
  s.entries[2].silent = true;
  s.replies = {reply({1, 2}), reply({3}), reply({0})};
  test_assert((startSpeakers(s, 0) == std::vector<int32_t>{-1, 0, 2, 1}));
  test_assert((startSpeakers(s, 2) == std::vector<int32_t>{1}));
  test_assert((startSpeakers(s, 3) == std::vector<int32_t>{2, -1, 0, 1}));
}

/** Two copies of the conversation in one level: they must differ in package, resource id
 *  and conditional. */
void testStrings()
{
  const std::string d = "{\"id\": 13, \"text\": \"d\", \"female\": null}";
  auto with = [&](const std::string &str) { return readsWith(d, str); };
  // Kept, with a female text.
  {
    std::string text = kGraph;
    text.replace(text.find(d), d.size(),
                 "{\"id\": 13, \"text\": \"d\", \"female\": \"Caf\\u00e9\"}");
    auto graph = readConversationGraph(text);
    test_assert(graph.ok());
    if (graph.ok()) {
      const std::vector<StringSpec> &strs = graph.value()[0].conversations[0].strings;
      test_assert(strs.size() == 4 && strs[3].id == 13 && strs[3].text == "d" &&
                  strs[3].female == std::string("Caf\xc3\xa9") && strs[0].text == "a" &&
                  !strs[0].female);
    }
  }
  test_assert(!with("{\"id\": 13, \"text\": \"d\", \"female\": \"\"}"));  // empty
  test_assert(!with("{\"id\": 13, \"text\": \"d\", \"female\": \"d\"}")); // the same
  test_assert(!with("{\"id\": 13, \"text\": \"d\\r\\n\", \"female\": null}"));
  test_assert(!with("{\"id\": 13, \"text\": \"d\", \"female\": \"e\\r\"}"));
  test_assert(with("{\"id\": 13, \"text\": \"d\\ne\", \"female\": null}"));
  test_assert(!with(d + ", {\"id\": 134217728, \"text\": \"x\", \"female\": null}"));
  test_assert(with(d + ", {\"id\": 134217727, \"text\": \"x\", \"female\": null}"));
  // An id from another TLK needs no string, but only when named as external.
  const std::string text10 = "\"text\": 10, ";
  std::string text = kGraph;
  text.replace(text.find(text10), text10.size(), "\"text\": 134217731, ");
  test_assert(!readConversationGraph(text).ok());
  test_assert(readConversationGraph(text, {134217731}).ok());
}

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
  // One set of TLKs: an id has one string across the graph, and no silent id is another
  // conversation's string.
  test_assert(!with(changed(other, "{\"id\": 13, \"text\": \"d\"",
                            "{\"id\": 13, \"text\": \"D\"")));
  test_assert(!with(changed(other, "{\"id\": 13, \"text\": \"d\", \"female\": null",
                            "{\"id\": 13, \"text\": \"d\", \"female\": \"e\"")));
  std::string silent = changed(changed(changed(other, "\"silent\": 99", "\"silent\": 98"),
                                       "\"paraphrase\": 99", "\"paraphrase\": 98"),
                               "\"paraphrase\": 99", "\"paraphrase\": 98");
  test_assert(with(silent));
  test_assert(!with(changed(silent, "{\"id\": 13,", "{\"id\": 99, \"text\": \"x\", "
                                                      "\"female\": null}, {\"id\": 13,")));
}

} // namespace

int main()
{
  testValid();
  testRefusals();
  testSpeakers();
  testVoices();
  testVoicesAcross();
  testStartSpeakers();
  testStrings();
  testTwoInALevel();
  return test_end();
}
