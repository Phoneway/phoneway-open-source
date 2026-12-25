#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace unpacker {
struct PayloadOperation {
    uint32_t type=0;
    uint64_t dataOffset=0,dataLength=0,outputLength=0;
    std::vector<unsigned char> hash;
};
struct PayloadPartition {
    std::wstring name;
    uint64_t size=0,dataStart=0;
    uint32_t blockSize=0;
    std::vector<unsigned char> hash;
    std::vector<PayloadOperation> operations;
};
bool isAndroidPayload(const std::filesystem::path& source);
std::vector<PayloadPartition> inspectPayload(const std::filesystem::path& source);
void readPayloadPartition(const std::filesystem::path& source,const PayloadPartition& partition,
    const std::function<bool(std::span<const unsigned char>)>& consume);
}
