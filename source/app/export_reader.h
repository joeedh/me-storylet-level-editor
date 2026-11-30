#pragma once

#include "ue3/package.h"
#include "ue3/properties.h"
#include "ue3/result.h"
#include "ue3/schema.h"

#include <array>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/**
 * Reading a package's exports as needed, for the passes that look a level over before
 * writing to it (the voices' actors, their cameras). Each export's properties are read
 * once, from the package as it is; nothing is written.
 */
namespace melevel::app {

/** `text` in lower case, ASCII only, for comparing tags and names. */
std::string lowerAscii(std::string_view text);

class ExportReader {
public:
  ExportReader(const ue3::Package &p, ue3::Schemas &schemas) : p_(p), schemas_(schemas) {}

  const ue3::Package &package() const { return p_; }

  ue3::Result<const std::vector<ue3::Property> *> props(ue3::ObjectIndex i);

  /** An export's binary, the bytes after its tagged list. */
  ue3::Result<std::span<const uint8_t>> binary(ue3::ObjectIndex i);

  /** An export's class name, or "" for anything but an export. */
  std::string className(ue3::ObjectIndex i) const;

  /** The `PersistentLevel` Level export. */
  ue3::Result<ue3::ObjectIndex> persistentLevel() const;

  /** The `PersistentLevel`'s `Actors`. */
  ue3::Result<std::vector<ue3::ObjectIndex>> actors();

  /** An actor's tag, lower case, if it has one. */
  std::optional<std::string> tag(ue3::ObjectIndex i);

  std::optional<std::array<float, 3>> location(ue3::ObjectIndex i);

  /** The start of the conversation named `startLike` in the sequence named `sequence`, or 0
   *  if there isn't exactly one sequence and one such start. */
  ue3::ObjectIndex startOf(std::string_view sequence, std::string_view startLike);

  /** The variables on the sequence object's variable link `desc`. */
  std::vector<ue3::ObjectIndex> linked(ue3::ObjectIndex op, std::string_view desc);

  /** The sequence objects that `op`'s output links lead to. */
  std::vector<ue3::ObjectIndex> outputs(ue3::ObjectIndex op);

  /** A property of export `i`, or null if it isn't there or can't be read. */
  const ue3::Property *find(ue3::ObjectIndex i, std::string_view name);

private:
  const ue3::Package &p_;
  ue3::Schemas &schemas_;
  std::map<ue3::ObjectIndex, ue3::ExportProperties> read_;
};

} // namespace melevel::app
