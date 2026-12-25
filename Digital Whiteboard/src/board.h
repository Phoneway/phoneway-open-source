#pragma once
#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <gdiplus.h>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace whiteboard {
constexpr float Width = 1800, Height = 1050;
struct Point {
  float x, y;
};
struct ImageAsset {
  std::vector<unsigned char> bytes;
  std::shared_ptr<Gdiplus::Bitmap> bitmap;
};
struct Stroke {
  uint32_t color;
  float width;
  std::vector<Point> points;
  bool clear = false;
  uint8_t opacity = 255;
  bool erase = false;
  std::wstring annotation;
  bool sticky = false;
  std::shared_ptr<ImageAsset> image;
  uint32_t replacementFor = UINT32_MAX;
  float rotation=0, boxWidth=0, boxHeight=0;
  int8_t layerAction=0;
};
enum class Pattern : uint8_t { Plain, Grid, Ruled, Dots, Isometric };
enum class Shape { Line, Arrow, Rectangle, Ellipse, Triangle };
struct Page {
  std::vector<Stroke> history, redo;
  uint32_t background = 0xffffff;
  Pattern pattern = Pattern::Plain;
};

std::vector<Point> shapePoints(Shape shape, Point start, Point end);
std::vector<unsigned char> captureImage(HDC source, RECT region);
double teachingCalculation(double left,double right,unsigned operation);

class Board {
public:
  Board();
  const Page &page() const;
  size_t index() const { return index_; }
  size_t pageCount() const { return pages_.size(); }
  void begin(uint32_t color, float width, Point point, uint8_t opacity = 255,
             bool erase = false);
  void append(Point point);
  void end() { active_ = false; }
  void undo();
  void redo();
  void clear();
  void addPage();
  void duplicatePage();
  void movePage(int direction);
  void setBackground(uint32_t color, Pattern pattern);
  void addShape(Shape shape, uint32_t color, float width, Point start,
                Point end);
  void addAnnotation(std::wstring text, uint32_t color, float textSize,
                     Point position, bool sticky);
  void insertImage(const std::filesystem::path &file, Point position,
                   float maxWidth, float maxHeight);
  void insertImageBytes(std::vector<unsigned char> bytes, Point position,
                        float maxWidth, float maxHeight);
  void setPage(size_t index);
  std::optional<size_t> hitVector(Point point, float tolerance = 16) const;
  const Stroke &visibleVector(size_t index) const;
  void transformVector(size_t index, Point translation, float scale,
                       float radians);
  void arrangeObject(size_t index,bool front);
  void addCompass(uint32_t color, float width, Point center, Point edge);
  void save(const std::filesystem::path &path) const;
  static Board load(const std::filesystem::path &path);
  void paint(Gdiplus::Graphics &graphics) const;
  void paintPageAt(size_t index, Gdiplus::Graphics &graphics) const;
  void exportPng(const std::filesystem::path &path) const;
  void exportPdf(const std::filesystem::path &path) const;

private:
  std::vector<Page> pages_;
  size_t index_ = 0;
  size_t storedPoints_ = 0, storedStrokes_ = 0;
  bool active_ = false;
  void clearRedo(Page &page);
};
} // namespace whiteboard
