#include "ue3/compare.h"

#include "ue3/offsets.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <utility>

namespace ue3 {

namespace {

std::string hex64(uint64_t v)
{
  static const char kDigits[] = "0123456789abcdef";
  std::string out = "0x";
  for (int shift = 60; shift >= 0; shift -= 4) {
    out += kDigits[(v >> shift) & 15];
  }
  return out;
}

/** Compares values, from one package or two. */
class ValueComparer {
public:
  ValueComparer(const Package *pa, const Package *pb) : pa_(pa), pb_(pb) {}

  bool list(const std::vector<Property> &a, const std::vector<Property> &b, bool ordered,
            std::string *where) const;

private:
  bool value(const Value &a, const Value &b, std::string *where) const;
  bool sameName(NameRef a, NameRef b) const
  {
    if (pa_) {
      return pa_->nameText(a) == pb_->nameText(b);
    }
    return a.index == b.index && a.number == b.number;
  }
  bool sameObject(int32_t a, int32_t b) const
  {
    if (pa_) {
      return objectText(*pa_, a) == objectText(*pb_, b);
    }
    return a == b;
  }
  static std::string objectText(const Package &p, ObjectIndex i)
  {
    if (i == 0) {
      return "None";
    }
    if (i > 0 && size_t(i) <= p.exports.size()) {
      return p.objectPath(i) + " (" + p.className(p.exports[size_t(i) - 1].classIndex) + ")";
    }
    if (i < 0 && size_t(-int64_t(i)) <= p.imports.size()) {
      return p.objectPath(i) + " (" + p.nameText(p.imports[size_t(-int64_t(i)) - 1].className) +
             ")";
    }
    return "<object " + std::to_string(i) + ">";
  }
  std::string text(const Package *p, const Value &v) const;

  const Package *pa_;
  const Package *pb_;
};

std::string lowerKey(const std::string &name)
{
  std::string k;
  for (char c : name) {
    k += (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
  }
  return k;
}

bool ValueComparer::list(const std::vector<Property> &a, const std::vector<Property> &b,
                         bool ordered, std::string *where) const
{
  auto key = [](const Property &p) { return std::make_pair(lowerKey(p.name), p.arrayIndex); };
  std::vector<const Property *> x, y;
  for (const Property &p : a) {
    x.push_back(&p);
  }
  for (const Property &p : b) {
    y.push_back(&p);
  }
  if (!ordered) {
    auto less = [&](const Property *l, const Property *r) { return key(*l) < key(*r); };
    std::stable_sort(x.begin(), x.end(), less);
    std::stable_sort(y.begin(), y.end(), less);
  }
  // The first property that only one side has, or that differs.
  size_t n = std::max(x.size(), y.size());
  for (size_t k = 0; k < n; k++) {
    if (k >= x.size() || k >= y.size() || key(*x[k]) != key(*y[k])) {
      if (where) {
        const Property *missing = k >= x.size() ? y[k] : k >= y.size() ? x[k] : nullptr;
        if (!missing) {
          missing = key(*x[k]) < key(*y[k]) ? x[k] : y[k];
        }
        bool inA = k < x.size() && missing == x[k];
        std::string index =
            missing->arrayIndex ? "[" + std::to_string(missing->arrayIndex) + "]" : "";
        *where = missing->name + index + (inA ? ": only in the first" : ": only in the second");
      }
      return false;
    }
    if (x[k]->type != y[k]->type) {
      if (where) {
        *where = x[k]->name + ": a " + x[k]->type + ", not a " + y[k]->type;
      }
      return false;
    }
    std::string inner;
    if (!value(x[k]->value, y[k]->value, where ? &inner : nullptr)) {
      if (where) {
        std::string index =
            x[k]->arrayIndex ? "[" + std::to_string(x[k]->arrayIndex) + "]" : "";
        bool joined = inner.empty() || inner[0] == '[' || inner[0] == ':';
        *where = x[k]->name + index + (joined ? "" : ".") + inner;
      }
      return false;
    }
  }
  return true;
}

std::string ValueComparer::text(const Package *p, const Value &v) const
{
  switch (v.kind) {
  case ValueKind::Int:
  case ValueKind::Bool:
  case ValueKind::Byte:
  case ValueKind::StringRef:
  case ValueKind::BioMask4:
    return std::to_string(v.i);
  case ValueKind::Float:
    return std::to_string(v.f);
  case ValueKind::Name:
  case ValueKind::Enum:
    return p ? p->nameText(v.name) : std::to_string(v.name.index) + "_" +
                                         std::to_string(v.name.number);
  case ValueKind::Str:
    return "\"" + v.str.text + "\"";
  case ValueKind::Object:
    return p ? objectText(*p, v.i) : std::to_string(v.i);
  default:
    return "";
  }
}

bool ValueComparer::value(const Value &a, const Value &b, std::string *where) const
{
  bool same = a.kind == b.kind && a.immutable == b.immutable && a.structName == b.structName &&
              a.raw == b.raw && a.str == b.str && sameName(a.name, b.name) &&
              std::memcmp(&a.f, &b.f, sizeof a.f) == 0;
  if (same) {
    same = (a.kind == ValueKind::Object || a.kind == ValueKind::Delegate) ? sameObject(a.i, b.i)
                                                                          : a.i == b.i;
  }
  if (!same) {
    if (where) {
      std::string ta = text(pa_, a), tb = text(pb_, b);
      *where = ta.empty() && tb.empty() ? ": the values differ" : ": " + ta + ", not " + tb;
    }
    return false;
  }
  if (a.items.size() != b.items.size()) {
    if (where) {
      *where = ": " + std::to_string(a.items.size()) + " elements, not " +
               std::to_string(b.items.size());
    }
    return false;
  }
  for (size_t k = 0; k < a.items.size(); k++) {
    std::string inner;
    if (!value(a.items[k], b.items[k], where ? &inner : nullptr)) {
      if (where) {
        *where = "[" + std::to_string(k) + "]" +
                 (inner.empty() || inner[0] == ':' ? "" : ".") + inner;
      }
      return false;
    }
  }
  return list(a.props, b.props, a.immutable, where);
}

/** Export `i`'s data, split around its tagged list, with the list read. */
struct ReadExport {
  bool read = false;
  std::string why;
  ExportProperties props;
  std::span<const uint8_t> data;
};

ReadExport readExport(const Package &p, size_t i, Schemas &schemas)
{
  ReadExport r;
  r.data = p.exportData(i);
  auto props = readExportProperties(p, i, schemas);
  if (props.ok()) {
    r.read = true;
    r.props = std::move(props).value();
  }
  else {
    r.why = props.error().message();
  }
  return r;
}

/** Positions in `data` that hold a stored offset. */
std::set<size_t> offsetBytes(const std::vector<StoredOffset> &offsets)
{
  std::set<size_t> out;
  for (const StoredOffset &o : offsets) {
    for (size_t k = 0; k < 4; k++) {
      out.insert(o.at + k);
    }
  }
  return out;
}

void compareExport(const Package &a, size_t i, const Package &b, size_t j, Schemas &schemas,
                   const StoredOffsets &offsetsA, const StoredOffsets &offsetsB,
                   std::vector<std::string> &what)
{
  const ExportEntry &ea = a.exports[i], &eb = b.exports[j];
  auto ref = [](const Package &p, ObjectIndex o) {
    return o == 0 ? std::string("None") : p.objectPath(o);
  };
  if (ref(a, ea.superIndex) != ref(b, eb.superIndex)) {
    what.push_back("super " + ref(a, ea.superIndex) + ", not " + ref(b, eb.superIndex));
  }
  if (ref(a, ea.archetype) != ref(b, eb.archetype)) {
    what.push_back("archetype " + ref(a, ea.archetype) + ", not " + ref(b, eb.archetype));
  }
  if (ea.objectFlags != eb.objectFlags) {
    what.push_back("object flags " + hex64(ea.objectFlags) + ", not " + hex64(eb.objectFlags));
  }
  if (ea.exportFlags != eb.exportFlags) {
    what.push_back("export flags " + hex64(ea.exportFlags) + ", not " + hex64(eb.exportFlags));
  }
  if (ea.packageFlags != eb.packageFlags) {
    what.push_back("package flags " + hex64(ea.packageFlags) + ", not " +
                   hex64(eb.packageFlags));
  }
  if (ea.packageGuid != eb.packageGuid) {
    what.push_back("the package GUID differs");
  }
  if (ea.generationNetObjectCounts != eb.generationNetObjectCounts) {
    what.push_back("the generation net object counts differ");
  }

  ReadExport ra = readExport(a, i, schemas), rb = readExport(b, j, schemas);
  if (!ra.read || !rb.read) {
    if (!std::equal(ra.data.begin(), ra.data.end(), rb.data.begin(), rb.data.end())) {
      what.push_back("the data differs, and doesn't read: " + (ra.read ? rb.why : ra.why));
    }
    return;
  }
  const ExportProperties &pa = ra.props, &pb = rb.props;
  auto before = [](const ReadExport &r) { return r.data.subspan(0, r.props.start); };
  auto sa = before(ra), sb = before(rb);
  if (!std::equal(sa.begin(), sa.end(), sb.begin(), sb.end())) {
    what.push_back("the bytes before the properties differ");
  }
  std::string where;
  if (!sameValues(a, pa.props, b, pb.props, &where)) {
    what.push_back("properties: " + where);
  }
  // The binary data after the list, outside stored offsets on either side.
  size_t na = ra.data.size() - pa.end, nb = rb.data.size() - pb.end;
  if (na != nb) {
    what.push_back("the data after the properties is " + std::to_string(na) + " bytes, not " +
                   std::to_string(nb));
    return;
  }
  std::set<size_t> maskA = offsetBytes(offsetsA.exports[i]);
  std::set<size_t> maskB = offsetBytes(offsetsB.exports[j]);
  for (size_t k = 0; k < na; k++) {
    if (maskA.count(pa.end + k) || maskB.count(pb.end + k)) {
      continue;
    }
    if (ra.data[pa.end + k] != rb.data[pb.end + k]) {
      what.push_back("the data after the properties differs at " + std::to_string(k));
      return;
    }
  }
}

Result<std::map<std::string, size_t>> exportsByKey(const Package &p)
{
  std::map<std::string, size_t> out;
  for (size_t i = 0; i < p.exports.size(); i++) {
    if (!out.emplace(exportKey(p, i), i).second) {
      return Error("two exports are " + exportKey(p, i));
    }
  }
  return out;
}

} // namespace

bool sameValues(const std::vector<Property> &a, const std::vector<Property> &b,
                std::string *where)
{
  if (where) {
    where->clear();
  }
  return ValueComparer(nullptr, nullptr).list(a, b, false, where);
}

bool sameValues(const Package &packageA, const std::vector<Property> &a,
                const Package &packageB, const std::vector<Property> &b, std::string *where)
{
  if (where) {
    where->clear();
  }
  return ValueComparer(&packageA, &packageB).list(a, b, false, where);
}

std::string exportKey(const Package &package, size_t i)
{
  return package.objectPath(ObjectIndex(i + 1)) + " (" +
         package.className(package.exports[i].classIndex) + ")";
}

std::string importKey(const Package &package, size_t i)
{
  return package.objectPath(-ObjectIndex(i + 1)) + " (" +
         package.nameText(package.imports[i].className) + ")";
}

Result<PackageComparison> comparePackages(const Package &a, const Package &b,
                                          Schemas &schemas)
{
  UE3_TRY_ASSIGN(auto byKeyA, exportsByKey(a));
  UE3_TRY_ASSIGN(auto byKeyB, exportsByKey(b));
  UE3_TRY_ASSIGN(StoredOffsets offsetsA, findStoredOffsets(a, schemas));
  UE3_TRY_ASSIGN(StoredOffsets offsetsB, findStoredOffsets(b, schemas));

  PackageComparison out;
  for (size_t i = 0; i < a.exports.size(); i++) {
    std::string key = exportKey(a, i);
    auto it = byKeyB.find(key);
    if (it == byKeyB.end()) {
      out.onlyInA.push_back(key);
      continue;
    }
    out.paired++;
    ExportDifference d;
    d.a = i;
    d.b = it->second;
    d.key = key;
    compareExport(a, i, b, it->second, schemas, offsetsA, offsetsB, d.what);
    if (d.what.empty()) {
      out.equal++;
    }
    else {
      out.differ.push_back(std::move(d));
    }
  }
  for (size_t j = 0; j < b.exports.size(); j++) {
    if (!byKeyA.count(exportKey(b, j))) {
      out.onlyInB.push_back(exportKey(b, j));
    }
  }

  std::set<std::string> importsA, importsB;
  for (size_t i = 0; i < a.imports.size(); i++) {
    importsA.insert(importKey(a, i));
  }
  for (size_t j = 0; j < b.imports.size(); j++) {
    importsB.insert(importKey(b, j));
  }
  for (size_t i = 0; i < a.imports.size(); i++) {
    if (!importsB.count(importKey(a, i))) {
      out.importsOnlyInA.push_back(importKey(a, i));
    }
  }
  for (size_t j = 0; j < b.imports.size(); j++) {
    if (!importsA.count(importKey(b, j))) {
      out.importsOnlyInB.push_back(importKey(b, j));
    }
  }
  return out;
}

} // namespace ue3
