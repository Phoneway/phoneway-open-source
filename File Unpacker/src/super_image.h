#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace unpacker {
struct SuperExtent {
  uint64_t offset, size;
  bool zero;
};
struct SuperPartition {
  std::wstring name;
  uint64_t size = 0;
  std::vector<SuperExtent> extents;
};
bool isRawSuper(const std::filesystem::path &source);
std::vector<SuperPartition> inspectSuper(const std::filesystem::path &source);
void readSuperPartition(
    const std::filesystem::path &source, const SuperPartition &partition,
    const std::function<bool(std::span<const unsigned char>)> &consume);
} // namespace unpacker
