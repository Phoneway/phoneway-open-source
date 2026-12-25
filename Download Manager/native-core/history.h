#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace phoneway_history {
std::vector<std::wstring> loadHistory(const std::filesystem::path &path);
void saveHistory(const std::filesystem::path &path,
                 const std::vector<std::wstring> &reports);
} // namespace phoneway_history
