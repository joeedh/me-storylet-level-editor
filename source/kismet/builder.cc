#include "kismet/builder.h"

#include "ue3/values.h"

#include <algorithm>
#include <map>

namespace melevel::kismet {

namespace {

using namespace ue3;
using namespace ue3::values;

bool equalsNoCase(std::string_view a, std::string_view b)
{
  return a.size() == b.size() &&
         std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           auto low = [](char c) { return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c; };
           return low(x) == low(y);
         });
}

std::string lastPart(std::string_view path)
{
  size_t dot = path.rfind('.');
  return std::string(dot == std::string_view::npos ? path : path.substr(dot + 1));
}

std::string rootPart(std::string_view path)
{
  return std::string(path.substr(0, path.find('.')));
}

/**
 * ObjInstanceVersion of the classes this tool creates, from LEC's table
 * (`SequenceObjects` in LE3ObjectInfo.json). The vanilla instances have the same values.
 */
const std::map<std::string, int32_t, std::less<>> kObjInstanceVersion = {
    {"Sequence", 3},
    {"SeqAct_Interp", 6},
    {"SFXSeqAct_StartConversation", 5},
    {"BioSeqEvt_ConvNode", 1},
    {"BioSeqAct_EndCurrentConvNode", 1},
    {"InterpData", 1},
    {"SeqAct_SetBool", 1},
    {"SeqVar_Bool", 1},
    {"BioSeqVar_StoryManagerBool", 1},
    {"BioSeqAct_PMCheckConditional", 1},
};

/** The sequence variables' fixed defaults (LEC's `GetSequenceObjectDefaults`). */
std::optional<std::vector<Property>> variableDefaults(std::string_view className)
{
  if (className == "SeqVar_Bool") {
    return std::vector<Property>{prop("bValue", intValue(0))};
  }
  if (className == "SeqVar_Int") {
    return std::vector<Property>{prop("IntValue", intValue(0))};
  }
  if (className == "SeqVar_Float") {
    return std::vector<Property>{prop("FloatValue", floatValue(0))};
  }
  if (className == "SeqVar_Object") {
    return std::vector<Property>{prop("ObjValue", objectValue(0))};
  }
  if (className == "BioSeqVar_StoryManagerBool" ||
      className == "BioSeqVar_StoryManagerFloat" ||
      className == "BioSeqVar_StoryManagerInt" ||
      className == "BioSeqVar_StoryManagerStateId") {
    return std::vector<Property>{prop("m_nIndex", intValue(-1))};
  }
  if (className == "InterpData" || className == "SeqVar_Player") {
    return std::vector<Property>{};
  }
  return std::nullopt;
}

Value linkStruct(ObjectIndex op, int32_t input)
{
  return structValue("SeqOpOutputInputLink", {prop("LinkedOp", objectValue(op)),
                                              prop("InputLinkIdx", intValue(input))});
}

} // namespace

KismetBuilder::KismetBuilder(PackageBuilder &package, Schemas &schemas)
    : package_(package), schemas_(schemas)
{
}

Result<std::vector<Property> *> KismetBuilder::props(ObjectIndex index)
{
  return package_.properties(index, schemas_);
}

Status KismetBuilder::set(ObjectIndex index, std::string name, Value value)
{
  UE3_TRY_ASSIGN(std::vector<Property> * p, props(index));
  values::set(*p, std::move(name), std::move(value));
  return Status();
}

std::string KismetBuilder::classNameOf(ObjectIndex index) const
{
  const Package &p = package_.package();
  if (index > 0) {
    return p.className(p.exports[size_t(index) - 1].classIndex);
  }
  if (index < 0) {
    return p.nameText(p.imports[size_t(-int64_t(index)) - 1].className);
  }
  return "";
}

Result<ObjectIndex> KismetBuilder::importPath(std::string_view path,
                                              std::optional<std::string_view> className,
                                              std::string_view classPackage)
{
  const Package &p = package_.package();
  ObjectIndex found = package_.findExport(path);
  if (!found) {
    found = package_.findImport(path);
  }
  if (found) {
    if (!className || equalsNoCase(classNameOf(found), *className)) {
      return found;
    }
    // Another entry at the same path may have the class.
    for (size_t i = 0; i < p.imports.size(); i++) {
      ObjectIndex at = -ObjectIndex(i + 1);
      if (equalsNoCase(p.objectPath(at), path) && equalsNoCase(classNameOf(at), *className)) {
        return at;
      }
    }
    for (size_t i = 0; i < p.exports.size(); i++) {
      ObjectIndex at = ObjectIndex(i + 1);
      if (equalsNoCase(p.objectPath(at), path) && equalsNoCase(classNameOf(at), *className)) {
        return at;
      }
    }
  }
  ObjectIndex outer = 0;
  size_t dot = path.rfind('.');
  if (dot != std::string_view::npos) {
    UE3_TRY_ASSIGN(outer, importPath(path.substr(0, dot), std::nullopt));
  }
  ImportEntry e;
  e.name = package_.nameRef(lastPart(path));
  e.className = package_.nameRef(className ? *className : "Package");
  e.classPackage = package_.nameRef(classPackage);
  e.outer = outer;
  return package_.addImport(e);
}

Result<ObjectIndex> KismetBuilder::ensureClass(std::string_view className,
                                               std::string_view definedIn)
{
  const Package &p = package_.package();
  // A top-level class of that name, then the first class import or class export by name.
  for (ObjectIndex at : {package_.findImport(className), package_.findExport(className)}) {
    if (at && classNameOf(at) == "Class") {
      return at;
    }
  }
  for (size_t i = 0; i < p.imports.size(); i++) {
    const ImportEntry &im = p.imports[i];
    if (p.nameText(im.className) == "Class" &&
        equalsNoCase(p.names[size_t(im.name.index)].text, className)) {
      return -ObjectIndex(i + 1);
    }
  }
  for (size_t i = 0; i < p.exports.size(); i++) {
    if (p.exports[i].classIndex == 0 &&
        equalsNoCase(p.objectName(ObjectIndex(i + 1)), className)) {
      return ObjectIndex(i + 1);
    }
  }
  return importPath(std::string(definedIn) + "." + std::string(className), "Class", "Core");
}

NameRef KismetBuilder::nextIndexedName(std::string_view name)
{
  std::string base(name);
  std::replace(base.begin(), base.end(), ' ', '_');
  const Package &p = package_.package();
  int32_t highest = 0;
  for (const ExportEntry &e : p.exports) {
    if (equalsNoCase(p.names[size_t(e.name.index)].text, base)) {
      highest = std::max(highest, e.name.number);
    }
  }
  return package_.exactName(base, highest + 1);
}

ObjectIndex KismetBuilder::createExport(NameRef name, ObjectIndex classIndex, ObjectIndex outer,
                                        uint64_t objectFlags, std::vector<Property> props,
                                        uint32_t exportFlags)
{
  ExportEntry e;
  e.name = name;
  e.classIndex = classIndex;
  e.outer = outer;
  e.objectFlags = objectFlags;
  // An export under an export takes its flags, as LEC's AddExport sets them.
  e.exportFlags = outer > 0 ? package_.package().exports[size_t(outer) - 1].exportFlags
                            : exportFlags;
  return package_.addExport(e, std::move(props));
}

Result<std::vector<Property>> KismetBuilder::sequenceObjectDefaults(std::string_view classPath)
{
  std::string className = lastPart(classPath);
  UE3_TRY_ASSIGN(const StructDef *def, schemas_.byPath(classPath));
  std::vector<Property> out;
  if (className == "Sequence") {
    out.push_back(prop("SequenceObjects", arrayValue({})));
  }
  else if (def->isA("SequenceVariable")) {
    auto fixed = variableDefaults(className);
    if (!fixed) {
      return Error("no defaults are known for the sequence variable " + className);
    }
    out = std::move(*fixed);
  }
  else {
    // The first of each link array along the class chain's default objects.
    const char *kLinks[] = {"VariableLinks", "OutputLinks", "EventLinks", "InputLinks"};
    std::optional<Property> found[4];
    for (const StructDef *c = def; c;) {
      UE3_TRY_ASSIGN(const std::vector<Property> *defaults, schemas_.classDefaults(*c));
      for (int k = 0; k < 4; k++) {
        const Property *p = found[k] ? nullptr : values::find(*defaults, kLinks[k]);
        if (!p) {
          continue;
        }
        // Each link's ExpectedType is a class, ensured here by its name.
        const Package &script = *c->package;
        ObjectMap classes = [&](ObjectIndex ref) -> Result<ObjectIndex> {
          NameRef n = ref > 0 ? script.exports[size_t(ref) - 1].name
                              : script.imports[size_t(-int64_t(ref)) - 1].name;
          return ensureClass(script.names[size_t(n.index)].text,
                             rootPart(schemas_.fullPath(script, ref)));
        };
        UE3_TRY_ASSIGN(Value v, translate(script, p->value, classes));
        found[k] = prop(kLinks[k], std::move(v));
      }
      if (found[0] && found[1] && found[2] && found[3]) {
        break;
      }
      c = c->super;
      if (c && c->name == "SequenceCondition") {
        c = c->super;
      }
      if (!c || c->name == "SequenceFrame" || c->name == "SequenceObject" ||
          c->name == "SequenceReference" || c->name == "Sequence" ||
          c->name == "SequenceVariable") {
        break;
      }
    }
    for (int k = 0; k < 4; k++) {
      // Empty link arrays are dropped.
      if (found[k] && !found[k]->value.items.empty()) {
        out.push_back(std::move(*found[k]));
      }
    }
    if (className == "BioSeqAct_PMExecuteTransition" || className == "BioSeqAct_PMCheckState" ||
        className == "BioSeqAct_PMCheckConditional") {
      out.push_back(prop("m_nIndex", intValue(0)));
    }
  }
  auto version = kObjInstanceVersion.find(className);
  if (version == kObjInstanceVersion.end()) {
    return Error("no ObjInstanceVersion is known for " + className);
  }
  out.push_back(prop("ObjInstanceVersion", intValue(version->second)));
  return out;
}

Result<ObjectIndex> KismetBuilder::createSequenceObject(ObjectIndex sequence,
                                                       std::string_view classPath)
{
  std::string className = lastPart(classPath);
  NameRef name = nextIndexedName(className);
  UE3_TRY_ASSIGN(std::vector<Property> props, sequenceObjectDefaults(classPath));
  UE3_TRY_ASSIGN(ObjectIndex classIndex, ensureClass(className, rootPart(classPath)));
  // Added to the sequence: its outer, its ParentSequence, and one of SequenceObjects.
  props.push_back(prop("ParentSequence", objectValue(sequence)));
  ObjectIndex object = createExport(name, classIndex, sequence,
                                    ObjectFlags::LoadForAll | ObjectFlags::Transactional,
                                    std::move(props));
  UE3_TRY_ASSIGN(std::vector<Property> * seqProps, this->props(sequence));
  Property *objects = values::find(*seqProps, "SequenceObjects");
  if (!objects) {
    values::set(*seqProps, "SequenceObjects", arrayValue({}));
    objects = values::find(*seqProps, "SequenceObjects");
  }
  bool there = std::any_of(objects->value.items.begin(), objects->value.items.end(),
                           [&](const Value &v) { return v.i == object; });
  if (!there) {
    objects->value.items.push_back(objectValue(object));
  }
  return object;
}

Result<std::vector<ObjectIndex>> KismetBuilder::sequenceObjects(ObjectIndex sequence)
{
  UE3_TRY_ASSIGN(std::vector<Property> * p, props(sequence));
  std::vector<ObjectIndex> out;
  if (const Property *objects = values::find(*p, "SequenceObjects")) {
    for (const Value &v : objects->value.items) {
      if (v.i != 0) {
        out.push_back(v.i);
      }
    }
  }
  return out;
}

Result<size_t> KismetBuilder::linkIndex(ObjectIndex node, std::string_view links,
                                        std::string_view desc)
{
  UE3_TRY_ASSIGN(std::vector<Property> * p, props(node));
  const Property *list = values::find(*p, links);
  std::string label = package_.package().objectPath(node);
  if (!list) {
    return Error(label + " has no " + std::string(links));
  }
  for (size_t k = 0; k < list->value.items.size(); k++) {
    const Property *d = values::find(list->value.items[k].props, "LinkDesc");
    if (d && d->value.str.text == desc) {
      return k;
    }
  }
  return Error(label + " has no " + std::string(links) + " entry \"" + std::string(desc) +
               "\"");
}

Status KismetBuilder::addOutputLink(ObjectIndex from, std::string_view desc, ObjectIndex to,
                                    int32_t input)
{
  UE3_TRY_ASSIGN(size_t k, linkIndex(from, "OutputLinks", desc));
  UE3_TRY_ASSIGN(std::vector<Property> * p, props(from));
  Value &output = values::find(*p, "OutputLinks")->value.items[k];
  Property *links = values::find(output.props, "Links");
  if (!links) {
    return Error(package_.package().objectPath(from) + "'s output has no Links");
  }
  links->value.items.push_back(linkStruct(to, input));
  return Status();
}

Status KismetBuilder::addVariableLink(ObjectIndex from, std::string_view desc,
                                      ObjectIndex variable)
{
  UE3_TRY(linkIndex(from, "VariableLinks", desc));
  UE3_TRY_ASSIGN(std::vector<Property> * p, props(from));
  for (Value &link : values::find(*p, "VariableLinks")->value.items) {
    const Property *d = values::find(link.props, "LinkDesc");
    Property *vars = values::find(link.props, "LinkedVariables");
    if (d && vars && d->value.str.text == desc) {
      vars->value.items.push_back(objectValue(variable));
    }
  }
  return Status();
}

Result<std::vector<std::vector<OutputLink>>> KismetBuilder::outputLinks(ObjectIndex node)
{
  UE3_TRY_ASSIGN(std::vector<Property> * p, props(node));
  std::vector<std::vector<OutputLink>> out;
  const Property *outputs = values::find(*p, "OutputLinks");
  if (!outputs) {
    return out;
  }
  for (const Value &output : outputs->value.items) {
    std::vector<OutputLink> links;
    if (const Property *l = values::find(output.props, "Links")) {
      for (const Value &link : l->value.items) {
        const Property *op = values::find(link.props, "LinkedOp");
        const Property *input = values::find(link.props, "InputLinkIdx");
        links.push_back({op ? op->value.i : 0, input ? input->value.i : 0});
      }
    }
    out.push_back(std::move(links));
  }
  return out;
}

Status KismetBuilder::writeOutputLinks(ObjectIndex node,
                                       const std::vector<std::vector<OutputLink>> &links)
{
  UE3_TRY_ASSIGN(std::vector<Property> * p, props(node));
  Property *outputs = values::find(*p, "OutputLinks");
  if (!outputs || outputs->value.items.size() != links.size()) {
    return Status();
  }
  for (size_t k = 0; k < links.size(); k++) {
    Property *l = values::find(outputs->value.items[k].props, "Links");
    if (!l) {
      return Error(package_.package().objectPath(node) + "'s output has no Links");
    }
    l->value.items.clear();
    for (const OutputLink &link : links[k]) {
      if (link.op == 0) {
        return Error("an output link to no object");
      }
      l->value.items.push_back(linkStruct(link.op, link.input));
    }
  }
  return Status();
}

Result<Value> KismetBuilder::memberDefault(const PropDef &def, int depth)
{
  switch (def.kind) {
  case PropKind::Int:
  case PropKind::StringRef:
    return def.kind == PropKind::Int ? intValue(0) : stringRefValue(0);
  case PropKind::Float:
    return floatValue(0);
  case PropKind::Bool:
    return boolValue(false);
  case PropKind::Name:
    return nameValue(package_.nameRef("None"));
  case PropKind::Str:
    return strValue("");
  case PropKind::Object:
  case PropKind::Component:
  case PropKind::Interface:
  case PropKind::Class:
    return objectValue(0);
  case PropKind::Array:
    return arrayValue({});
  case PropKind::Struct: {
    if (!def.structDef || depth > 16) {
      return Error(def.name + "'s struct isn't known");
    }
    return defaultStruct(schemas_.fullPath(*def.structDef->package, def.structDef->index));
  }
  case PropKind::Byte:
    if (def.enumName.empty()) {
      Value v;
      v.kind = ValueKind::Byte;
      return v;
    }
    break;
  default:
    break;
  }
  return Error("no default is known for " + def.name + ", a " + propKindName(def.kind));
}

Result<Value> KismetBuilder::defaultStruct(std::string_view structPath)
{
  UE3_TRY_ASSIGN(const StructDef *def, schemas_.byPath(structPath));
  if (def->isClass) {
    return Error(std::string(structPath) + " is a class, not a struct");
  }
  std::vector<Property> members;
  for (const StructDef *s = def; s; s = s->super) {
    for (const auto &m : s->members) {
      if (m->transient()) {
        continue;
      }
      UE3_TRY_ASSIGN(Value v, memberDefault(*m, 0));
      members.push_back(prop(m->name, std::move(v)));
    }
  }
  // The struct's own defaults replace members it has.
  UE3_TRY_ASSIGN(const std::vector<Property> *defaults, schemas_.structDefaults(*def));
  const Package &script = *def->package;
  ObjectMap imports = [&](ObjectIndex ref) -> Result<ObjectIndex> {
    std::string cls = script.className(ref > 0 ? script.exports[size_t(ref) - 1].classIndex
                                               : 0);
    if (ref < 0) {
      cls = script.nameText(script.imports[size_t(-int64_t(ref)) - 1].className);
    }
    return importPath(schemas_.fullPath(script, ref), cls, "Core");
  };
  for (const Property &d : *defaults) {
    if (d.type == "None") {
      continue;
    }
    if (Property *m = values::find(members, d.name)) {
      UE3_TRY_ASSIGN(m->value, translate(script, d.value, imports));
    }
  }
  return structValue(def->name, std::move(members));
}

Result<ObjectIndex> KismetBuilder::addInterpGroup(ObjectIndex data, std::string_view groupName)
{
  // GroupColor is System.Drawing's Green, as LEC's MatineeHelper sets it.
  auto byte = [](int32_t b) {
    Value v;
    v.kind = ValueKind::Byte;
    v.i = b;
    return v;
  };
  std::vector<Property> props = {
      prop("InterpTracks", arrayValue({})),
      prop("GroupName", nameValue(package_.nameRef(groupName))),
      prop("GroupColor", structValue("Color", {prop("B", byte(0)), prop("G", byte(128)),
                                               prop("R", byte(0)), prop("A", byte(255))})),
  };
  NameRef name = nextIndexedName("InterpGroup");
  UE3_TRY_ASSIGN(ObjectIndex cls, ensureClass("InterpGroup", "Engine"));
  ObjectIndex group = createExport(name, cls, data,
                                   ObjectFlags::LoadForAll | ObjectFlags::Transactional,
                                   std::move(props));
  UE3_TRY_ASSIGN(std::vector<Property> * dp, this->props(data));
  Property *groups = values::find(*dp, "InterpGroups");
  if (!groups) {
    values::set(*dp, "InterpGroups", arrayValue({}));
    groups = values::find(*dp, "InterpGroups");
  }
  groups->value.items.push_back(objectValue(group));
  return group;
}

Result<ObjectIndex> KismetBuilder::addTrack(ObjectIndex group, std::string_view classPath)
{
  std::string className = lastPart(classPath);
  NameRef name = nextIndexedName(className);
  UE3_TRY_ASSIGN(ObjectIndex cls, ensureClass(className, rootPart(classPath)));
  ObjectIndex track = createExport(name, cls, group,
                                   ObjectFlags::LoadForAll | ObjectFlags::Transactional, {});
  UE3_TRY_ASSIGN(std::vector<Property> * gp, props(group));
  Property *tracks = values::find(*gp, "InterpTracks");
  if (!tracks) {
    values::set(*gp, "InterpTracks", arrayValue({}));
    tracks = values::find(*gp, "InterpTracks");
  }
  tracks->value.items.push_back(objectValue(track));
  return track;
}

Result<Value> KismetBuilder::translate(const Package &from, const Value &value,
                                       const ObjectMap &objects)
{
  Value v = value;
  if (v.kind == ValueKind::Name || v.kind == ValueKind::Enum || v.kind == ValueKind::Delegate) {
    if (v.name.index < 0 || size_t(v.name.index) >= from.names.size()) {
      return Error("a name outside its package's table");
    }
    v.name = package_.exactName(from.names[size_t(v.name.index)].text, v.name.number);
  }
  if ((v.kind == ValueKind::Object || v.kind == ValueKind::Delegate) && v.i != 0) {
    if (!objects) {
      return Error("an object reference (" + from.objectPath(v.i) + ") that can't be moved");
    }
    UE3_TRY_ASSIGN(v.i, objects(v.i));
  }
  for (Value &item : v.items) {
    UE3_TRY_ASSIGN(item, translate(from, item, objects));
  }
  UE3_TRY_ASSIGN(v.props, translate(from, v.props, objects));
  return v;
}

Result<std::vector<Property>> KismetBuilder::translate(const Package &from,
                                                       const std::vector<Property> &props,
                                                       const ObjectMap &objects)
{
  std::vector<Property> out;
  for (const Property &p : props) {
    Property q = p;
    UE3_TRY_ASSIGN(q.value, translate(from, p.value, objects));
    out.push_back(std::move(q));
  }
  return out;
}

} // namespace melevel::kismet
