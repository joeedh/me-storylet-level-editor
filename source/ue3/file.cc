#include "ue3/file.h"

#include <cstdio>
#include <memory>

namespace ue3 {

namespace {

struct FileCloser {
  void operator()(std::FILE *f) const { std::fclose(f); }
};
using FilePtr = std::unique_ptr<std::FILE, FileCloser>;

FilePtr open(const std::filesystem::path &path, bool write)
{
#ifdef _WIN32
  std::FILE *f = nullptr;
  if (_wfopen_s(&f, path.c_str(), write ? L"wb" : L"rb") != 0) {
    return nullptr;
  }
  return FilePtr(f);
#else
  return FilePtr(std::fopen(path.c_str(), write ? "wb" : "rb"));
#endif
}

} // namespace

std::string pathText(const std::filesystem::path &path)
{
  std::u8string s = path.u8string();
  return std::string(s.begin(), s.end());
}

Result<std::vector<uint8_t>> readFile(const std::filesystem::path &path)
{
  std::string name = pathText(path);
  FilePtr f = open(path, false);
  if (!f) {
    return Error("can't open " + name);
  }
  std::vector<uint8_t> bytes;
  uint8_t buf[1 << 16];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f.get())) > 0) {
    bytes.insert(bytes.end(), buf, buf + n);
  }
  if (std::ferror(f.get())) {
    return Error("can't read " + name);
  }
  return bytes;
}

Status writeFile(const std::filesystem::path &path, std::span<const uint8_t> bytes)
{
  std::string name = pathText(path);
  FilePtr f = open(path, true);
  if (!f) {
    return Error("can't create " + name);
  }
  if (std::fwrite(bytes.data(), 1, bytes.size(), f.get()) != bytes.size()) {
    return Error("can't write " + name);
  }
  if (std::fclose(f.release()) != 0) {
    return Error("can't write " + name);
  }
  return Status();
}

} // namespace ue3
