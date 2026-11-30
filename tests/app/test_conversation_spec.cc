// The JSON reader and the conversation spec reader, with no game files.

#include "app/conversation_spec.h"
#include "app/json.h"

#include "test_util.h"

#include <string>

test_init;

using melevel::app::ConversationSpec;
using melevel::app::Json;
using melevel::app::readConversationSpec;

namespace {

void testJson()
{
  auto doc = Json::parse(R"( {"a": [1, -2.5, true, null], "s": "x\"\\\n\u00e9\ud83d\ude00",
                              "big": 2147483648, "o": {}} )");
  test_assert(doc.ok());
  if (!doc.ok()) {
    return;
  }
  const Json &j = doc.value();
  test_assert(j.members().size() == 4 && j.members()[0].first == "a");
  const Json *a = j.find("a");
  test_assert(a && a->items().size() == 4);
  test_assert(a->items()[0].integer() == 1);
  test_assert(!a->items()[1].integer() && a->items()[1].number() == -2.5);
  test_assert(a->items()[2].boolean() == true && a->items()[3].isNull());
  test_assert(j.find("s")->string() == std::string("x\"\\\n\xc3\xa9\xf0\x9f\x98\x80"));
  test_assert(j.find("big")->integer() == 2147483648ll);
  test_assert(!j.find("missing"));
  // A float field's value rounds once, straight to 32 bits.
  test_assert(Json::parse("9.1").value().number32() == 9.1f);

  for (const char *bad : {"", "{", "[1,]", "{\"a\":1,\"a\":2}", "1 2", "\"\\x\"", "01x",
                          "\"\\ud800\"", "-", "1.", "tru", "{\"a\" 1}", "\"a\nb\""}) {
    test_assert(!Json::parse(bad).ok());
  }
}

const char *kSpec = R"({
  "level": "DLC/L.pcc", "template": "DLC/L_LOC_INT.pcc", "templateConversation": "t_D.t_dlg",
  "package": "mod_D", "name": "mod_dlg", "resRefId": 90011, "sequence": "Seq",
  "after": 847, "afterOutput": "False", "startLike": "t_dlg", "stage": "owner",
  "conditional": 9001, "played": 30003,
  "diagnostics": {"out": 30004, "failed": null, "preloadDone": 30006},
  "entries": [
    {"id": 1, "text": 10, "seconds": 8.5, "sets": 30007, "skippable": false,
     "replies": [{"reply": 0, "paraphrase": 11, "category": "REPLY_CATEGORY_DEFAULT"}]},
    {"id": 2, "text": 12, "seconds": 9.1, "replies": []}
  ],
  "replies": [
    {"id": 3, "text": 13, "type": "REPLY_STANDARD", "entries": [1], "seconds": 2.5,
     "sets": 30011, "transition": 9000}
  ]
})";

/** The spec with `from` replaced by `to`, read. */
bool readsWith(const std::string &from, const std::string &to)
{
  std::string text = kSpec;
  size_t at = text.find(from);
  test_assert(at != std::string::npos);
  text.replace(at, from.size(), to);
  return readConversationSpec(text).ok();
}

void testSpec()
{
  auto spec = readConversationSpec(kSpec);
  test_assert(spec.ok());
  if (!spec.ok()) {
    return;
  }
  const ConversationSpec &s = spec.value();
  test_assert(s.package == "mod_D" && s.after == 847 && s.afterOutput == "False");
  test_assert(!s.beforeStart && s.stage == "owner" && !s.faceSets);
  test_assert(s.diagnostics && s.diagnostics->out == 30004 && !s.diagnostics->failed);
  test_assert(s.entries.size() == 2 && s.entries[0].seconds == 8.5f);
  test_assert(s.entries[0].replies.size() == 1 && s.entries[0].replies[0].paraphrase == 11);
  test_assert(!s.entries[1].sets && !s.entries[1].skippable);
  test_assert(s.replies[0].transition == 9000 && s.replies[0].entries.size() == 1);

  // Each of the builder's refusals.
  test_assert(readsWith("\"stage\": \"owner\"", "\"stage\": \"copy\""));
  test_assert(!readsWith("\"stage\": \"owner\"", "\"stage\": \"cameras\""));
  test_assert(!readsWith("\"stage\": \"owner\"", "\"stage\": \"all\""));
  test_assert(!readsWith("\"resRefId\"", "\"resRefID\""));
  test_assert(!readsWith("{\"id\": 2,", "{\"id\": 1,"));
  test_assert(!readsWith("\"entries\": [1]", "\"entries\": [2]"));
  test_assert(!readsWith("\"reply\": 0", "\"reply\": 1"));
  test_assert(!readsWith("\"type\": \"REPLY_STANDARD\"", "\"type\": \"REPLY_DIALOG\""));
  test_assert(!readsWith("\"transition\": 9000", "\"transition\": 0"));
  test_assert(!readsWith("\"afterOutput\": \"False\",", ""));
  test_assert(!readsWith("\"after\": 847,", "\"after\": 847, \"beforeStart\": true,"));
  test_assert(
      readsWith("\"after\": 847, \"afterOutput\": \"False\",", "\"beforeStart\": true,"));
  test_assert(!readsWith("\"seconds\": 8.5", "\"seconds\": \"8.5\""));
  test_assert(!readsWith("\"resRefId\": 90011", "\"resRefId\": 4294967296"));
  test_assert(!readConversationSpec(R"({"entries": []})").ok());
}

} // namespace

int main()
{
  testJson();
  testSpec();
  return test_end();
}
