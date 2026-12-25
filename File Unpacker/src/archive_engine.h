#pragma once
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace unpacker {
struct Entry {
  size_t index;
  std::wstring name;
  int64_t size;
  bool regular;
  bool encrypted;
  bool directory = false;
  bool partition = false;
  std::optional<uint64_t> sourceOffset{};
  std::wstring label{}, startAddress{};
};
struct ExtractOptions {
  bool preserveFolders = false;
  uint64_t maximumOutput = 64ull * 1024 * 1024 * 1024;
  std::function<void(std::wstring_view,bool)> entryComplete{};
};
class OperationControl {
public:
  void reset() {
    std::lock_guard lock(mutex_);
    paused_ = cancelled_ = false;
  }
  bool togglePause() {
    std::lock_guard lock(mutex_);
    if (cancelled_)
      return false;
    paused_ = !paused_;
    condition_.notify_all();
    return paused_;
  }
  bool paused() {
    std::lock_guard lock(mutex_);
    return paused_;
  }
  void cancel() {
    std::lock_guard lock(mutex_);
    cancelled_ = true;
    condition_.notify_all();
  }
  bool proceed() {
    std::unique_lock lock(mutex_);
    condition_.wait(lock, [&] { return !paused_ || cancelled_; });
    return !cancelled_;
  }

private:
  std::mutex mutex_;
  std::condition_variable condition_;
  bool paused_ = false, cancelled_ = false;
};
using Progress = std::function<bool(uint64_t)>;
std::wstring sourceSha256(const std::filesystem::path &source, const Progress &progress);
std::vector<Entry> list(const std::filesystem::path &source,
                        const std::string &password = {},
                        const Progress &progress = {});
std::vector<unsigned char> preview(const std::filesystem::path &source,
                                   size_t index,
                                   const std::string &password = {},
                                   const Progress &progress = {});
std::wstring safeName(std::wstring_view name);
size_t extract(const std::filesystem::path &source,
               const std::filesystem::path &destination,
               const std::vector<size_t> &selections,
               const std::string &password, const Progress &progress,
               ExtractOptions options = {});
size_t verifyIntegrity(const std::filesystem::path &source,
                       const std::string &password, const Progress &progress,
                       uint64_t maximumOutput);
} // namespace unpacker
