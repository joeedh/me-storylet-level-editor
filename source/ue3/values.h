#pragma once

#include "ue3/package.h"
#include "ue3/properties.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

/**
 * Making and finding property values by hand, for builders. Only a property's name, index
 * and value matter to the writer, which takes the rest from the schema.
 */
namespace ue3::values {

Value intValue(int32_t v);
Value floatValue(float v);
Value boolValue(bool v);
/** A string, recorded as UTF-16 unless `utf16` is false. "" is recorded as length 0. */
Value strValue(std::string text, bool utf16 = true);
Value stringRefValue(int32_t v);
Value nameValue(NameRef v);
/** A byte property's enum value, as a name. */
Value enumValue(NameRef v);
Value objectValue(ObjectIndex v);
Value structValue(std::string structName, std::vector<Property> members);
Value arrayValue(std::vector<Value> items);

Property prop(std::string name, Value v, int32_t arrayIndex = 0);

/** The property called `name` (any case, static-array index 0), or null. */
Property *find(std::vector<Property> &props, std::string_view name);
const Property *find(const std::vector<Property> &props, std::string_view name);

/** Sets `name` to `v`, replacing it if it is there and appending it if not. */
void set(std::vector<Property> &props, std::string name, Value v);

} // namespace ue3::values
