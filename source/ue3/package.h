#pragma once

#include "ue3/reader.h"
#include "ue3/result.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

/**
 * Reading Mass Effect Legendary Edition packages (.pcc). LE3 only, so far: file version
 * 685, licensee version 205.
 *
 * A package is a header, then the name, import, export and dependency tables, then each
 * export's data. A compressed package stores everything after the header as Oodle chunks;
 * table offsets and export data offsets are positions in the uncompressed stream, which
 * `Package::image` holds. For an uncompressed package the image is the file itself.
 */
namespace ue3 {

class Oodle;
struct StoredOffsets;

constexpr uint32_t kPackageTag = 0x9E2A83C1;
constexpr uint16_t kLe3FileVersion = 685;
constexpr uint16_t kLe3LicenseeVersion = 205;

namespace PackageFlags {
constexpr uint32_t Cooked = 0x00000008;
constexpr uint32_t Compressed = 0x02000000;
} // namespace PackageFlags

/** Compression types in the header. */
namespace CompressionType {
constexpr uint32_t None = 0;
constexpr uint32_t Oodle = 0x400;
} // namespace CompressionType

struct Generation {
  int32_t exportCount = 0;
  int32_t nameCount = 0;
  int32_t netObjectCount = 0;
};

/** One block of a compressed chunk: its compressed and uncompressed sizes. */
struct ChunkBlock {
  int32_t compressedSize = 0;
  int32_t uncompressedSize = 0;
};

/** A compressed chunk: its entry in the header's table, and its own header. */
struct Chunk {
  int32_t uncompressedOffset = 0;
  int32_t uncompressedSize = 0;
  int32_t compressedOffset = 0;
  int32_t compressedSize = 0;
  uint32_t magic = 0;
  int32_t blockSize = 0;
  int32_t headerCompressedSize = 0;
  int32_t headerUncompressedSize = 0;
  std::vector<ChunkBlock> blocks;
};

/** The header, every field in file order. */
struct Header {
  uint32_t tag = 0;
  uint16_t fileVersion = 0;
  uint16_t licenseeVersion = 0;
  int32_t headerSize = 0;
  FString folderName;
  uint32_t packageFlags = 0;
  /** Only in cooked packages. */
  std::optional<int32_t> packageTypeId;
  int32_t nameCount = 0;
  int32_t nameOffset = 0;
  int32_t exportCount = 0;
  int32_t exportOffset = 0;
  int32_t importCount = 0;
  int32_t importOffset = 0;
  int32_t dependencyTableOffset = 0;
  int32_t importExportGuidsOffset = 0;
  int32_t importGuidCount = 0;
  int32_t exportGuidCount = 0;
  int32_t thumbnailTableOffset = 0;
  std::array<uint8_t, 16> guid{};
  std::vector<Generation> generations;
  int32_t engineVersion = 0;
  int32_t cookerVersion = 0;
  int32_t build = 0;
  int32_t branch = 0;
  /** Where the compression type is in the file. */
  size_t compressionInfoAt = 0;
  uint32_t compressionType = 0;
  std::vector<Chunk> chunks;
  uint32_t packageSource = 0;
  std::vector<FString> additionalPackagesToCook;
  /** The file position after the header. */
  size_t end = 0;

  bool compressed() const { return (packageFlags & PackageFlags::Compressed) != 0; }
};

/** A name reference: an index into the name table, and the instance number (0 for none). */
struct NameRef {
  int32_t index = 0;
  int32_t number = 0;
};

/**
 * An object reference as packages store it: 0 is none, n > 0 is export n - 1, and n < 0 is
 * import -n - 1.
 */
using ObjectIndex = int32_t;

struct ImportEntry {
  NameRef classPackage;
  NameRef className;
  ObjectIndex outer = 0;
  NameRef name;
  /** Where the entry is in the image. */
  size_t tableAt = 0;
};

struct ExportEntry {
  ObjectIndex classIndex = 0;
  ObjectIndex superIndex = 0;
  ObjectIndex outer = 0;
  NameRef name;
  ObjectIndex archetype = 0;
  uint64_t objectFlags = 0;
  int32_t dataSize = 0;
  int32_t dataOffset = 0;
  uint32_t exportFlags = 0;
  std::vector<int32_t> generationNetObjectCounts;
  std::array<uint8_t, 16> packageGuid{};
  uint32_t packageFlags = 0;
  /** Where the entry is in the image. */
  size_t tableAt = 0;
};

/** Where each part of the image is, as read. */
struct Layout {
  size_t imageSize = 0;
  size_t nameTableStart = 0, nameTableEnd = 0;
  size_t importTableStart = 0, importTableEnd = 0;
  size_t exportTableStart = 0, exportTableEnd = 0;
  size_t dependencyTableStart = 0, dependencyTableEnd = 0;
  /** Each export's dependency list, which LE3 packages leave empty. */
  std::vector<std::vector<int32_t>> dependencies;
};

class Package {
public:
  /**
   * Reads a package from the file's bytes. `oodle` is needed only for a compressed one.
   * Everything is checked against the file's bounds; nothing is trusted.
   */
  static Result<Package> read(std::vector<uint8_t> file, const Oodle *oodle);

  Header header;
  Layout layout;
  std::vector<FString> names;
  std::vector<ImportEntry> imports;
  std::vector<ExportEntry> exports;
  /** The uncompressed stream: header bytes, tables and export data. */
  std::vector<uint8_t> image;
  size_t fileSize = 0;

  /**
   * The package as an uncompressed file: the header with the compression flag, type and
   * chunks cleared, then the name, import, export and dependency tables, then every
   * export's data in table order. Counts and offsets are recomputed, and the header size
   * and import/export GUID offset are where the export data starts, as in the game's files.
   *
   * `offsets` are the offsets stored in the export data (`findStoredOffsets`). Each is
   * written as the export's new data offset plus its target, which also corrects a stale
   * one. Without them a write that would move any export's data fails.
   *
   * Bytes in the image after the last export's data aren't written (`trailingBytes`). A
   * package with a thumbnail table, import or export GUIDs, or more than one generation
   * fails, as LE3's packages have none.
   */
  Result<std::vector<uint8_t>> writeUncompressed(const StoredOffsets *offsets = nullptr) const;

  // Edits. Each has an exact inverse, so that undoing a list of them in reverse gives back
  // the package as it was. An edited or added export's data is held apart from the image;
  // its entry's data offset means nothing until the package is written.

  /** Appends a name to the name table and returns its index. */
  int32_t addName(FString name);
  /** Removes the last name. */
  void removeLastName();

  /** Appends an import and returns its index (negative). */
  ObjectIndex addImport(ImportEntry entry);
  /** Removes the last import. */
  void removeLastImport();

  /**
   * Appends an export holding `data`, with no dependencies, and returns its index. The
   * entry's data size is set from `data`.
   */
  ObjectIndex addExport(ExportEntry entry, std::vector<uint8_t> data);
  /** `addExport` with no data. */
  ObjectIndex addEmptyExport(ExportEntry entry) { return addExport(std::move(entry), {}); }
  /** Removes the last export, its data and its dependency list. */
  void removeLastExport();

  /** What an export's data was before `replaceExportData`, to give back to it. */
  struct DataState {
    int32_t dataSize = 0;
    /** Data an earlier edit set; none if the data was the image's. */
    std::optional<std::vector<uint8_t>> edited;
  };
  /** Sets export `i`'s data (0-based) and data size, and returns what it was. */
  DataState replaceExportData(size_t i, std::vector<uint8_t> data);
  /** Gives export `i` back the data `replaceExportData` returned. */
  void restoreExportData(size_t i, DataState state);

  /** Whether export `i`'s data was set by an edit rather than read from the image. */
  bool dataEdited(size_t i) const { return editedData_.count(i) != 0; }

  /**
   * Bytes in the image past the tables and every export's data, which `writeUncompressed`
   * drops. In a file LEC saved they are its "LECL" tag.
   */
  size_t trailingBytes() const;

  /** Export `i`'s data (0-based): as an edit set it, or else from the image. */
  std::span<const uint8_t> exportData(size_t i) const;

  /** A name with its instance number, as Unreal prints it: "Foo", or "Foo_3" for number 4. */
  std::string nameText(NameRef ref) const;
  /** The object's name with its number, or "None" for 0. */
  std::string objectName(ObjectIndex index) const;
  /** Outer names joined by '.', down to the object. "" for 0. */
  std::string objectPath(ObjectIndex index) const;
  /** The class's name. An export whose class index is 0 is a class, "Class". */
  std::string className(ObjectIndex classIndex) const;

private:
  Status readHeader(std::span<const uint8_t> file);
  Status decompress(std::span<const uint8_t> file, const Oodle *oodle);
  Status readTables();

  /** Data that edits set, by export (0-based). */
  std::map<size_t, std::vector<uint8_t>> editedData_;
};

} // namespace ue3
