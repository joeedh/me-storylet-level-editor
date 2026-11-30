#include "app/export_reader.h"

#include "ue3/level.h"
#include "ue3/values.h"

namespace melevel::app {

using namespace ue3;

std::string lowerAscii(std::string_view text)
{
  std::string out(text);
  for (char &c : out) {
    if (c >= 'A' && c <= 'Z') {
      c = char(c - 'A' + 'a');
    }
  }
  return out;
}

Result<const std::vector<Property> *> ExportReader::props(ObjectIndex i)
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

Result<std::span<const uint8_t>> ExportReader::binary(ObjectIndex i)
{
  UE3_TRY(props(i).status());
  auto data = p_.exportData(size_t(i) - 1);
  return data.subspan(read_.at(i).end);
}

std::string ExportReader::className(ObjectIndex i) const
{
  return i > 0 && size_t(i) <= p_.exports.size()
             ? p_.className(p_.exports[size_t(i) - 1].classIndex)
             : "";
}

Result<ObjectIndex> ExportReader::persistentLevel() const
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

Result<std::vector<ObjectIndex>> ExportReader::actors()
{
  UE3_TRY_ASSIGN(ObjectIndex level, persistentLevel());
  UE3_TRY_ASSIGN(auto bin, binary(level));
  UE3_TRY_ASSIGN(LevelActors la, readLevelActors(bin));
  return la.actors;
}

const Property *ExportReader::find(ObjectIndex i, std::string_view name)
{
  auto p = props(i);
  return p.ok() ? values::find(*p.value(), name) : nullptr;
}

std::optional<std::string> ExportReader::tag(ObjectIndex i)
{
  const Property *t = find(i, "Tag");
  return t ? std::optional<std::string>(lowerAscii(p_.nameText(t->value.name))) : std::nullopt;
}

std::optional<std::array<float, 3>> ExportReader::location(ObjectIndex i)
{
  const Property *l = find(i, "location");
  if (!l) {
    return std::nullopt;
  }
  std::array<float, 3> out{};
  const char *axes[] = {"X", "Y", "Z"};
  for (size_t k = 0; k < 3; k++) {
    const Property *m = values::find(l->value.props, axes[k]);
    out[k] = m ? m->value.f : 0.f;
  }
  return out;
}

ObjectIndex ExportReader::startOf(std::string_view sequence, std::string_view startLike)
{
  ObjectIndex seq = 0;
  for (size_t i = 0; i < p_.exports.size(); i++) {
    ObjectIndex at = ObjectIndex(i + 1);
    if (className(at) == "Sequence" && p_.objectName(at) == sequence) {
      seq = seq ? -1 : at;
    }
  }
  const Property *objects = seq > 0 ? find(seq, "SequenceObjects") : nullptr;
  ObjectIndex start = 0;
  for (const Value &o : objects ? objects->value.items : std::vector<Value>{}) {
    if (className(o.i) != "SFXSeqAct_StartConversation") {
      continue;
    }
    const Property *conv = find(o.i, "Conv");
    if (conv && conv->value.i != 0 && p_.objectName(conv->value.i) == startLike) {
      if (start) {
        return 0;
      }
      start = o.i;
    }
  }
  return start;
}

std::vector<ObjectIndex> ExportReader::linked(ObjectIndex op, std::string_view desc)
{
  std::vector<ObjectIndex> out;
  const Property *vars = find(op, "VariableLinks");
  for (const Value &link : vars ? vars->value.items : std::vector<Value>{}) {
    const Property *d = values::find(link.props, "LinkDesc");
    const Property *l = values::find(link.props, "LinkedVariables");
    if (d && d->value.str.text == desc && l) {
      for (const Value &v : l->value.items) {
        out.push_back(v.i);
      }
    }
  }
  return out;
}

std::vector<ObjectIndex> ExportReader::outputs(ObjectIndex op)
{
  std::vector<ObjectIndex> out;
  const Property *outs = find(op, "OutputLinks");
  for (const Value &o : outs ? outs->value.items : std::vector<Value>{}) {
    const Property *links = values::find(o.props, "Links");
    for (const Value &l : links ? links->value.items : std::vector<Value>{}) {
      if (const Property *to = values::find(l.props, "LinkedOp"); to && to->value.i > 0) {
        out.push_back(to->value.i);
      }
    }
  }
  return out;
}

} // namespace melevel::app
