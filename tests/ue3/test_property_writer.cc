// The property writer against a hand-made schema and name table, with no game files.

#include "ue3/compare.h"
#include "ue3/package.h"
#include "ue3/properties.h"
#include "ue3/property_writer.h"
#include "ue3/schema.h"
#include "ue3/writer.h"

#include "hand_made_package.h"
#include "test_util.h"

#include <memory>
#include <string>
#include <vector>

test_init;

using namespace ue3;
using test_package::wide;

namespace {

enum Names : int32_t {
  None,
  IntProperty,
  BoolProperty,
  ByteProperty,
  ObjectProperty,
  StructProperty,
  ArrayProperty,
  Count,
  bOn,
  Mode,
  EMode,
  Kind,
  Where,
  Vec,
  Items,
  Slots,
  BaseValue,
  X,
  Y,
  EMode_Two,
  Thing,
  Nope,
  FloatProperty,
  Zed,
};

Package namedPackage()
{
  Package p;
  for (const char *n : {"None", "IntProperty", "BoolProperty", "ByteProperty",
                        "ObjectProperty", "StructProperty", "ArrayProperty", "Count", "bOn",
                        "Mode", "EMode", "Kind", "Where", "Vec", "Items", "Slots",
                        "BaseValue", "X", "Y", "EMode_Two", "Thing", "Nope", "FloatProperty",
                        "Zed"}) {
    p.names.push_back(wide(n));
  }
  return p;
}

std::unique_ptr<PropDef> member(const char *name, PropKind kind)
{
  auto d = std::make_unique<PropDef>();
  d->name = name;
  d->kind = kind;
  return d;
}

/** Base { int BaseValue }, Vec (binary) { float X, Y }, and Thing extends Base. */
struct Schema {
  StructDef base, vec, thing, native;

  Schema()
  {
    base.name = "Base";
    base.path = "Test.Base";
    base.isClass = true;
    base.members.push_back(member("BaseValue", PropKind::Int));

    vec.name = "Vec";
    vec.path = "Test.Thing.Vec";
    vec.structFlags = StructFlags::Immutable;
    vec.members.push_back(member("X", PropKind::Float));
    vec.members.push_back(member("Y", PropKind::Float));

    thing.name = "Thing";
    thing.path = "Test.Thing";
    thing.isClass = true;
    thing.super = &base;
    thing.members.push_back(member("Count", PropKind::Int));
    thing.members.push_back(member("bOn", PropKind::Bool));
    auto mode = member("Mode", PropKind::Byte);
    mode->enumName = "EMode";
    thing.members.push_back(std::move(mode));
    thing.members.push_back(member("Kind", PropKind::Class));
    auto where = member("Where", PropKind::Struct);
    where->structDef = &vec;
    thing.members.push_back(std::move(where));
    auto items = member("Items", PropKind::Array);
    items->inner = member("Items", PropKind::Int);
    thing.members.push_back(std::move(items));
    auto slots = member("Slots", PropKind::Int);
    slots->arrayDim = 3;
    thing.members.push_back(std::move(slots));
    // Not in the name table.
    thing.members.push_back(member("Ghost", PropKind::Int));

    native.name = "Native";
    native.path = "Test.Native";
    native.isClass = true;
    native.nativeOnly = true;
  }
};

Value intValue(int32_t i)
{
  Value v;
  v.kind = ValueKind::Int;
  v.i = i;
  return v;
}

Value floatValue(float f)
{
  Value v;
  v.kind = ValueKind::Float;
  v.f = f;
  return v;
}

Property prop(const char *name, Value v, int32_t arrayIndex = 0)
{
  Property p;
  p.name = name;
  p.arrayIndex = arrayIndex;
  p.value = std::move(v);
  return p;
}

Value vecValue(float x, float y)
{
  Value v;
  v.kind = ValueKind::Struct;
  v.structName = "Vec";
  v.immutable = true;
  v.props.push_back(prop("X", floatValue(x)));
  v.props.push_back(prop("Y", floatValue(y)));
  return v;
}

/** Every kind of value Thing has, given out of order, with a None to skip. */
std::vector<Property> thingProps()
{
  std::vector<Property> props;
  props.push_back(prop("BaseValue", intValue(7)));
  props.push_back(prop("Slots", intValue(30), 2));
  props.push_back(prop("slots", intValue(10), 0));
  Value items;
  items.kind = ValueKind::Array;
  items.items = {intValue(1), intValue(2)};
  props.push_back(prop("Items", items));
  props.push_back(prop("Where", vecValue(1.5f, -2.0f)));
  Value kind;
  kind.kind = ValueKind::Object;
  kind.i = -3;
  props.push_back(prop("Kind", kind));
  Value mode;
  mode.kind = ValueKind::Enum;
  mode.name = {EMode_Two, 0};
  props.push_back(prop("Mode", mode));
  Value on;
  on.kind = ValueKind::Bool;
  on.i = 1;
  props.push_back(prop("bOn", on));
  props.push_back(prop("Count", intValue(5)));
  Property none;
  none.name = "None";
  none.type = "None";
  props.push_back(none);
  return props;
}

void name(ByteWriter &w, int32_t index, int32_t number = 0)
{
  w.i32(index);
  w.i32(number);
}

void tagHead(ByteWriter &w, int32_t prop, int32_t type, int32_t size, int32_t index = 0)
{
  name(w, prop);
  name(w, type);
  w.i32(size);
  w.i32(index);
}

void floatBits(ByteWriter &w, float f)
{
  uint32_t bits;
  std::memcpy(&bits, &f, 4);
  w.u32(bits);
}

/** Thing's list as the engine orders it: Thing's own members, then Base's. */
std::vector<uint8_t> expectedThing()
{
  ByteWriter w;
  tagHead(w, Count, IntProperty, 4), w.i32(5);
  tagHead(w, bOn, BoolProperty, 0), w.u8(1);
  tagHead(w, Mode, ByteProperty, 8), name(w, EMode), name(w, EMode_Two);
  // A ClassProperty's tag says ObjectProperty.
  tagHead(w, Kind, ObjectProperty, 4), w.i32(-3);
  tagHead(w, Where, StructProperty, 8), name(w, Vec), floatBits(w, 1.5f), floatBits(w, -2);
  tagHead(w, Items, ArrayProperty, 12), w.i32(2), w.i32(1), w.i32(2);
  tagHead(w, Slots, IntProperty, 4, 0), w.i32(10);
  tagHead(w, Slots, IntProperty, 4, 2), w.i32(30);
  tagHead(w, BaseValue, IntProperty, 4), w.i32(7);
  name(w, None);
  return std::move(w).take();
}

bool fails(NameIndex &names, const StructDef &owner, std::vector<Property> props)
{
  return !writeTaggedList(names, owner, props, false).ok();
}

void testNameIndex(NameIndex &names)
{
  auto is = [&](const char *text, int32_t index, int32_t number) {
    auto n = names.find(text);
    return n && n->index == index && n->number == number;
  };
  test_assert(is("Count", Count, 0));
  test_assert(is("COUNT", Count, 0));
  test_assert(is("Thing_3", Thing, 4));
  test_assert(is("Thing_0", Thing, 1));
  test_assert(is("EMode_Two", EMode_Two, 0));
  test_assert(!names.find("Thing_03"));
  test_assert(!names.find("Nothing"));
}

void testWrite(NameIndex &names, const Schema &s)
{
  auto out = writeTaggedList(names, s.thing, thingProps(), false);
  test_assert(out.ok());
  test_assert(out.ok() && out.value() == expectedThing());

  // A byte with no enum value is a plain byte, with None for its enum.
  Value b;
  b.kind = ValueKind::Byte;
  b.i = 3;
  auto plain = writeTaggedList(names, s.thing, {prop("Mode", b)}, false);
  ByteWriter w;
  tagHead(w, Mode, ByteProperty, 1), name(w, None), w.u8(3);
  name(w, None);
  test_assert(plain.ok() && plain.value() == std::move(w).take());

  // An empty list is its None.
  auto empty = writeTaggedList(names, s.thing, {}, false);
  test_assert(empty.ok() && empty.value().size() == 8);
}

void testRefusals(NameIndex &names, const Schema &s)
{
  // A property the class lacks, even with a tag type to write it from.
  Property nope = prop("Nope", intValue(1));
  nope.type = "IntProperty";
  test_assert(fails(names, s.thing, {nope}));
  // The same property twice, and outside its static array.
  test_assert(fails(names, s.thing, {prop("Count", intValue(1)), prop("count", intValue(2))}));
  test_assert(fails(names, s.thing, {prop("Slots", intValue(1), 3)}));
  test_assert(fails(names, s.thing, {prop("Count", intValue(1), 1)}));
  // A value of the wrong kind, at the top and inside a struct.
  test_assert(fails(names, s.thing, {prop("Count", floatValue(1))}));
  Value badVec = vecValue(1, 2);
  badVec.props[1].value = intValue(2);
  test_assert(fails(names, s.thing, {prop("Where", badVec)}));
  // A binary struct missing a member, or with one it doesn't have.
  Value shortVec = vecValue(1, 2);
  shortVec.props.pop_back();
  test_assert(fails(names, s.thing, {prop("Where", shortVec)}));
  Value longVec = vecValue(1, 2);
  longVec.props.push_back(prop("Z", floatValue(3)));
  test_assert(fails(names, s.thing, {prop("Where", longVec)}));
  // A name the table lacks.
  test_assert(fails(names, s.thing, {prop("Ghost", intValue(1))}));
}

void testNativeOnly(NameIndex &names, const Schema &s)
{
  // A native-only class's properties are written as their tags say, in the given order.
  Property zed = prop("Zed", floatValue(0.5f));
  zed.type = "FloatProperty";
  Property nope = prop("Nope", intValue(9));
  nope.type = "IntProperty";
  auto out = writeTaggedList(names, s.native, {zed, nope}, false);
  ByteWriter w;
  tagHead(w, Zed, FloatProperty, 4), floatBits(w, 0.5f);
  tagHead(w, Nope, IntProperty, 4), w.i32(9);
  name(w, None);
  test_assert(out.ok() && out.value() == std::move(w).take());
  // But not a struct, which needs a schema.
  Property where = prop("Where", vecValue(1, 2));
  where.type = "StructProperty";
  test_assert(fails(names, s.native, {where}));
}

void testSameValues()
{
  std::vector<Property> a = thingProps();
  std::vector<Property> b(a.rbegin(), a.rend());
  test_assert(sameValues(a, b));
  std::string where;
  for (Property &prop : b) {
    if (prop.name == "BaseValue") {
      prop.value.i = 8;
    }
  }
  test_assert(!sameValues(a, b, &where));
  test_assert(where == "BaseValue: 7, not 8");
  // A binary struct's members are compared in order.
  std::vector<Property> c = thingProps(), d = thingProps();
  std::swap(d[4].value.props[0], d[4].value.props[1]);
  test_assert(!sameValues(c, d, &where));
  test_assert(where.rfind("Where", 0) == 0);
}

} // namespace

int main()
{
  Package p = namedPackage();
  NameIndex names(p);
  Schema s;
  testNameIndex(names);
  testWrite(names, s);
  testRefusals(names, s);
  testNativeOnly(names, s);
  testSameValues();
  return test_end();
}
