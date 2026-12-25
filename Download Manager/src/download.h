#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace downloader {
enum class Action { Continue, Pause, Cancel };
enum class State { Completed, Paused, Cancelled, Failed };
struct Url {
  std::wstring host, target, filename;
  unsigned short port;
  bool secure;
};
struct Task {
  std::wstring url;
  std::filesystem::path destination, partial;
  std::wstring expectedHash, actualHash, etag, effectiveUrl;
  uint64_t received = 0;
  uint64_t limitBytesPerSecond = 0;
  bool ownsPartial = false;
  unsigned connections = 1;
};
struct Progress {
  uint64_t received = 0, total = 0;
  bool knownTotal = false;
  double bytesPerSecond = 0;
  std::wstring message;
};
struct Result {
  State state;
  std::wstring message;
};
using Callback = std::function<Action(const Progress &)>;
Url parseUrl(const std::wstring &address);
std::wstring sha256(const std::filesystem::path &file);
bool validHash(const std::wstring &hash);
void discardPartial(Task &task);
Result run(Task &task, const Callback &callback);
} // namespace downloader
