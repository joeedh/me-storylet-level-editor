#pragma once

#include "ue3/package.h"
#include "ue3/schema.h"

#include "coredcc/base/json_writer.h"

namespace melevel::cli {

/**
 * Export `i`'s properties as fields of the object `w` is in: propsStart, preProps,
 * netIndex, properties, propsEnd and binarySize, or propertiesError.
 */
void writeExportProperties(coredcc::JsonWriter &w, const ue3::Package &p, size_t i,
                           ue3::Schemas &schemas);

} // namespace melevel::cli
