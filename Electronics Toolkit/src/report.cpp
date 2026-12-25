#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "report.h"
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace toolkit {
namespace {
constexpr int width = 1240, height = 1754;

struct Surface {
  HDC dc = nullptr;
  HBITMAP bitmap = nullptr;
  HFONT font = nullptr;
  HGDIOBJ oldBitmap = nullptr, oldFont = nullptr;
  void *pixels = nullptr;
  ~Surface() {
    if (oldFont)
      SelectObject(dc, oldFont);
    if (oldBitmap)
      SelectObject(dc, oldBitmap);
    if (font)
      DeleteObject(font);
    if (bitmap)
      DeleteObject(bitmap);
    if (dc)
      DeleteDC(dc);
  }
};

std::string grayPage(std::wstring_view text) {
  Surface surface;
  surface.dc = CreateCompatibleDC(nullptr);
  if (!surface.dc)
    throw std::runtime_error("Unable to allocate report display.");
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  surface.bitmap = CreateDIBSection(surface.dc, &info, DIB_RGB_COLORS, &surface.pixels, nullptr, 0);
  if (!surface.bitmap || !surface.pixels)
    throw std::runtime_error("Unable to allocate report bitmap.");
  surface.oldBitmap = SelectObject(surface.dc, surface.bitmap);
  surface.font = CreateFontW(-23, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
  if (!surface.font)
    throw std::runtime_error("Unable to create report font.");
  surface.oldFont = SelectObject(surface.dc, surface.font);
  RECT page{0, 0, width, height};
  FillRect(surface.dc, &page, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
  SetTextColor(surface.dc, RGB(18, 33, 50));
  SetBkMode(surface.dc, TRANSPARENT);
  RECT area{85, 85, width - 85, height - 85};
  if (DrawTextW(surface.dc, text.data(), static_cast<int>(text.size()), &area, DT_WORDBREAK | DT_NOPREFIX) == 0)
    throw std::runtime_error("Unable to draw the PDF page.");
  GdiFlush();
  std::string gray(static_cast<size_t>(width) * height, '\0');
  const auto *colors = static_cast<const unsigned char *>(surface.pixels);
  for (size_t i = 0; i < gray.size(); ++i)
    gray[i] = static_cast<char>((77u * colors[i * 4] + 150u * colors[i * 4 + 1] + 29u * colors[i * 4 + 2]) / 256u);
  return gray;
}

size_t fitPage(HDC dc, std::wstring_view text, size_t offset) {
  RECT area{85, 85, width - 85, height - 85};
  size_t low = offset + 1, high = text.size(), fit = offset;
  while (low <= high) {
    const size_t mid = low + (high - low) / 2;
    RECT measured = area;
    DrawTextW(dc, text.data() + offset, static_cast<int>(mid - offset), &measured, DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    if (measured.bottom <= area.bottom) {
      fit = mid;
      low = mid + 1;
    } else if (mid == 0) {
      break;
    } else {
      high = mid - 1;
    }
  }
  if (fit == offset)
    fit = std::min(text.size(), offset + 1);
  return fit;
}
} // namespace

std::string makePdfReport(std::wstring_view text) {
  if (text.empty() || text.size() > 32768)
    throw std::runtime_error("Invalid report text.");
  HDC measureDc = CreateCompatibleDC(nullptr);
  if (!measureDc)
    throw std::runtime_error("Unable to allocate report display.");
  HFONT font = CreateFontW(-23, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
  HGDIOBJ old = SelectObject(measureDc, font);
  std::vector<std::wstring> pages;
  for (size_t offset = 0; offset < text.size();) {
    const size_t fit = fitPage(measureDc, text, offset);
    pages.emplace_back(text.substr(offset, fit - offset));
    offset = fit;
  }
  SelectObject(measureDc, old);
  DeleteObject(font);
  DeleteDC(measureDc);

  std::vector<std::string> images;
  images.reserve(pages.size());
  for (const auto &page : pages)
    images.push_back(grayPage(page));

  std::vector<std::string> objects;
  objects.push_back("<< /Type /Catalog /Pages 2 0 R >>");
  std::string kids;
  const int pageCount = static_cast<int>(pages.size());
  for (int i = 0; i < pageCount; ++i) {
    if (i)
      kids += ' ';
    kids += std::to_string(3 + i * 3) + " 0 R";
  }
  objects.push_back("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pageCount) + " >>");
  for (int i = 0; i < pageCount; ++i) {
    const int pageObject = 3 + i * 3;
    const int contentObject = pageObject + 1;
    const int imageObject = pageObject + 2;
    const std::string name = "/Report" + std::to_string(i);
    const std::string contents = "q\n595 0 0 842 0 0 cm\n" + name + " Do\nQ\n";
    objects.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Resources << /XObject << " + name + " " +
                      std::to_string(imageObject) + " 0 R >> >> /Contents " + std::to_string(contentObject) + " 0 R >>");
    objects.push_back("<< /Length " + std::to_string(contents.size()) + " >>\nstream\n" + contents + "endstream");
    objects.push_back("<< /Type /XObject /Subtype /Image /Width " + std::to_string(width) + " /Height " + std::to_string(height) +
                      " /ColorSpace /DeviceGray /BitsPerComponent 8 /Length " + std::to_string(images[static_cast<size_t>(i)].size()) +
                      " >>\nstream\n" + images[static_cast<size_t>(i)] + "\nendstream");
  }
  std::string pdf = "%PDF-1.4\n";
  std::vector<size_t> offsets;
  for (size_t i = 0; i < objects.size(); ++i) {
    offsets.push_back(pdf.size());
    pdf += std::to_string(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
  }
  const auto xref = pdf.size();
  std::ostringstream table;
  table << "xref\n0 " << (objects.size() + 1) << "\n0000000000 65535 f \n";
  for (auto offset : offsets)
    table << std::setw(10) << std::setfill('0') << offset << " 00000 n \n";
  table << "trailer\n<< /Size " << (objects.size() + 1) << " /Root 1 0 R >>\nstartxref\n" << xref << "\n%%EOF\n";
  return pdf + table.str();
}
} // namespace toolkit
