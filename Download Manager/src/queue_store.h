#pragma once
#include "download.h"
#include <vector>
namespace downloader {
struct QueueRecord {
    Task task;
    uint64_t dueUnixMilliseconds=0;
};
void saveQueue(const std::filesystem::path& path,const std::vector<QueueRecord>& records);
std::vector<QueueRecord> loadQueue(const std::filesystem::path& path);
}
