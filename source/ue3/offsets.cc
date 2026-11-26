// Finding the file offsets stored in export data. See offsets.h for the layouts.

#include "ue3/offsets.h"

#include "ue3/properties.h"
#include "ue3/schema.h"

#include <cstring>
#include <string>

namespace ue3 {

namespace {

/** A bulk data record whose payload is in another file (a TFC or AFC) stores no position
 *  in this one. */
constexpr uint32_t kBulkInOtherFile = 0x1;

/** The shader cache's platform byte in LE packages. */
constexpr uint8_t kLePlatform = 5;

/** Shader frequencies. */
constexpr uint8_t kVertexShader = 0;
constexpr uint8_t kPixelShader = 3;

/** Each shader parameter, and each resource parameter, is three uint16s. */
constexpr size_t kShaderParameterSize = 6;

// Classes whose binary data holds no file offsets, by the dump of the test packages
// (tests/le3_packages.json): LEC's parsers write each back exactly with none recomputed,
// and no int32 in them moved between copies at different positions. The Core field
// classes are script definitions (schema.h), which have none either.
constexpr const char *kFreeOfOffsets[] = {
    "AnimSequence",        "BioConversation",    "BioDecalComponent",
    "BioDynamicAnimSet",   "BioGestureAnimSetMgr", "BioStage",
    "BrushComponent",      "FaceFXAnimSet",      "FaceFXAsset",
    "Level",               "Material",           "MaterialInstanceConstant",
    "Model",               "PhysicsAssetInstance", "Polys",
    "RB_BodySetup",        "World",              "WwiseEvent",
    "Class",               "Function",           "State",
    "Enum",                "Const",              "ScriptStruct",
    "IntProperty",         "FloatProperty",      "BoolProperty",
    "ByteProperty",        "NameProperty",       "StrProperty",
    "StringRefProperty",   "ObjectProperty",     "ComponentProperty",
    "InterfaceProperty",   "ClassProperty",      "DelegateProperty",
    "ArrayProperty",       "StructProperty",     "MapProperty",
    "BioMask4Property",
};

constexpr const char *kStoresOffsets[] = {
    "Texture2D", "SkeletalMesh", "StaticMesh", "WwiseBank", "WwiseStream", "ShaderCache",
};

/**
 * Vertex shader types, and how many bytes of their own parameters come before the vertex
 * factory reference: the light map policy's, or the light and shadowing policies'. From
 * LEC's shader layouts; every type in the test packages is checked by their dump.
 */
struct ShaderTypePrefix {
  const char *type;
  uint8_t bytes;
};

constexpr ShaderTypePrefix kVertexShaders[] = {
    {"FFogVolumeApplyVertexShader", 0},
    {"FHitMaskVertexShader", 0},
    {"FHitProxyVertexShader", 0},
    {"FModShadowMeshVertexShader", 0},
    {"FSFXWorldNormalVertexShader", 0},
    {"FTextureDensityVertexShader", 0},
    {"TDepthOnlyVertexShader<0>", 0},
    {"TDepthOnlyVertexShader<1>", 0},
    {"FVelocityVertexShader", 0},
    {"TFogIntegralVertexShader<FConstantDensityPolicy>", 0},
    {"TFogIntegralVertexShader<FConeDensityPolicy>", 0},
    {"TFogIntegralVertexShader<FLinearHalfspaceDensityPolicy>", 0},
    {"TFogIntegralVertexShader<FSphereDensityPolicy>", 0},
    {"FShadowDepthVertexShader", 0},
    {"TShadowDepthVertexShader<ShadowDepth_OutputDepth>", 0},
    {"TShadowDepthVertexShader<ShadowDepth_OutputDepthToColor>", 0},
    {"TShadowDepthVertexShader<ShadowDepth_PerspectiveCorrect>", 0},
    {"TAOMeshVertexShader<0>", 0},
    {"TAOMeshVertexShader<1>", 0},
    {"TDistortionMeshVertexShader<FDistortMeshAccumulatePolicy>", 0},
    {"TLightMapDensityVertexShader<FNoLightMapPolicy>", 0},
    {"TLightVertexShaderFSphericalHarmonicLightPolicyFNoStaticShadowingPolicy", 0},
    {"TBasePassVertexShaderFNoLightMapPolicyFConstantDensityPolicy", 0},
    {"TBasePassVertexShaderFNoLightMapPolicyFLinearHalfspaceDensityPolicy", 0},
    {"TBasePassVertexShaderFNoLightMapPolicyFNoDensityPolicy", 0},
    {"TBasePassVertexShaderFNoLightMapPolicyFSphereDensityPolicy", 0},
    {"FShadowDepthNoPSVertexShader", 0},
    {"TLightMapDensityVertexShader<FDirectionalLightMapTexturePolicy>", 6},
    {"TLightMapDensityVertexShader<FDummyLightMapTexturePolicy>", 6},
    {"TLightMapDensityVertexShader<FSimpleLightMapTexturePolicy>", 6},
    {"TLightVertexShaderFDirectionalLightPolicyFNoStaticShadowingPolicy", 6},
    {"TLightVertexShaderFDirectionalLightPolicyFShadowVertexBufferPolicy", 6},
    {"TLightVertexShaderFPointLightPolicyFNoStaticShadowingPolicy", 6},
    {"TLightVertexShaderFPointLightPolicyFShadowVertexBufferPolicy", 6},
    {"TLightVertexShaderFSpotLightPolicyFNoStaticShadowingPolicy", 6},
    {"TLightVertexShaderFSpotLightPolicyFShadowVertexBufferPolicy", 6},
    {"TBasePassVertexShaderFDirectionalLightLightMapPolicyFConstantDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalLightLightMapPolicyFLinearHalfspaceDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalLightLightMapPolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalLightLightMapPolicyFSphereDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalLightMapTexturePolicyFConstantDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalLightMapTexturePolicyFLinearHalfspaceDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalLightMapTexturePolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalLightMapTexturePolicyFSphereDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalVertexLightMapPolicyFConstantDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalVertexLightMapPolicyFLinearHalfspaceDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalVertexLightMapPolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFDirectionalVertexLightMapPolicyFSphereDensityPolicy", 6},
    {"TBasePassVertexShaderFSHLightLightMapPolicyFConstantDensityPolicy", 6},
    {"TBasePassVertexShaderFSHLightLightMapPolicyFLinearHalfspaceDensityPolicy", 6},
    {"TBasePassVertexShaderFSHLightLightMapPolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFSHLightLightMapPolicyFSphereDensityPolicy", 6},
    {"TBasePassVertexShaderFSimpleLightMapTexturePolicyFConstantDensityPolicy", 6},
    {"TBasePassVertexShaderFSimpleLightMapTexturePolicyFLinearHalfspaceDensityPolicy", 6},
    {"TBasePassVertexShaderFSimpleLightMapTexturePolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFSimpleLightMapTexturePolicyFSphereDensityPolicy", 6},
    {"TBasePassVertexShaderFSimpleVertexLightMapPolicyFConstantDensityPolicy", 6},
    {"TBasePassVertexShaderFSimpleVertexLightMapPolicyFLinearHalfspaceDensityPolicy", 6},
    {"TBasePassVertexShaderFSimpleVertexLightMapPolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFSimpleVertexLightMapPolicyFSphereDensityPolicy", 6},
    {"TBasePassVertexShaderFPointLightLightMapPolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomSimpleLightMapTexturePolicyFConstantDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomSimpleLightMapTexturePolicyFLinearHalfspaceDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomSimpleLightMapTexturePolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomSimpleLightMapTexturePolicyFSphereDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomSimpleVertexLightMapPolicyFConstantDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomSimpleVertexLightMapPolicyFLinearHalfspaceDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomSimpleVertexLightMapPolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomSimpleVertexLightMapPolicyFSphereDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomVectorLightMapTexturePolicyFConstantDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomVectorLightMapTexturePolicyFLinearHalfspaceDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomVectorLightMapTexturePolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomVectorLightMapTexturePolicyFSphereDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomVectorVertexLightMapPolicyFConstantDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomVectorVertexLightMapPolicyFLinearHalfspaceDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomVectorVertexLightMapPolicyFNoDensityPolicy", 6},
    {"TBasePassVertexShaderFCustomVectorVertexLightMapPolicyFSphereDensityPolicy", 6},
    {"TLightVertexShaderFDirectionalLightPolicyFShadowTexturePolicy", 12},
    {"TLightVertexShaderFDirectionalLightPolicyFSignedDistanceFieldShadowTexturePolicy", 12},
    {"TLightVertexShaderFPointLightPolicyFShadowTexturePolicy", 12},
    {"TLightVertexShaderFPointLightPolicyFSignedDistanceFieldShadowTexturePolicy", 12},
    {"TLightVertexShaderFSpotLightPolicyFShadowTexturePolicy", 12},
    {"TLightVertexShaderFSpotLightPolicyFSignedDistanceFieldShadowTexturePolicy", 12},
    {"TLightVertexShaderFSFXPointLightPolicyFNoStaticShadowingPolicy", 12},
};

/** Vertex factory types and how many parameters they serialise (LE3's, from LEC). */
struct VertexFactoryParams {
  const char *type;
  uint8_t count;
};

constexpr VertexFactoryParams kVertexFactories[] = {
    {"FLocalVertexFactory", 3},
    {"FLocalVertexFactoryApex", 3},
    {"FFluidTessellationVertexFactory", 10},
    {"FFluidVertexFactory", 10},
    {"FFoliageVertexFactory", 2},
    {"FGPUSkinVertexFactory", 8},
    {"FGPUSkinMorphVertexFactory", 8},
    {"FGPUSkinDecalVertexFactory", 11},
    {"FGPUSkinMorphDecalVertexFactory", 11},
    {"FInstancedStaticMeshVertexFactory", 5},
    {"FLensFlareVertexFactory", 3},
    {"FLocalDecalVertexFactory", 10},
    {"FGPUSkinVertexFactoryApex", 5},
    {"FParticleBeamTrailVertexFactory", 5},
    {"FParticleBeamTrailDynamicParameterVertexFactory", 5},
    {"FParticleInstancedMeshVertexFactory", 3},
    {"FParticleVertexFactory", 11},
    {"FParticleSubUVVertexFactory", 11},
    {"FParticleDynamicParameterVertexFactory", 11},
    {"FParticleSubUVDynamicParameterVertexFactory", 11},
    {"FSplineMeshVertexFactory", 17},
    {"FTerrainVertexFactory", 10},
    {"FTerrainMorphVertexFactory", 10},
    {"FTerrainFullMorphVertexFactory", 10},
    {"FTerrainDecalVertexFactory", 15},
    {"FTerrainMorphDecalVertexFactory", 15},
    {"FTerrainFullMorphDecalVertexFactory", 15},
};

const ShaderTypePrefix *vertexShader(std::string_view type)
{
  for (const ShaderTypePrefix &row : kVertexShaders) {
    if (type == row.type) {
      return &row;
    }
  }
  return nullptr;
}

const VertexFactoryParams *vertexFactory(std::string_view type)
{
  for (const VertexFactoryParams &row : kVertexFactories) {
    if (type == row.type) {
      return &row;
    }
  }
  return nullptr;
}

/** The name an index refers to, or null if it is out of range. */
const std::string *nameAt(const Package &p, int32_t index)
{
  if (index < 0 || size_t(index) >= p.names.size()) {
    return nullptr;
  }
  return &p.names[size_t(index)].text;
}

/** A walk over one export's binary data, collecting its offsets. */
class Walk {
public:
  Walk(const Package &p, std::span<const uint8_t> data, size_t at, int32_t dataOffset)
      : p_(p), r_(data, at), dataOffset_(dataOffset)
  {
  }

  ByteReader &r() { return r_; }
  std::vector<StoredOffset> &out() { return out_; }

  /** Skips `n` bytes, failing on a negative or oversized count. */
  void skip(int64_t n)
  {
    if (n < 0 || uint64_t(n) > r_.size() - r_.pos()) {
      r_.fail("a count of " + std::to_string(n) + " bytes runs past the end");
      return;
    }
    r_.bytes(size_t(n));
  }

  /** An int32 count, then that many elements of `size` bytes. */
  int32_t array(size_t size)
  {
    int32_t n = r_.i32();
    if (!r_.failed()) {
      skip(n < 0 ? -1 : int64_t(n) * int64_t(size));
    }
    return n;
  }

  /** A UE3 bulk-serialised array: an int32 element size, then `array` of that size. */
  void sizedArray()
  {
    int32_t size = r_.i32();
    if (size < 0) {
      r_.fail("a negative element size");
      return;
    }
    array(size_t(size));
  }

  /** A bulk data record, and its payload when the payload is here. */
  void bulkData()
  {
    uint32_t flags = r_.u32();
    r_.i32(); // element count
    int32_t sizeOnDisk = r_.i32();
    size_t at = r_.pos();
    r_.i32();
    if (r_.failed() || (flags & kBulkInOtherFile)) {
      return;
    }
    out_.push_back({OffsetKind::BulkData, uint32_t(at), uint32_t(at + 4)});
    skip(sizeOnDisk);
  }

  /**
   * An absolute end that the walk continues from: the stored value, relative to the
   * export, must lie after `from` and within the data.
   */
  size_t storedEnd(OffsetKind kind, size_t from)
  {
    size_t at = r_.pos();
    int64_t end = int64_t(r_.i32()) - int64_t(dataOffset_);
    if (r_.failed()) {
      return 0;
    }
    if (end <= int64_t(from) || uint64_t(end) > r_.size()) {
      r_.fail(std::string(offsetKindName(kind)) + " at " + hex(at, 8) + " points to " +
              std::to_string(end) + " in the export, outside " + std::to_string(from) +
              " to " + std::to_string(r_.size()));
      return 0;
    }
    out_.push_back({kind, uint32_t(at), uint32_t(end)});
    return size_t(end);
  }

  /** Fails unless the walk ended exactly at the end of the data. */
  void atEnd(const char *what)
  {
    if (!r_.failed() && r_.pos() != r_.size()) {
      r_.fail(std::to_string(r_.size() - r_.pos()) + " bytes are left after " + what);
    }
  }

  const Package &package() const { return p_; }

  Result<std::vector<StoredOffset>> result()
  {
    if (r_.failed()) {
      return Error(r_.status().error());
    }
    return std::move(out_);
  }

private:
  const Package &p_;
  ByteReader r_;
  int32_t dataOffset_;
  std::vector<StoredOffset> out_;
};

void texture2D(Walk &w)
{
  int32_t mips = w.r().i32();
  for (int32_t i = 0; i < mips && !w.r().failed(); i++) {
    w.bulkData();
    w.skip(8); // size X and Y
  }
  w.skip(4 + 16 + 4); // an unknown int32, the texture GUID, and BioWare's int32
  w.atEnd("the texture's mips");
}

void staticMesh(Walk &w)
{
  w.skip(28 + 4 + 24); // bounds, the body setup, the kDOP tree's root bound
  w.sizedArray();      // kDOP nodes
  w.sizedArray();      // kDOP triangles
  w.r().i32();         // internal version
  int32_t lods = w.r().i32();
  if (lods > 1) {
    w.r().fail("a StaticMesh with " + std::to_string(lods) +
               " LODs; only one LOD's layout is read so far");
    return;
  }
  if (lods == 1) {
    w.bulkData(); // the raw triangles
  }
}

void skeletalMesh(Walk &w)
{
  ByteReader &r = w.r();
  w.skip(28);    // bounds
  w.array(4);    // materials
  w.skip(24);    // origin, rotation
  w.array(52);   // reference skeleton bones
  r.i32();       // skeletal depth
  int32_t lods = r.i32();
  for (int32_t lod = 0; lod < lods && !r.failed(); lod++) {
    w.array(12); // sections
    if (r.i32() != 2) {
      r.fail("an index buffer whose indices aren't 2 bytes");
      return;
    }
    w.array(2); // indices
    w.array(2); // shadow indices
    w.array(2); // active bone indices
    w.array(1); // shadow triangle double-sidedness
    int32_t chunks = r.i32();
    for (int32_t c = 0; c < chunks && !r.failed(); c++) {
      r.u32();     // base vertex index
      w.array(33); // rigid vertices
      w.array(40); // soft vertices
      w.array(2);  // bone map
      w.skip(12);  // vertex counts, maximum bone influences
    }
    w.skip(8);   // size, vertex count
    w.array(16); // edges
    w.array(1);  // required bones
    w.bulkData(); // raw point indices
    int32_t fullPrecisionUVs = r.i32();
    int32_t packedPosition = r.i32();
    w.skip(24); // mesh extension, mesh origin
    int32_t vertexSize = r.i32();
    if (packedPosition != 0 || vertexSize != (fullPrecisionUVs ? 36 : 32)) {
      r.fail("a GPU skin vertex buffer of " + std::to_string(vertexSize) +
             "-byte vertices, which this layout doesn't expect");
      return;
    }
    w.array(size_t(vertexSize));
    if (r.i32() != 0) {
      r.fail("a LOD with vertex influences, which this layout doesn't read");
      return;
    }
  }
}

void shaderCache(Walk &w)
{
  ByteReader &r = w.r();
  const Package &p = w.package();
  if (r.u8() != kLePlatform) {
    r.fail("the shader cache isn't for LE's platform");
    return;
  }
  w.array(12); // shader type CRCs
  w.array(12); // a name map
  int32_t shaders = r.i32();
  for (int32_t s = 0; s < shaders && !r.failed(); s++) {
    size_t start = r.pos();
    NameRef type{r.i32(), r.i32()};
    w.skip(16); // its id
    size_t end = w.storedEnd(OffsetKind::ShaderEnd, start);
    r.u8(); // platform
    uint8_t frequency = r.u8();
    w.array(1);               // bytecode
    w.skip(4 + 16);           // parameter map CRC, id
    NameRef bodyType{r.i32(), r.i32()};
    r.i32();                  // instruction count
    if (r.failed()) {
      break;
    }
    const std::string *typeName = nameAt(p, type.index);
    if (!typeName || bodyType.index != type.index || bodyType.number != type.number) {
      r.fail("shader " + std::to_string(s) + "'s type names don't agree");
      break;
    }
    if (frequency == kVertexShader) {
      const ShaderTypePrefix *t = vertexShader(*typeName);
      if (!t) {
        r.fail("vertex shader type " + *typeName + " isn't known");
        break;
      }
      w.skip(t->bytes);
      const std::string *factory = nameAt(p, r.i32());
      int32_t number = r.i32();
      const VertexFactoryParams *f = factory ? vertexFactory(*factory) : nullptr;
      if (r.failed() || !f || number != 0) {
        r.fail("vertex shader " + std::to_string(s) + " (" + *typeName +
               ") has no known vertex factory type where one should be");
        break;
      }
      size_t at = r.pos();
      size_t target = at + 4 + f->count * kShaderParameterSize;
      if (target > end) {
        r.fail("vertex shader " + std::to_string(s) + "'s vertex factory parameters pass "
               "its end");
        break;
      }
      w.out().push_back({OffsetKind::VertexFactoryEnd, uint32_t(at), uint32_t(target)});
    }
    else if (frequency != kPixelShader) {
      r.fail("shader " + std::to_string(s) + " has frequency " + std::to_string(frequency) +
             ", which isn't handled");
      break;
    }
    r.seek(end);
  }
  w.array(12); // vertex factory type CRCs
  int32_t maps = r.i32();
  for (int32_t m = 0; m < maps && !r.failed(); m++) {
    size_t start = r.pos();
    w.skip(16);  // the static parameter set's base material id
    w.array(32); // static switch parameters
    w.array(44); // static component mask parameters
    w.array(29); // normal parameters
    w.skip(8);
    size_t end = w.storedEnd(OffsetKind::ShaderMapEnd, start);
    r.seek(end);
  }
  r.i32(); // the size of the payloads, for consoles
  w.atEnd("the shader maps");
}

} // namespace

const char *offsetKindName(OffsetKind kind)
{
  switch (kind) {
  case OffsetKind::BulkData:
    return "bulkData";
  case OffsetKind::ShaderEnd:
    return "shaderEnd";
  case OffsetKind::VertexFactoryEnd:
    return "vertexFactoryEnd";
  case OffsetKind::ShaderMapEnd:
    return "shaderMapEnd";
  }
  return "?";
}

bool storesOffsets(std::string_view className)
{
  for (const char *c : kStoresOffsets) {
    if (className == c) {
      return true;
    }
  }
  return false;
}

bool knownFreeOfOffsets(std::string_view className)
{
  for (const char *c : kFreeOfOffsets) {
    if (className == c) {
      return true;
    }
  }
  return false;
}

size_t StoredOffsets::count() const
{
  size_t n = 0;
  for (const auto &e : exports) {
    n += e.size();
  }
  return n;
}

size_t StoredOffsets::stale(const Package &package) const
{
  size_t n = 0;
  for (size_t i = 0; i < exports.size() && i < package.exports.size(); i++) {
    auto data = package.exportData(i);
    for (const StoredOffset &o : exports[i]) {
      int32_t v = 0;
      std::memcpy(&v, data.data() + o.at, 4);
      n += int64_t(v) != int64_t(package.exports[i].dataOffset) + o.target ? 1 : 0;
    }
  }
  return n;
}

Result<std::vector<StoredOffset>> findClassOffsets(const Package &package,
                                                   std::string_view className,
                                                   std::span<const uint8_t> data,
                                                   size_t binaryAt, int32_t dataOffset)
{
  Walk w(package, data, binaryAt, dataOffset);
  if (className == "Texture2D") {
    texture2D(w);
  }
  else if (className == "SkeletalMesh") {
    skeletalMesh(w);
  }
  else if (className == "StaticMesh") {
    staticMesh(w);
  }
  else if (className == "WwiseBank") {
    w.bulkData();
    w.atEnd("the bank");
  }
  else if (className == "WwiseStream") {
    w.bulkData();
    w.atEnd("the stream's record");
  }
  else if (className == "ShaderCache") {
    shaderCache(w);
  }
  else {
    return Error("class " + std::string(className) + " has no offset layout");
  }
  return w.result();
}

namespace {

/**
 * Where export `i`'s properties end. When the schemas can't place them (a class defined
 * only in another level), the data must be a NetIndex and a tagged list and nothing more.
 */
Result<size_t> propertiesEnd(const Package &package, size_t i, Schemas &schemas)
{
  const ExportEntry &e = package.exports[i];
  auto data = package.exportData(i);
  auto start = propertiesStart(package, i, schemas);
  if (start.ok()) {
    if (e.classIndex == 0) {
      return start.value();
    }
    return skipTaggedList(package, data, start.value());
  }
  size_t from = (e.objectFlags & ObjectFlags::HasStack) ? 30 : 4;
  auto end = skipTaggedList(package, data, from);
  if (end.ok() && end.value() == data.size()) {
    return end.value();
  }
  return std::move(start).takeError().within(
      "its class isn't known, and its data isn't only a NetIndex and tagged properties");
}

} // namespace

Result<StoredOffsets> findStoredOffsets(const Package &package, Schemas &schemas)
{
  StoredOffsets result;
  result.exports.resize(package.exports.size());
  for (size_t i = 0; i < package.exports.size(); i++) {
    const ExportEntry &e = package.exports[i];
    auto data = package.exportData(i);
    std::string cls = package.className(e.classIndex);
    if (data.empty() || knownFreeOfOffsets(cls)) {
      continue;
    }
    std::string where = "export " + std::to_string(i + 1) + " (" +
                        package.objectPath(ObjectIndex(i + 1)) + ", " + cls + ")";
    auto end = propertiesEnd(package, i, schemas);
    if (!end.ok()) {
      return std::move(end).takeError().within(where);
    }
    size_t binaryAt = end.value();
    if (binaryAt == data.size()) {
      continue;
    }
    if (!storesOffsets(cls)) {
      return Error(std::to_string(data.size() - binaryAt) +
                   " bytes of binary data follow its properties, and its class isn't "
                   "known to be free of file offsets")
          .within(where);
    }
    auto found = findClassOffsets(package, cls, data, binaryAt, e.dataOffset);
    if (!found.ok()) {
      return std::move(found).takeError().within(where);
    }
    result.exports[i] = std::move(found).value();
  }
  return result;
}

} // namespace ue3
