#include "sparse_image.h"
#include <zlib.h>
#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace unpacker {
namespace {
constexpr uint32_t Magic = 0xed26ff3a;
uint16_t le16(const unsigned char *bytes) {
    return static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
}
uint32_t le32(const unsigned char *bytes) {
    return bytes[0] | (static_cast<uint32_t>(bytes[1]) << 8) | (static_cast<uint32_t>(bytes[2]) << 16) |
           (static_cast<uint32_t>(bytes[3]) << 24);
}
void exact(std::istream &input, void *data, size_t length) {
    if (!input.read(static_cast<char *>(data), static_cast<std::streamsize>(length)))
        throw std::runtime_error("Truncated Android sparse image.");
}
void skip(std::istream &input, uint64_t length) {
    std::array<char, 4096> buffer{};
    while (length) {
        size_t count = static_cast<size_t>(std::min<uint64_t>(length, buffer.size()));
        exact(input, buffer.data(), count);
        length -= count;
    }
}
struct Header {
    SparseInfo info;
    uint16_t fileHeader, chunkHeader;
    uint32_t checksum;
};
Header header(std::istream &input, uint64_t fileSize) {
    std::array<unsigned char, 28> bytes{};
    exact(input, bytes.data(), bytes.size());
    if (le32(bytes.data()) != Magic || le16(bytes.data() + 4) != 1)
        throw std::runtime_error("Unsupported Android sparse image version.");
    Header result{{le32(bytes.data() + 12), le32(bytes.data() + 16), le32(bytes.data() + 20), 0},
                  le16(bytes.data() + 8),
                  le16(bytes.data() + 10),
                  le32(bytes.data() + 24)};
    if (result.fileHeader < 28 || result.chunkHeader < 12 || result.fileHeader > fileSize ||
        !result.info.blockSize || result.info.blockSize % 4 || !result.info.blocks || !result.info.chunks ||
        result.info.chunks > (fileSize - result.fileHeader) / result.chunkHeader)
        throw std::runtime_error("Invalid Android sparse image header.");
    result.info.expandedSize = static_cast<uint64_t>(result.info.blockSize) * result.info.blocks;
    if (result.info.expandedSize > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
        throw std::runtime_error("Android sparse image exceeds the supported size.");
    skip(input, result.fileHeader - 28);
    return result;
}
struct PreviewComplete {};
} // namespace
bool isSparseImage(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    std::array<unsigned char, 4> bytes{};
    return input.read(reinterpret_cast<char *>(bytes.data()), bytes.size()) && le32(bytes.data()) == Magic;
}
SparseInfo inspectSparse(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    return header(input, std::filesystem::file_size(path)).info;
}
void decodeSparse(const std::filesystem::path &path,
                  const std::function<void(std::span<const unsigned char>)> &consume) {
    std::ifstream input(path, std::ios::binary);
    auto h = header(input, std::filesystem::file_size(path));
    uint64_t blocks = 0;
    uLong checksum = crc32(0, nullptr, 0);
    std::array<unsigned char, 65536> buffer{};
    for (uint32_t i = 0; i < h.info.chunks; ++i) {
        std::array<unsigned char, 12> chunk{};
        exact(input, chunk.data(), chunk.size());
        skip(input, h.chunkHeader - 12);
        const uint16_t type = le16(chunk.data());
        const uint32_t count = le32(chunk.data() + 4), totalSize = le32(chunk.data() + 8);
        if (totalSize < h.chunkHeader || count > h.info.blocks - blocks)
            throw std::runtime_error("Invalid Android sparse chunk size.");
        const uint64_t length = static_cast<uint64_t>(count) * h.info.blockSize,
                       payload = totalSize - h.chunkHeader;
        if (type == 0xcac4) {
            if (count || payload != 4)
                throw std::runtime_error("Invalid sparse CRC chunk.");
            std::array<unsigned char, 4> crc{};
            exact(input, crc.data(), crc.size());
            if (le32(crc.data()) != checksum)
                throw std::runtime_error("Android sparse image CRC mismatch.");
            continue;
        }
        if (!count)
            throw std::runtime_error("Empty Android sparse data chunk.");
        if (type == 0xcac1) {
            if (payload != length)
                throw std::runtime_error("Invalid sparse RAW chunk.");
        } else if (type == 0xcac2) {
            if (payload != 4)
                throw std::runtime_error("Invalid sparse FILL chunk.");
            std::array<unsigned char, 4> fill{};
            exact(input, fill.data(), fill.size());
            for (size_t j = 0; j < buffer.size(); ++j)
                buffer[j] = fill[j % 4];
        } else if (type == 0xcac3) {
            if (payload != 0)
                throw std::runtime_error("Invalid sparse DONT_CARE chunk.");
            buffer.fill(0);
        } else
            throw std::runtime_error("Unknown Android sparse chunk type.");
        uint64_t remaining = length;
        while (remaining) {
            auto size = static_cast<size_t>(std::min<uint64_t>(remaining, buffer.size()));
            if (type == 0xcac1)
                exact(input, buffer.data(), size);
            checksum = crc32(checksum, buffer.data(), static_cast<uInt>(size));
            consume({buffer.data(), size});
            remaining -= size;
        }
        blocks += count;
    }
    if (blocks != h.info.blocks || input.peek() != std::char_traits<char>::eof())
        throw std::runtime_error("Android sparse image length or block count mismatch.");
    if (h.checksum && h.checksum != checksum)
        throw std::runtime_error("Android sparse image checksum mismatch.");
}
std::vector<unsigned char> sparsePreview(const std::filesystem::path &path) {
    std::vector<unsigned char> data;
    try {
        decodeSparse(path, [&](std::span<const unsigned char> bytes) {
            size_t count = std::min<size_t>(4096 - data.size(), bytes.size());
            data.insert(data.end(), bytes.begin(), bytes.begin() + count);
            if (data.size() == 4096)
                throw PreviewComplete{};
        });
    } catch (const PreviewComplete &) {
    }
    return data;
}
} // namespace unpacker
