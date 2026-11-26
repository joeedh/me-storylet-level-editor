#include "ue3/schema.h"

#include "ue3/file.h"
#include "ue3/properties.h"

#include <cctype>

namespace ue3 {

namespace {

struct KindName {
  const char *name;
  PropKind kind;
};

constexpr KindName kKinds[] = {
    {"IntProperty", PropKind::Int},
    {"FloatProperty", PropKind::Float},
    {"BoolProperty", PropKind::Bool},
    {"ByteProperty", PropKind::Byte},
    {"NameProperty", PropKind::Name},
    {"StrProperty", PropKind::Str},
    {"StringRefProperty", PropKind::StringRef},
    {"ObjectProperty", PropKind::Object},
    {"ComponentProperty", PropKind::Component},
    {"InterfaceProperty", PropKind::Interface},
    {"ClassProperty", PropKind::Class},
    {"DelegateProperty", PropKind::Delegate},
    {"ArrayProperty", PropKind::Array},
    {"StructProperty", PropKind::Struct},
    {"MapProperty", PropKind::Map},
    {"BioMask4Property", PropKind::BioMask4},
};

std::string lower(std::string_view s)
{
  std::string out(s);
  for (char &c : out) {
    c = char(std::tolower(static_cast<unsigned char>(c)));
  }
  return out;
}

bool equalsNoCase(std::string_view a, std::string_view b)
{
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); i++) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

/** A field's UField header, and where the data after it starts. */
struct FieldHeader {
  ObjectIndex super = 0;
  ObjectIndex next = 0;
  size_t body = 0;
};

Result<FieldHeader> fieldHeader(const Package &p, ObjectIndex index)
{
  size_t i = size_t(index) - 1;
  auto data = p.exportData(i);
  size_t pos = 4;
  if (p.exports[i].classIndex != 0) {
    UE3_TRY_ASSIGN(pos, skipTaggedList(p, data, 4));
  }
  ByteReader r(data, pos);
  FieldHeader h;
  h.super = r.i32();
  h.next = r.i32();
  h.body = r.pos();
  if (r.failed()) {
    return Error(r.status().error());
  }
  return h;
}

// Classes defined in native code only: no package has an export for them. Each is given
// Core.Object as its parent; the real chains (ArrayProperty is a Property is a Field) never
// matter for reading properties. StaticMesh and FracturedStaticMesh do have properties,
// but scalar ones, which their tags describe, except one array (see intrinsic()).
constexpr const char *kIntrinsic[] = {
    "Core.Package",          "Core.Field",           "Core.Struct",
    "Core.ScriptStruct",     "Core.State",           "Core.Class",
    "Core.Function",         "Core.Enum",            "Core.Const",
    "Core.Property",         "Core.IntProperty",     "Core.FloatProperty",
    "Core.BoolProperty",     "Core.ByteProperty",    "Core.NameProperty",
    "Core.StrProperty",      "Core.StringRefProperty", "Core.ObjectProperty",
    "Core.ComponentProperty", "Core.InterfaceProperty", "Core.ClassProperty",
    "Core.DelegateProperty", "Core.ArrayProperty",   "Core.StructProperty",
    "Core.MapProperty",      "Core.BioMask4Property", "Core.ObjectRedirector",
    "Engine.LevelBase",      "Engine.Level",         "Engine.PendingLevel",
    "Engine.Model",          "Engine.World",         "Engine.Polys",
    "Engine.GuidCache",      "Engine.ShaderCache",   "Engine.StaticMesh",
    "Engine.FracturedStaticMesh",
};

std::string exportLabel(const Package &p, ObjectIndex index)
{
  return "export " + std::to_string(index) + " (" + p.objectPath(index) + ")";
}

} // namespace

const char *propKindName(PropKind kind)
{
  for (const KindName &k : kKinds) {
    if (k.kind == kind) {
      return k.name;
    }
  }
  return "?";
}

bool propKindOf(std::string_view className, PropKind &kind)
{
  for (const KindName &k : kKinds) {
    if (className == k.name) {
      kind = k.kind;
      return true;
    }
  }
  return false;
}

const PropDef *StructDef::find(std::string_view member) const
{
  for (const StructDef *s = this; s; s = s->super) {
    for (const auto &m : s->members) {
      if (equalsNoCase(m->name, member)) {
        return m.get();
      }
    }
  }
  return nullptr;
}

bool StructDef::isA(std::string_view className) const
{
  for (const StructDef *s = this; s; s = s->super) {
    if (equalsNoCase(s->name, className)) {
      return true;
    }
  }
  return false;
}

Result<size_t> skipTaggedList(const Package &package, std::span<const uint8_t> data, size_t pos)
{
  ByteReader r(data, pos);
  auto nameOf = [&](int32_t index) -> const std::string * {
    if (index < 0 || size_t(index) >= package.names.size()) {
      return nullptr;
    }
    return &package.names[size_t(index)].text;
  };
  for (;;) {
    size_t at = r.pos();
    int32_t nameIndex = r.i32();
    r.i32();
    if (r.failed()) {
      return Error(r.status().error()).within("the tagged list");
    }
    const std::string *name = nameOf(nameIndex);
    if (!name) {
      return Error("a tag at " + std::to_string(at) + " names index " +
                   std::to_string(nameIndex) + ", outside the name table");
    }
    if (*name == "None") {
      return r.pos();
    }
    const std::string *type = nameOf(r.i32());
    r.i32();
    int32_t size = r.i32();
    r.i32();
    if (r.failed() || !type || size < 0) {
      return Error("a bad tag at " + std::to_string(at));
    }
    size_t skip = size_t(size);
    if (*type == "StructProperty" || *type == "ByteProperty") {
      skip += 8;
    }
    else if (*type == "BoolProperty") {
      skip += 1;
    }
    r.bytes(skip);
    if (r.failed()) {
      return Error(r.status().error()).within("the tag at " + std::to_string(at));
    }
  }
}

Schemas::Schemas(std::filesystem::path gameDir, const Oodle *oodle)
    : gameDir_(std::move(gameDir)), oodle_(oodle)
{
}

Schemas::~Schemas() = default;

Result<const Package *> Schemas::scriptPackage(const std::string &name)
{
  std::string key = lower(name);
  if (auto it = packages_.find(key); it != packages_.end()) {
    return static_cast<const Package *>(it->second.get());
  }
  if (auto it = missing_.find(key); it != missing_.end()) {
    return Error(it->second);
  }
  std::filesystem::path path = gameDir_ / "BioGame" / "CookedPCConsole" / (name + ".pcc");
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    std::string why = "no script package " + pathText(path);
    missing_[key] = why;
    return Error(why);
  }
  auto bytes = readFile(path);
  if (!bytes.ok()) {
    return std::move(bytes).takeError();
  }
  auto package = Package::read(std::move(bytes).value(), oodle_);
  if (!package.ok()) {
    return std::move(package).takeError().within(pathText(path));
  }
  auto owned = std::make_unique<Package>(std::move(package).value());
  const Package *p = owned.get();
  packages_[key] = std::move(owned);
  packageNames_[p] = name;
  return p;
}

Result<const StructDef *> Schemas::byPath(std::string_view path)
{
  std::string full(path);
  size_t dot = full.find('.');
  if (dot == std::string::npos) {
    return Error("a path with no package: " + full);
  }
  UE3_TRY_ASSIGN(const Package *sp, scriptPackage(full.substr(0, dot)));
  if (ObjectIndex found = exportByPath(*sp, lower(full.substr(dot + 1)))) {
    return build(*sp, found);
  }
  for (const char *name : kIntrinsic) {
    if (equalsNoCase(full, name)) {
      return intrinsic(full);
    }
  }
  return Error("can't find " + full);
}

Result<const std::vector<Property> *> Schemas::structDefaults(const StructDef &def)
{
  if (auto it = defaults_.find(&def); it != defaults_.end()) {
    return &it->second;
  }
  if (def.isClass || !def.package) {
    return Error(def.path + " isn't a struct with defaults");
  }
  auto data = def.package->exportData(size_t(def.index) - 1);
  UE3_TRY_ASSIGN(std::vector<Property> props,
                 readTaggedList(*def.package, data, def.defaultsAt, def, true));
  return &(defaults_[&def] = std::move(props));
}

Result<const std::vector<Property> *> Schemas::classDefaults(const StructDef &def)
{
  if (auto it = defaults_.find(&def); it != defaults_.end()) {
    return &it->second;
  }
  if (!def.isClass || !def.package) {
    return Error(def.path + " has no class default object");
  }
  const Package &p = *def.package;
  std::string name = "Default__" + def.name;
  for (size_t i = 0; i < p.exports.size(); i++) {
    const ExportEntry &e = p.exports[i];
    if (e.classIndex == def.index && equalsNoCase(p.nameText(e.name), name)) {
      UE3_TRY_ASSIGN(ExportProperties read, readExportProperties(p, i, *this));
      return &(defaults_[&def] = std::move(read.props));
    }
  }
  return Error(def.path + " has no " + name);
}

std::string Schemas::fullPath(const Package &package, ObjectIndex index) const
{
  if (index > 0) {
    auto it = packageNames_.find(&package);
    std::string root = it == packageNames_.end() ? "?" : it->second;
    return root + "." + package.objectPath(index);
  }
  return package.objectPath(index);
}

ObjectIndex Schemas::exportByPath(const Package &package, const std::string &lowerPath)
{
  auto [it, fresh] = paths_.try_emplace(&package);
  auto &index = it->second;
  if (fresh) {
    for (size_t i = 0; i < package.exports.size(); i++) {
      index.emplace(lower(package.objectPath(ObjectIndex(i + 1))), ObjectIndex(i + 1));
    }
  }
  auto found = index.find(lowerPath);
  return found == index.end() ? 0 : found->second;
}

Result<const StructDef *> Schemas::structAt(const Package &package, ObjectIndex index)
{
  if (index > 0) {
    return build(package, index);
  }
  if (index == 0) {
    return Error("no class or struct (index 0)");
  }
  // An import: "Engine.Actor" is export "Actor" of Engine.pcc. A class cooked into a level
  // keeps its original package as an export, so the full path is tried too.
  std::string path = package.objectPath(index);
  std::string root = path.substr(0, path.find('.'));
  std::string rest = path.size() > root.size() ? path.substr(root.size() + 1) : "";
  auto script = scriptPackage(root);
  if (script.ok()) {
    const Package *sp = script.value();
    if (ObjectIndex found = exportByPath(*sp, lower(rest))) {
      return build(*sp, found);
    }
    if (ObjectIndex found = exportByPath(*sp, lower(path))) {
      return build(*sp, found);
    }
  }
  if (ObjectIndex found = exportByPath(package, lower(path))) {
    return build(package, found);
  }
  for (const char *name : kIntrinsic) {
    if (equalsNoCase(path, name)) {
      return intrinsic(path);
    }
  }
  return Error("can't find " + path + (script.ok() ? " in " + root + ".pcc"
                                                   : ": " + script.error().message()));
}

Result<const StructDef *> Schemas::intrinsic(const std::string &path)
{
  std::string key = lower(path);
  if (auto it = intrinsics_.find(key); it != intrinsics_.end()) {
    return static_cast<const StructDef *>(it->second.get());
  }
  auto core = scriptPackage("Core");
  if (!core.ok()) {
    return std::move(core).takeError();
  }
  ObjectIndex object = exportByPath(*core.value(), "object");
  if (object == 0) {
    return Error("Core.pcc has no class Object");
  }
  auto super = build(*core.value(), object);
  if (!super.ok()) {
    return std::move(super).takeError();
  }
  auto def = std::make_unique<StructDef>();
  def->name = path.substr(path.rfind('.') + 1);
  def->path = path;
  def->isClass = true;
  def->nativeOnly = true;
  def->super = super.value();
  if (key == "engine.fracturedstaticmesh") {
    auto inner = std::make_unique<PropDef>();
    inner->name = "FragmentDestroyEffects";
    inner->kind = PropKind::Object;
    auto effects = std::make_unique<PropDef>();
    effects->name = "FragmentDestroyEffects";
    effects->kind = PropKind::Array;
    effects->inner = std::move(inner);
    def->members.push_back(std::move(effects));
  }
  const StructDef *out = def.get();
  intrinsics_[key] = std::move(def);
  return out;
}

Result<const StructDef *> Schemas::classOfExport(const Package &package, size_t i)
{
  ObjectIndex classIndex = package.exports[i].classIndex;
  if (classIndex == 0) {
    return Error("export " + std::to_string(i + 1) + " is a class");
  }
  auto def = structAt(package, classIndex);
  if (!def.ok()) {
    return std::move(def).takeError().within("the class " + package.objectPath(classIndex));
  }
  return def;
}

Result<const StructDef *> Schemas::build(const Package &package, ObjectIndex index)
{
  auto key = std::make_pair(&package, index);
  if (auto it = defs_.find(key); it != defs_.end()) {
    return static_cast<const StructDef *>(it->second.get());
  }
  std::string label = exportLabel(package, index);
  if (building_.count(key)) {
    return Error("it contains itself").within(label);
  }
  const ExportEntry &e = package.exports[size_t(index) - 1];
  auto def = std::make_unique<StructDef>();
  def->name = package.objectName(index);
  def->path = package.objectPath(index);
  def->isClass = e.classIndex == 0;
  def->package = &package;
  def->index = index;
  if (!def->isClass && package.className(e.classIndex) != "ScriptStruct") {
    return Error("it is a " + package.className(e.classIndex) + ", not a class or struct")
        .within(label);
  }

  building_[key] = true;
  struct Done {
    std::map<std::pair<const Package *, ObjectIndex>, bool> &m;
    std::pair<const Package *, ObjectIndex> k;
    ~Done() { m.erase(k); }
  } done{building_, key};

  auto header = fieldHeader(package, index);
  if (!header.ok()) {
    return std::move(header).takeError().within(label);
  }
  ByteReader r(package.exportData(size_t(index) - 1), header.value().body);
  ObjectIndex children = r.i32();
  r.i32(); // bytecode size
  int32_t storage = r.i32();
  r.bytes(size_t(storage < 0 ? 0 : storage));
  if (!def->isClass) {
    def->structFlags = r.u32();
    def->defaultsAt = r.pos();
  }
  if (r.failed() || storage < 0) {
    return Error(r.failed() ? r.status().error().message() : "a negative script size")
        .within(label);
  }
  if (e.superIndex != 0) {
    auto super = structAt(package, e.superIndex);
    if (!super.ok()) {
      return std::move(super).takeError().within("the parent of " + label);
    }
    def->super = super.value();
  }

  // The member chain: Children, then each field's Next. Only properties are members.
  size_t steps = 0;
  for (ObjectIndex m = children; m != 0; steps++) {
    if (m < 0 || size_t(m) > package.exports.size() || steps > package.exports.size()) {
      return Error("its member chain leaves the package or loops").within(label);
    }
    PropKind kind;
    if (propKindOf(package.className(package.exports[size_t(m) - 1].classIndex), kind)) {
      auto prop = buildProp(package, m);
      if (!prop.ok()) {
        return std::move(prop).takeError().within(label);
      }
      def->members.push_back(std::move(prop).value());
    }
    auto h = fieldHeader(package, m);
    if (!h.ok()) {
      return std::move(h).takeError().within(exportLabel(package, m));
    }
    m = h.value().next;
  }

  const StructDef *out = def.get();
  defs_[key] = std::move(def);
  return out;
}

Result<std::unique_ptr<PropDef>> Schemas::buildProp(const Package &package, ObjectIndex index)
{
  std::string label = exportLabel(package, index);
  if (index <= 0 || size_t(index) > package.exports.size()) {
    return Error("a property that isn't an export of its package (" + std::to_string(index) +
                 ")");
  }
  auto prop = std::make_unique<PropDef>();
  prop->name = package.objectName(index);
  if (!propKindOf(package.className(package.exports[size_t(index) - 1].classIndex),
                  prop->kind)) {
    return Error("it isn't a property").within(label);
  }
  auto header = fieldHeader(package, index);
  if (!header.ok()) {
    return std::move(header).takeError().within(label);
  }
  ByteReader r(package.exportData(size_t(index) - 1), header.value().body);
  prop->arrayDim = r.i32();
  prop->flags = r.u64();
  r.bytes(8); // category
  r.i32();    // the enum that sizes a static array
  if (prop->flags & PropFlags::Net) {
    r.u16();
  }
  // Only these kinds carry a reference: an enum, a class, an element, a struct...
  bool hasRef = prop->kind == PropKind::Byte || prop->kind == PropKind::BioMask4 ||
                prop->kind == PropKind::Array || prop->kind == PropKind::Struct;
  ObjectIndex ref = hasRef ? r.i32() : 0;
  if (r.failed()) {
    return Error(r.status().error()).within(label);
  }
  switch (prop->kind) {
  case PropKind::Byte:
  case PropKind::BioMask4:
    if (ref != 0) {
      prop->enumName = package.objectName(ref);
    }
    break;
  case PropKind::Array: {
    auto inner = buildProp(package, ref);
    if (!inner.ok()) {
      return std::move(inner).takeError().within("the element of " + label);
    }
    prop->inner = std::move(inner).value();
    break;
  }
  case PropKind::Struct: {
    auto s = structAt(package, ref);
    if (s.ok()) {
      prop->structDef = s.value();
    }
    else {
      prop->unresolved = s.error().message();
    }
    break;
  }
  default:
    break;
  }
  return prop;
}

} // namespace ue3
