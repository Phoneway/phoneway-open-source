#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "history.h"
#include <cstdint>
#include <fstream>
#include <stdexcept>

namespace phoneway_history {
namespace {
constexpr uint32_t maximumReports = 30, maximumCharacters = 32768;
constexpr uint32_t magic = 0x31485450;
template <class T> T read(std::istream &stream) {
  T value{};
  if (!stream.read(reinterpret_cast<char *>(&value), sizeof(value)))
    throw std::runtime_error("Truncated history.");
  return value;
}
template <class T> void write(std::ostream &stream, T value) {
  stream.write(reinterpret_cast<const char *>(&value), sizeof(value));
}
} // namespace
std::vector<std::wstring> loadHistory(const std::filesystem::path &path) {
  if (!std::filesystem::exists(path))
    return {};
  std::ifstream input(path, std::ios::binary);
  if (read<uint32_t>(input) != magic)
    throw std::runtime_error("Invalid history.");
  const auto count = read<uint32_t>(input);
  if (count > maximumReports)
    throw std::runtime_error("History exceeds its limit.");
  std::vector<std::wstring> reports;
  for (uint32_t i = 0; i < count; ++i) {
    const auto length = read<uint32_t>(input);
    if (!length || length > maximumCharacters)
      throw std::runtime_error("Invalid history record length.");
    std::wstring report(length, L'\0');
    if (!input.read(reinterpret_cast<char *>(report.data()),
                    length * sizeof(wchar_t)))
      throw std::runtime_error("Truncated history record.");
    reports.push_back(std::move(report));
  }
  if (input.peek() != EOF)
    throw std::runtime_error("Unexpected data in history.");
  return reports;
}
void saveHistory(const std::filesystem::path &path,
                 const std::vector<std::wstring> &reports) {
  if (reports.size() > maximumReports)
    throw std::runtime_error("Too many history records.");
  for (const auto &report : reports)
    if (report.empty() || report.size() > maximumCharacters)
      throw std::runtime_error("Invalid history record length.");
  std::filesystem::create_directories(path.parent_path());
  auto temporary = path;
  temporary += L".";
  temporary += std::to_wstring(GetCurrentProcessId()) + L"." +
               std::to_wstring(GetTickCount64()) + L".tmp";
  try {
    std::ofstream output(temporary,
                         std::ios::binary | std::ios::out | std::ios::trunc);
    write(output, magic);
    write(output, static_cast<uint32_t>(reports.size()));
    for (const auto &report : reports) {
      write(output, static_cast<uint32_t>(report.size()));
      output.write(reinterpret_cast<const char *>(report.data()),
                   report.size() * sizeof(wchar_t));
    }
    output.close();
    if (!output ||
        !MoveFileExW(temporary.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
      throw std::runtime_error("Unable to save history.");
  } catch (...) {
    DeleteFileW(temporary.c_str());
    throw;
  }
}
} // namespace phoneway_history
