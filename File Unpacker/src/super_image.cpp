#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "super_image.h"
#include <algorithm>
#include <array>
#include <bcrypt.h>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace unpacker {
namespace {
using Bytes = std::vector<unsigned char>;
constexpr uint64_t sector = 512, geometryOffset = 4096, metadataOffset = 12288;
constexpr uint32_t geometryMagic = 0x616c4467, headerMagic = 0x414c5030;
uint64_t little(std::span<const unsigned char> bytes, size_t offset,
                size_t count) {
  if (offset > bytes.size() || count > bytes.size() - offset || count > 8)
    throw std::runtime_error("Truncated logical partition metadata.");
  uint64_t result = 0;
  for (size_t i = 0; i < count; ++i)
    result |= static_cast<uint64_t>(bytes[offset + i]) << (i * 8);
  return result;
}
Bytes readAt(std::ifstream &input, uint64_t offset, size_t count) {
  if (offset > INT64_MAX)
    throw std::runtime_error("Image offset exceeds supported range.");
  input.clear();
  input.seekg(static_cast<std::streamoff>(offset));
  Bytes bytes(count);
  if (count && !input.read(reinterpret_cast<char *>(bytes.data()),
                           static_cast<std::streamsize>(bytes.size())))
    throw std::runtime_error("Truncated super image.");
  return bytes;
}
std::array<unsigned char, 32> digest(std::span<const unsigned char> bytes) {
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr,
                                  0) < 0)
    throw std::runtime_error("SHA-256 provider unavailable.");
  std::array<unsigned char, 32> result{};
  auto status =
      BCryptHash(algorithm, nullptr, 0, const_cast<PUCHAR>(bytes.data()),
                 static_cast<ULONG>(bytes.size()), result.data(),
                 static_cast<ULONG>(result.size()));
  BCryptCloseAlgorithmProvider(algorithm, 0);
  if (status < 0)
    throw std::runtime_error("Metadata SHA-256 failed.");
  return result;
}
void checkSelfDigest(Bytes bytes, size_t offset) {
  std::array<unsigned char, 32> expected{};
  std::copy_n(bytes.begin() + offset, 32, expected.begin());
  std::fill_n(bytes.begin() + offset, 32, static_cast<unsigned char>(0));
  if (digest(bytes) != expected)
    throw std::runtime_error("Super metadata SHA-256 mismatch.");
}
struct Table {
  size_t offset, count, width;
};
Table descriptor(const Bytes &header, size_t offset, size_t width,
                 size_t total) {
  Table table{static_cast<size_t>(little(header, offset, 4)),
              static_cast<size_t>(little(header, offset + 4, 4)),
              static_cast<size_t>(little(header, offset + 8, 4))};
  if (table.width != width || table.offset > total ||
      table.count > (total - table.offset) / width || table.count > 100000)
    throw std::runtime_error("Invalid logical partition table.");
  return table;
}
std::wstring partitionName(std::span<const unsigned char> bytes) {
  std::wstring name;
  bool ended = false;
  for (auto value : bytes) {
    if (!value) {
      ended = true;
      continue;
    }
    if (ended ||
        !((value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
          (value >= '0' && value <= '9') || value == '_'))
      throw std::runtime_error("Invalid logical partition name.");
    name += static_cast<wchar_t>(value);
  }
  if (name.empty())
    throw std::runtime_error("Empty logical partition name.");
  return name;
}
} // namespace
bool isRawSuper(const std::filesystem::path &source) {
  auto ext = source.extension().wstring();
  std::transform(ext.begin(), ext.end(), ext.begin(), towlower);
  if (ext != L".img")
    return false;
  std::ifstream input(source, std::ios::binary);
  try {
    return little(readAt(input, geometryOffset, 4), 0, 4) == geometryMagic;
  } catch (const std::exception &) {
    return false;
  }
}
std::vector<SuperPartition> inspectSuper(const std::filesystem::path &source) {
  auto fileSize = std::filesystem::file_size(source);
  std::ifstream input(source, std::ios::binary);
  auto geometry = readAt(input, geometryOffset, 52);
  if (little(geometry, 0, 4) != geometryMagic || little(geometry, 4, 4) != 52)
    throw std::runtime_error("Unsupported Android super geometry.");
  checkSelfDigest(geometry, 8);
  uint64_t metadataSize = little(geometry, 40, 4),
           slots = little(geometry, 44, 4), blockSize = little(geometry, 48, 4);
  if (metadataSize < 512 || metadataSize > 16 * 1024 * 1024 ||
      metadataSize % sector || slots < 1 || slots > 8 || blockSize < sector ||
      blockSize % sector)
    throw std::runtime_error("Invalid super metadata geometry.");
  uint64_t regionEnd = metadataOffset + metadataSize * slots * 2;
  if (regionEnd > fileSize)
    throw std::runtime_error("Super metadata area is truncated.");
  auto prefix = readAt(input, metadataOffset, 128);
  auto minor = little(prefix, 6, 2), headerSize = little(prefix, 8, 4),
       tableSize = little(prefix, 44, 4);
  if (little(prefix, 0, 4) != headerMagic || little(prefix, 4, 2) != 10 ||
      minor > 2 || headerSize != (minor == 2 ? 256 : 128) ||
      headerSize > metadataSize || tableSize > metadataSize - headerSize)
    throw std::runtime_error(
        "Unsupported super metadata header or invalid table size.");
  auto header = readAt(input, metadataOffset, static_cast<size_t>(headerSize));
  checkSelfDigest(header, 12);
  auto tables = readAt(input, metadataOffset + headerSize,
                       static_cast<size_t>(tableSize));
  auto hash = digest(tables);
  if (!std::equal(hash.begin(), hash.end(), header.begin() + 48))
    throw std::runtime_error("Super partition table SHA-256 mismatch.");
  const auto partitions = descriptor(header, 80, 52, tables.size()),
             extents = descriptor(header, 92, 24, tables.size()),
             groups = descriptor(header, 104, 48, tables.size()),
             devices = descriptor(header, 116, 64, tables.size());
  std::array<Table, 4> descriptors{partitions, extents, groups, devices};
  std::sort(descriptors.begin(), descriptors.end(),
            [](auto a, auto b) { return a.offset < b.offset; });
  size_t tableEnd = 0;
  for (auto table : descriptors) {
    if (table.count && table.offset < tableEnd)
      throw std::runtime_error("Overlapping super metadata tables.");
    tableEnd = std::max(tableEnd, table.offset + table.count * table.width);
  }
  if (devices.count != 1 || groups.count == 0)
    throw std::runtime_error("Only single-device super images are supported.");
  auto device =
      std::span<const unsigned char>(tables).subspan(devices.offset, 64);
  auto firstSector = little(device, 0, 8), deviceSize = little(device, 16, 8);
  if (firstSector > UINT64_MAX / sector || firstSector * sector < regionEnd ||
      deviceSize > fileSize || deviceSize < firstSector * sector ||
      little(device, 60, 4) != 0)
    throw std::runtime_error("Unsupported super device layout.");
  std::vector<SuperPartition> result;
  std::unordered_set<std::wstring> names;
  std::vector<bool> assigned(extents.count, false);
  std::vector<std::pair<uint64_t, uint64_t>> physical;
  for (size_t i = 0; i < partitions.count; ++i) {
    auto record = std::span<const unsigned char>(tables).subspan(
        partitions.offset + i * partitions.width, 52);
    auto name = partitionName(record.first(36));
    auto attributes = little(record, 36, 4), first = little(record, 40, 4),
         count = little(record, 44, 4), group = little(record, 48, 4);
    auto folded = name;
    std::transform(folded.begin(), folded.end(), folded.begin(), towlower);
    if (!names.insert(folded).second || attributes & ~uint64_t{15} ||
        attributes & 2 || first > extents.count ||
        count > extents.count - first || group >= groups.count)
      throw std::runtime_error("Unsupported or invalid super partition entry.");
    if (attributes & 8)
      continue;
    SuperPartition partition{name + L".img"};
    for (uint64_t j = first; j < first + count; ++j) {
      if (assigned[j])
        throw std::runtime_error(
            "Super extent is referenced by multiple partitions.");
      assigned[j] = true;
      auto extent = std::span<const unsigned char>(tables).subspan(
          extents.offset + j * extents.width, 24);
      auto sectors = little(extent, 0, 8), type = little(extent, 8, 4),
           target = little(extent, 12, 8), sourceIndex = little(extent, 20, 4);
      if (!sectors || sectors > INT64_MAX / sector || type > 1 || sourceIndex ||
          target > UINT64_MAX / sector)
        throw std::runtime_error("Unsupported super extent.");
      uint64_t size = sectors * sector, offset = target * sector;
      if (size > INT64_MAX - partition.size ||
          (type == 0 && (target < firstSector || offset > deviceSize ||
                         size > deviceSize - offset)) ||
          (type == 1 && target != 0))
        throw std::runtime_error("Invalid super extent range.");
      if (type == 0)
        physical.emplace_back(offset, offset + size);
      partition.size += size;
      partition.extents.push_back({offset, size, type == 1});
    }
    result.push_back(std::move(partition));
  }
  std::sort(physical.begin(), physical.end());
  for (size_t i = 1; i < physical.size(); ++i)
    if (physical[i].first < physical[i - 1].second)
      throw std::runtime_error("Overlapping physical super extents.");
  return result;
}
void readSuperPartition(
    const std::filesystem::path &source, const SuperPartition &partition,
    const std::function<bool(std::span<const unsigned char>)> &consume) {
  std::ifstream input(source, std::ios::binary);
  std::array<unsigned char, 65536> buffer{};
  for (const auto &extent : partition.extents) {
    if (!extent.zero) {
      input.clear();
      input.seekg(static_cast<std::streamoff>(extent.offset));
      if (!input)
        throw std::runtime_error("Invalid super partition offset.");
    } else
      buffer.fill(0);
    for (uint64_t remaining = extent.size; remaining;) {
      auto amount =
          static_cast<size_t>(std::min<uint64_t>(remaining, buffer.size()));
      if (!extent.zero &&
          !input.read(reinterpret_cast<char *>(buffer.data()), amount))
        throw std::runtime_error("Truncated super partition.");
      if (!consume(std::span<const unsigned char>(buffer.data(), amount)))
        return;
      remaining -= amount;
    }
  }
}
} // namespace unpacker
