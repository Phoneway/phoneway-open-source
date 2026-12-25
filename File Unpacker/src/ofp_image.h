#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace unpacker {
bool isOfp(const std::filesystem::path &source);
bool isZipWrappedOfp(const std::filesystem::path &source);

bool isOps(const std::filesystem::path& source);
struct OfpLayout {
  uint64_t pageSize, manifestOffset, manifestLength;
  std::wstring packageId{};
  std::wstring format{};
};
OfpLayout inspectOfpLayout(const std::filesystem::path& source);
struct OfpKey;
enum class OfpDecode { Raw, AesPrefix, AesFull, OpsFull };
struct OfpPartition {
  std::wstring name, label, startAddress;
  uint64_t offset = 0;
  uint64_t size = 0;
  uint64_t encryptedBytes = 0;
  std::array<unsigned char, 32> sha256{};
  std::array<unsigned char, 16> md5{};
  OfpDecode decode = OfpDecode::Raw;
  bool hasSha256 = false;
  bool hasMd5 = false;
  bool strictHash = false;
  uint64_t hashPage = 0;
};
struct OfpPackage {
  std::vector<OfpPartition> partitions;
  std::shared_ptr<const OfpKey> credential;
};

// Native Qualcomm OFP, MediaTek OFP and OPS containers. Encrypted manifests
// are opened with a supplied qc:<key>:<iv> credential or the built-in key sets.
OfpPackage inspectOfpQc(const std::filesystem::path &source,
                       const std::string &credential);
void readOfpPartition(
    const std::filesystem::path &source, const OfpPartition &partition,
    const std::shared_ptr<const OfpKey> &credential,
    const std::function<bool(std::span<const unsigned char>)> &consume);
} // namespace unpacker
