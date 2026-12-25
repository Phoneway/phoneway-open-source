#pragma once
#include <filesystem>
#include <vector>
namespace whiteboard {
std::vector<std::vector<unsigned char>> renderPdfPages(const std::filesystem::path &path);
}
