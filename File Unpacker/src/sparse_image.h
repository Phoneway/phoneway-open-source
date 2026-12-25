#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <vector>

namespace unpacker {
struct SparseInfo {
    uint32_t blockSize, blocks, chunks;
    uint64_t expandedSize;
};
bool isSparseImage(const std::filesystem::path &path);
SparseInfo inspectSparse(const std::filesystem::path &path);
void decodeSparse(const std::filesystem::path &path,
                  const std::function<void(std::span<const unsigned char>)> &consume);
std::vector<unsigned char> sparsePreview(const std::filesystem::path &path);
} // namespace unpacker
