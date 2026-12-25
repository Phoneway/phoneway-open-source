#define NOMINMAX
#include "board.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <list>
#include <locale>
#include <memory>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>

namespace whiteboard {
namespace fs = std::filesystem;
using namespace Gdiplus;
namespace {
constexpr size_t MaxPages = 100, MaxStrokes = 100000, MaxPoints = 5000000;
constexpr uint64_t MaxFile = 256ull * 1024 * 1024;
constexpr char Magic[] = "PWB6";
constexpr size_t MaxImage = 16 * 1024 * 1024, MaxImages = 128 * 1024 * 1024;
bool valid(Point p) {
  return std::isfinite(p.x) && std::isfinite(p.y) && p.x >= 0 && p.x <= Width &&
         p.y >= 0 && p.y <= Height;
}
bool validWidth(float width) {
  return std::isfinite(width) && width >= 2 && width <= 200;
}
size_t visibleStart(const Page &page) {
  for (size_t i = page.history.size(); i > 0; --i)
    if (page.history[i - 1].clear)
      return i;
  return 0;
}

std::vector<const Stroke *> visibleVectors(const Page &page) {
  const auto first = visibleStart(page);
  std::vector<const Stroke *> strokes(page.history.size(), nullptr);
  for (size_t i = first; i < page.history.size(); ++i) {
    const auto &stroke = page.history[i];
    if (stroke.replacementFor == UINT32_MAX)
      strokes[i] = &stroke;
    else if (stroke.replacementFor >= first && stroke.replacementFor < i)
      strokes[stroke.replacementFor] = &stroke;
  }
  return strokes;
}
std::vector<size_t> visibleOrder(const Page& page){
  auto first=visibleStart(page);
  std::list<size_t> order;
  std::vector<std::list<size_t>::iterator> positions(page.history.size());
  for(size_t i=first;i<page.history.size();++i){
    auto& stroke=page.history[i];
    if(stroke.replacementFor==UINT32_MAX){order.push_back(i);positions[i]=std::prev(order.end());}
    else if(stroke.replacementFor>=first&&stroke.replacementFor<i&&stroke.layerAction!=0){
      order.splice(stroke.layerAction>0?order.end():order.begin(),order,positions[stroke.replacementFor]);
    }
  }
  return {order.begin(),order.end()};
}
bool editable(const Stroke &stroke) {
  return !stroke.clear && !stroke.erase && !stroke.points.empty();
}
RectF objectBounds(const Stroke& stroke) {
  auto p=stroke.points.front();
  if(stroke.image){
    auto end=stroke.points.back();return {p.x,p.y,end.x-p.x,end.y-p.y};
  }
  return {p.x,p.y,stroke.boxWidth>0?stroke.boxWidth:std::min(stroke.sticky?360.0f:650.0f,Width-p.x),
      stroke.boxHeight>0?stroke.boxHeight:std::min(stroke.sticky?185.0f:450.0f,Height-p.y)};
}
Point centerOf(const RectF& area){return {area.X+area.Width/2,area.Y+area.Height/2};}
Point rotateAround(Point point,Point center,float angle){
  auto x=point.x-center.x,y=point.y-center.y;
  return {center.x+x*std::cos(angle)-y*std::sin(angle),center.y+x*std::sin(angle)+y*std::cos(angle)};
}
bool objectFits(const RectF& area,float rotation){
  if(!std::isfinite(area.Width)||!std::isfinite(area.Height)||area.Width<=0||area.Height<=0)return false;
  auto center=centerOf(area);
  for(Point point: {Point{area.X,area.Y},Point{area.GetRight(),area.Y},Point{area.GetRight(),area.GetBottom()},Point{area.X,area.GetBottom()}})
    if(!valid(rotateAround(point,center,rotation)))return false;
  return true;
}
GraphicsState beginObject(Graphics& graphics,const RectF& area,float rotation){
  auto saved=graphics.Save();
  auto center=centerOf(area);
  graphics.TranslateTransform(center.x,center.y);
  graphics.RotateTransform(rotation*180/std::numbers::pi_v<float>);
  graphics.TranslateTransform(-center.x,-center.y);
  return saved;
}
float distanceToSegment(Point p, Point a, Point b) {
  float dx = b.x - a.x, dy = b.y - a.y;
  float length = dx * dx + dy * dy;
  float t = length > 0
                ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length,
                             0.0f, 1.0f)
                : 0;
  return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}
void atomicWrite(const fs::path &path, const std::string &data) {
  fs::path temp;
  HANDLE handle = INVALID_HANDLE_VALUE;
  for (int attempt = 0; attempt < 32; ++attempt) {
    temp = path.parent_path() /
           (L".phoneway-board-" + std::to_wstring(GetCurrentProcessId()) +
            L"-" + std::to_wstring(GetTickCount64()) + L"-" +
            std::to_wstring(attempt) + L".tmp");
    handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE)
      break;
    if (GetLastError() != ERROR_FILE_EXISTS &&
        GetLastError() != ERROR_ALREADY_EXISTS)
      break;
  }
  if (handle == INVALID_HANDLE_VALUE)
    throw std::runtime_error("Unable to create the output file.");
  bool success = true;
  size_t offset = 0;
  while (offset < data.size()) {
    DWORD written = 0;
    DWORD count =
        static_cast<DWORD>(std::min<size_t>(65536, data.size() - offset));
    if (!WriteFile(handle, data.data() + offset, count, &written, nullptr) ||
        written != count) {
      success = false;
      break;
    }
    offset += written;
  }
  if (success)
    success = FlushFileBuffers(handle) != 0;
  CloseHandle(handle);
  if (success)
    success =
        MoveFileExW(temp.c_str(), path.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
  if (!success) {
    DeleteFileW(temp.c_str());
    throw std::runtime_error(
        "Unable to save the file. Check disk space and file permissions.");
  }
}

template <typename T> void write(std::ostream &out, T value) {
  out.write(reinterpret_cast<const char *>(&value), sizeof(value));
}
template <typename T> T read(std::istream &in) {
  T value{};
  if (!in.read(reinterpret_cast<char *>(&value), sizeof(value)))
    throw std::runtime_error("The whiteboard document is incomplete.");
  return value;
}
std::shared_ptr<ImageAsset> decodeImage(std::vector<unsigned char> bytes) {
  if (bytes.empty() || bytes.size() > MaxImage)
    throw std::runtime_error("Image exceeds the 16 MiB input limit.");
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
  if (!memory)
    throw std::runtime_error("Unable to allocate image data.");
  void *data = GlobalLock(memory);
  if (!data) {
    GlobalFree(memory);
    throw std::runtime_error("Unable to read image data.");
  }
  std::memcpy(data, bytes.data(), bytes.size());
  GlobalUnlock(memory);
  IStream *raw = nullptr;
  if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &raw))) {
    GlobalFree(memory);
    throw std::runtime_error("Unable to open image data.");
  }
  auto release = [](IStream *stream) { stream->Release(); };
  std::unique_ptr<IStream, decltype(release)> stream(raw, release);
  Bitmap original(stream.get());
  auto width = original.GetWidth(), height = original.GetHeight();
  if (original.GetLastStatus() != Ok || !width || !height || width > 8192 ||
      height > 8192 || static_cast<uint64_t>(width) * height > 16000000)
    throw std::runtime_error("Unsupported or oversized image.");
  auto bitmap = std::make_shared<Bitmap>(
      static_cast<INT>(width), static_cast<INT>(height), PixelFormat32bppARGB);
  Graphics graphics(bitmap.get());
  graphics.SetCompositingMode(CompositingModeSourceCopy);
  if (graphics.DrawImage(&original, 0, 0, static_cast<INT>(width),
                         static_cast<INT>(height)) != Ok)
    throw std::runtime_error("Image decoding failed.");
  return std::make_shared<ImageAsset>(
      ImageAsset{std::move(bytes), std::move(bitmap)});
}
void paintBackground(Graphics &graphics, const Page &page) {
  SolidBrush background(Color(0xff000000u | page.background));
  graphics.FillRectangle(&background, 0.0f, 0.0f, Width, Height);
  if (page.pattern != Pattern::Plain) {
    const unsigned light = ((page.background >> 16) & 255) +
                           ((page.background >> 8) & 255) +
                           (page.background & 255);
    Pen grid(light > 384 ? Color(55, 60, 85, 110) : Color(75, 225, 235, 245),
             1.0f);
    if (page.pattern == Pattern::Dots) {
      SolidBrush dot(light > 384 ? Color(125,60,85,110) : Color(145,225,235,245));
      for (float y=35; y<Height; y+=35)
        for (float x=35; x<Width; x+=35)
          graphics.FillEllipse(&dot,x-2,y-2,4.0f,4.0f);
      return;
    }
    if (page.pattern == Pattern::Isometric) {
      constexpr float pitch=35.0f;
      const float rise=pitch/std::sqrt(3.0f);
      const float dy=Width/std::sqrt(3.0f);
      for (float x=pitch; x<Width; x+=pitch)
        graphics.DrawLine(&grid,x,0.0f,x,Height);
      for (float y=-2*std::ceil(dy/(2*rise))*rise; y<=Height+dy; y+=2*rise) {
        graphics.DrawLine(&grid,0.0f,y,Width,y-dy);
        graphics.DrawLine(&grid,0.0f,y,Width,y+dy);
      }
      return;
    }
    for (float y = 35; y < Height; y += 35)
      graphics.DrawLine(&grid, 0.0f, y, Width, y);
    if (page.pattern == Pattern::Grid)
      for (float x = 35; x < Width; x += 35)
        graphics.DrawLine(&grid, x, 0.0f, x, Height);
  }
}
void paintPage(Graphics &graphics, const Page &page) {
  paintBackground(graphics, page);
  graphics.SetSmoothingMode(SmoothingModeAntiAlias);
  const auto records=visibleVectors(page);
  for(auto index:visibleOrder(page)){
    const auto& stroke=*records[index];
    if (stroke.points.empty())
      continue;
    if (stroke.image) {
      auto bounds=objectBounds(stroke);
      auto saved=beginObject(graphics,bounds,stroke.rotation);
      graphics.DrawImage(stroke.image->bitmap.get(),bounds);
      graphics.Restore(saved);
      continue;
    }
    Color color((static_cast<uint32_t>(stroke.opacity) << 24) | stroke.color);
    if (!stroke.annotation.empty()) {
      auto bounds=objectBounds(stroke);
      auto point=stroke.points.front();
      float width=bounds.Width,height=bounds.Height;
      if(width<=0||height<=0)continue;
      auto saved=beginObject(graphics,bounds,stroke.rotation);
      if (stroke.sticky) {
        SolidBrush note(Color(255, 255, 239, 163));
        graphics.FillRectangle(&note, point.x, point.y, width, height);
      }
      FontFamily family(L"Segoe UI");
      Font font(&family, stroke.width, FontStyleRegular, UnitPixel);
      SolidBrush brush(stroke.sticky ? Color(255, 25, 37, 49) : color);
      RectF area(
          point.x + (stroke.sticky ? 12 : 0), point.y + (stroke.sticky ? 8 : 0),
          width - (stroke.sticky ? 24 : 0), height - (stroke.sticky ? 16 : 0));
      graphics.DrawString(stroke.annotation.c_str(),
                          static_cast<INT>(stroke.annotation.size()), &font,
                          area, nullptr, &brush);
      graphics.Restore(saved);
      continue;
    }
    Pen pen(color, stroke.width);
    pen.SetStartCap(LineCapRound);
    pen.SetEndCap(LineCapRound);
    pen.SetLineJoin(LineJoinRound);
    if (stroke.erase) {
      GraphicsPath region;
      auto p = stroke.points.front();
      if (stroke.points.size() == 1)
        region.AddEllipse(p.x - stroke.width / 2, p.y - stroke.width / 2,
                          stroke.width, stroke.width);
      else {
        std::vector<PointF> points;
        for (auto point : stroke.points)
          points.emplace_back(point.x, point.y);
        region.AddLines(points.data(), static_cast<INT>(points.size()));
        region.Widen(&pen);
      }
      auto state = graphics.Save();
      graphics.SetClip(&region, CombineModeIntersect);
      paintBackground(graphics, page);
      graphics.Restore(state);
      continue;
    }
    if (stroke.points.size() == 1) {
      SolidBrush brush(color);
      auto p = stroke.points.front();
      graphics.FillEllipse(&brush, p.x - stroke.width / 2,
                           p.y - stroke.width / 2, stroke.width, stroke.width);
    } else {
      std::vector<PointF> points;
      points.reserve(stroke.points.size());
      for (auto p : stroke.points)
        points.emplace_back(p.x, p.y);
      graphics.DrawLines(&pen, points.data(), static_cast<INT>(points.size()));
    }
  }
}
std::string pdfPage(const Page &page) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::fixed << std::setprecision(4) << "1 J 1 j\n";
  out << ((page.background >> 16) & 255) / 255.0 << ' '
      << ((page.background >> 8) & 255) / 255.0 << ' '
      << (page.background & 255) / 255.0 << " rg\n0 0 1800 1050 re f\n";
  const auto records=visibleVectors(page);
  for(auto index:visibleOrder(page)){
    const auto& stroke=*records[index];
    if (stroke.points.empty())
      continue;
    double r = ((stroke.color >> 16) & 255) / 255.,
           g = ((stroke.color >> 8) & 255) / 255.,
           b = (stroke.color & 255) / 255.;
    out << r << ' ' << g << ' ' << b << " RG\n" << stroke.width << " w\n";
    auto point = stroke.points.front();
    out << point.x << ' ' << Height - point.y << " m\n";
    if (stroke.points.size() == 1)
      out << point.x + .001 << ' ' << Height - point.y << " l\n";
    else
      for (size_t j = 1; j < stroke.points.size(); ++j)
        out << stroke.points[j].x << ' ' << Height - stroke.points[j].y
            << " l\n";
    out << "S\n";
  }
  return out.str();
}

std::string encode(Bitmap &bitmap, const CLSID &format,
                   EncoderParameters *parameters = nullptr) {
  IStream *raw = nullptr;
  if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &raw)))
    throw std::runtime_error("Unable to allocate image output.");
  auto release = [](IStream *stream) { stream->Release(); };
  std::unique_ptr<IStream, decltype(release)> stream(raw, release);
  if (bitmap.Save(stream.get(), &format, parameters) != Ok)
    throw std::runtime_error("Image export failed.");
  STATSTG info{};
  if (FAILED(stream->Stat(&info, STATFLAG_NONAME)) ||
      info.cbSize.QuadPart > MaxFile)
    throw std::runtime_error("Invalid image output size.");
  LARGE_INTEGER start{};
  if (FAILED(stream->Seek(start, STREAM_SEEK_SET, nullptr)))
    throw std::runtime_error("Unable to read image output.");
  std::string bytes(static_cast<size_t>(info.cbSize.QuadPart), '\0');
  ULONG count = 0;
  if (FAILED(stream->Read(bytes.data(), static_cast<ULONG>(bytes.size()),
                          &count)) ||
      count != bytes.size())
    throw std::runtime_error("Unable to read image output.");
  return bytes;
}
std::string renderPdfImage(const Page &page) {
  Bitmap bitmap(static_cast<INT>(Width), static_cast<INT>(Height),
                PixelFormat24bppRGB);
  Graphics graphics(&bitmap);
  paintPage(graphics, page);
  const CLSID jpeg = {0x557cf401,
                      0x1a04,
                      0x11d3,
                      {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
  ULONG quality = 95;
  EncoderParameters parameters{};
  parameters.Count = 1;
  parameters.Parameter[0] = {EncoderQuality, 1, EncoderParameterValueTypeLong,
                             &quality};
  return encode(bitmap, jpeg, &parameters);
}
} // namespace

std::vector<unsigned char> captureImage(HDC source, RECT region) {
  const auto sourceWidth=region.right-region.left,sourceHeight=region.bottom-region.top;
  if(!source||sourceWidth<=0||sourceHeight<=0)throw std::runtime_error("Invalid screen capture region.");
  // Preserve the monitor's aspect ratio within the whiteboard canvas.
  const double scale=std::min({1.0,static_cast<double>(Width)/sourceWidth,static_cast<double>(Height)/sourceHeight});
  int width=std::max(1,static_cast<int>(sourceWidth*scale)),height=std::max(1,static_cast<int>(sourceHeight*scale));
  Bitmap bitmap(width,height,PixelFormat24bppRGB);
  if(bitmap.GetLastStatus()!=Ok)throw std::runtime_error("Unable to allocate screen image.");
  Graphics graphics(&bitmap);
  HDC destination=graphics.GetHDC();
  if(!destination)throw std::runtime_error("Unable to access capture surface.");
  SetStretchBltMode(destination,HALFTONE);
  SetBrushOrgEx(destination,0,0,nullptr);
  BOOL copied=StretchBlt(destination,0,0,width,height,source,region.left,region.top,sourceWidth,sourceHeight,SRCCOPY|CAPTUREBLT);
  graphics.ReleaseHDC(destination);
  if(!copied)throw std::runtime_error("Screen capture failed.");
  // Use the same PNG encoder as ordinary whiteboard exports.
  const CLSID pngEncoder={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
  auto bytes=encode(bitmap,pngEncoder);
  return {bytes.begin(),bytes.end()};
}
double teachingCalculation(double left,double right,unsigned operation){
  if(!std::isfinite(left)||!std::isfinite(right)||operation>3||(operation==3&&right==0))
    throw std::runtime_error("Enter valid finite numbers and avoid division by zero.");
  double result=operation==0?left+right:operation==1?left-right:operation==2?left*right:left/right;
  if(!std::isfinite(result))throw std::runtime_error("Calculation result is outside the supported range.");
  return result;
}
std::vector<Point> shapePoints(Shape shape, Point start, Point end) {
  if (!valid(start) || !valid(end))
    throw std::runtime_error("Invalid shape coordinate.");
  if (shape == Shape::Line)
    return {start, end};
  if (shape == Shape::Rectangle)
    return {start, {end.x, start.y}, end, {start.x, end.y}, start};
  if (shape == Shape::Triangle)
    return {{(start.x + end.x) / 2, start.y},
            {end.x, end.y},
            {start.x, end.y},
            {(start.x + end.x) / 2, start.y}};
  if (shape == Shape::Ellipse) {
    std::vector<Point> points;
    for (int i = 0; i <= 64; ++i) {
      float angle = 2 * std::numbers::pi_v<float> * i / 64;
      points.push_back(
          {std::clamp((start.x + end.x) / 2 +
                          std::abs(end.x - start.x) / 2 * std::cos(angle),
                      0.0f, Width),
           std::clamp((start.y + end.y) / 2 +
                          std::abs(end.y - start.y) / 2 * std::sin(angle),
                      0.0f, Height)});
    }
    return points;
  }
  const float dx = end.x - start.x, dy = end.y - start.y,
              length = std::hypot(dx, dy);
  if (length < 1)
    return {start, end};
  const float arrow = std::min(45.0f, length * .35f), ux = dx / length,
              uy = dy / length;
  return {start,
          end,
          {std::clamp(end.x - arrow * (ux + .45f * uy), 0.0f, Width),
           std::clamp(end.y - arrow * (uy - .45f * ux), 0.0f, Height)},
          end,
          {std::clamp(end.x - arrow * (ux - .45f * uy), 0.0f, Width),
           std::clamp(end.y - arrow * (uy + .45f * ux), 0.0f, Height)}};
}

Board::Board() : pages_(1) {}
const Page &Board::page() const { return pages_.at(index_); }
void Board::begin(uint32_t color, float width, Point point, uint8_t opacity,
                  bool erase) {
  if (!valid(point) || !validWidth(width) || color > 0xffffff || !opacity)
    throw std::runtime_error("Invalid pen stroke.");
  auto &selected = pages_[index_];
  clearRedo(selected);
  if (storedStrokes_ >= MaxStrokes || storedPoints_ >= MaxPoints)
    throw std::runtime_error("The page has reached its stroke limit.");
  selected.history.push_back({color, width, {point}, false, opacity, erase});
  ++storedStrokes_;
  ++storedPoints_;
  active_ = true;
}
void Board::append(Point point) {
  if (!active_ || !valid(point))
    return;
  auto &points = pages_[index_].history.back().points;
  if (storedPoints_ >= MaxPoints)
    throw std::runtime_error("The stroke has reached its point limit.");
  if (points.back().x != point.x || points.back().y != point.y) {
    points.push_back(point);
    ++storedPoints_;
  }
}
void Board::clearRedo(Page &page) {
  for (const auto &stroke : page.redo)
    storedPoints_ -= stroke.points.size();
  storedStrokes_ -= page.redo.size();
  page.redo.clear();
}
void Board::undo() {
  end();
  auto &selected = pages_[index_];
  if (!selected.history.empty()) {
    selected.redo.push_back(std::move(selected.history.back()));
    selected.history.pop_back();
  }
}
void Board::redo() {
  end();
  auto &selected = pages_[index_];
  if (!selected.redo.empty()) {
    selected.history.push_back(std::move(selected.redo.back()));
    selected.redo.pop_back();
  }
}
void Board::clear() {
  end();
  auto &selected = pages_[index_];
  clearRedo(selected);
  if (storedStrokes_ >= MaxStrokes)
    throw std::runtime_error("The page has reached its stroke limit.");
  selected.history.push_back({0, 0, {}, true});
  ++storedStrokes_;
}
void Board::addPage() {
  end();
  if (pages_.size() >= MaxPages)
    throw std::runtime_error("The document has reached its page limit.");
  pages_.emplace_back();
  index_ = pages_.size() - 1;
}
void Board::setPage(size_t index) {
  end();
  if (index >= pages_.size())
    throw std::runtime_error("Invalid page number.");
  index_ = index;
}
void Board::duplicatePage() {
  end();
  if (pages_.size() >= MaxPages)
    throw std::runtime_error("The document has reached its page limit.");
  size_t points = 0;
  for (const auto &stroke : page().history)
    points += stroke.points.size();
  const auto strokes = page().history.size();
  if (points > MaxPoints - storedPoints_ ||
      strokes > MaxStrokes - storedStrokes_)
    throw std::runtime_error("The document has reached its drawing limit.");
  Page copy = page();
  copy.redo.clear();
  pages_.insert(pages_.begin() + index_ + 1, std::move(copy));
  ++index_;
  storedPoints_ += points;
  storedStrokes_ += strokes;
}
void Board::movePage(int direction) {
  end();
  if ((direction == -1 && index_ > 0) ||
      (direction == 1 && index_ + 1 < pages_.size())) {
    size_t target =
        static_cast<size_t>(static_cast<ptrdiff_t>(index_) + direction);
    std::swap(pages_[index_], pages_[target]);
    index_ = target;
  } else
    throw std::runtime_error("Page cannot be moved further.");
}
void Board::setBackground(uint32_t color, Pattern pattern) {
  if (color > 0xffffff || pattern > Pattern::Isometric)
    throw std::runtime_error("Invalid page background.");
  pages_[index_].background = color;
  pages_[index_].pattern = pattern;
}
void Board::addShape(Shape shape, uint32_t color, float width, Point start,
                     Point finish) {
  auto points = shapePoints(shape, start, finish);
  begin(color, width, points.front());
  for (size_t i = 1; i < points.size(); ++i)
    append(points[i]);
  end();
}
void Board::addAnnotation(std::wstring text, uint32_t color, float textSize,
                          Point position, bool sticky) {
  if (text.empty() || text.size() > 1024)
    throw std::runtime_error("Enter annotation text (up to 1,024 characters).");
  begin(color, textSize, position);
  auto &stroke = pages_[index_].history.back();
  stroke.annotation = std::move(text);
  stroke.sticky = sticky;
  end();
}
void Board::insertImage(const fs::path &file, Point position, float maxWidth,
                        float maxHeight) {
  auto size = fs::file_size(file);
  if (!size || size > MaxImage)
    throw std::runtime_error("Image exceeds the input limit.");
  std::ifstream input(file, std::ios::binary);
  std::vector<unsigned char> bytes(static_cast<size_t>(size));
  if (!input.read(reinterpret_cast<char *>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size())))
    throw std::runtime_error("Unable to read the image.");
  insertImageBytes(std::move(bytes), position, maxWidth, maxHeight);
}
void Board::insertImageBytes(std::vector<unsigned char> bytes, Point position,
                             float maxWidth, float maxHeight) {
  if (!valid(position) || !std::isfinite(maxWidth) ||
      !std::isfinite(maxHeight) || maxWidth <= 0 || maxHeight <= 0)
    throw std::runtime_error("Invalid image placement.");
  size_t existing = 0;
  for (const auto &page : pages_)
    for (const auto &stroke : page.history)
      if (stroke.image && stroke.replacementFor==UINT32_MAX)
        existing += stroke.image->bytes.size();
  if (existing > MaxImages || bytes.size() > MaxImages - existing)
    throw std::runtime_error("Document image storage limit reached.");
  auto asset = decodeImage(std::move(bytes));
  float width = static_cast<float>(asset->bitmap->GetWidth()),
        height = static_cast<float>(asset->bitmap->GetHeight());
  float scale =
      std::min({maxWidth / width, maxHeight / height,
                (Width - position.x) / width, (Height - position.y) / height});
  if (scale <= 0)
    throw std::runtime_error("Image does not fit inside the page.");
  Point finish{std::min(Width, position.x + width * scale),
               std::min(Height, position.y + height * scale)};
  if (finish.x <= position.x || finish.y <= position.y)
    throw std::runtime_error("Image placement is too small.");
  begin(0, 2, position);
  append(finish);
  pages_[index_].history.back().image = std::move(asset);
  end();
}
std::optional<size_t> Board::hitVector(Point point, float tolerance) const {
  if (!valid(point) || !std::isfinite(tolerance) || tolerance < 0)
    return {};
  const auto records = visibleVectors(page());
  auto order=visibleOrder(page());
  for(auto it=order.rbegin();it!=order.rend();++it){
    const auto* stroke=records[*it];
    if (!stroke || !editable(*stroke))
      continue;
    if(stroke->image||!stroke->annotation.empty()){
      auto bounds=objectBounds(*stroke);
      auto local=rotateAround(point,centerOf(bounds),-stroke->rotation);
      if(bounds.Contains(local.x,local.y))return *it;
      continue;
    }
    const auto &points = stroke->points;
    const float limit = tolerance + stroke->width / 2;
    if (distanceToSegment(point, points.front(), points.front()) <= limit)
      return *it;
    for (size_t j = 1; j < points.size(); ++j)
      if (distanceToSegment(point, points[j - 1], points[j]) <= limit)
        return *it;
  }
  return {};
}
const Stroke &Board::visibleVector(size_t index) const {
  const auto records = visibleVectors(page());
  if (index >= records.size() || !records[index] || !editable(*records[index]))
    throw std::runtime_error("Select a visible drawing, image or annotation.");
  return *records[index];
}
void Board::transformVector(size_t index, Point translation, float scale,
                            float radians) {
  end();
  if (!std::isfinite(translation.x) || !std::isfinite(translation.y) ||
      !std::isfinite(scale) || scale <= 0 || !std::isfinite(radians))
    throw std::runtime_error("Invalid object transformation.");
  Stroke replacement = visibleVector(index);
  if(replacement.image||!replacement.annotation.empty()){
    auto area=objectBounds(replacement);
    auto center=centerOf(area);
    center.x+=translation.x;center.y+=translation.y;
    float width=area.Width*scale,height=area.Height*scale;
    RectF transformed(center.x-width/2,center.y-height/2,width,height);
    replacement.rotation=std::remainder(replacement.rotation+radians,2*std::numbers::pi_v<float>);
    if(!objectFits(transformed,replacement.rotation)||
       !valid({transformed.X,transformed.Y})||!valid({transformed.GetRight(),transformed.GetBottom()}))
      throw std::runtime_error("Object would extend outside the page.");
    replacement.points.front()={transformed.X,transformed.Y};
    if(replacement.image)replacement.points.back()={transformed.GetRight(),transformed.GetBottom()};
    else{
      replacement.boxWidth=width;replacement.boxHeight=height;
      if(replacement.sticky&&(width<=24||height<=16))throw std::runtime_error("Sticky note is too small.");
    }
  } else {
  float left = Width, right = 0, top = Height, bottom = 0;
  for (auto p : replacement.points) {
    left = std::min(left, p.x);
    right = std::max(right, p.x);
    top = std::min(top, p.y);
    bottom = std::max(bottom, p.y);
  }
  Point center{(left + right) / 2, (top + bottom) / 2};
  float cosine = std::cos(radians), sine = std::sin(radians);
  for (auto &point : replacement.points) {
    float x = (point.x - center.x) * scale, y = (point.y - center.y) * scale;
    point = {center.x + x * cosine - y * sine + translation.x,
             center.y + x * sine + y * cosine + translation.y};
    if (!valid(point))
      throw std::runtime_error("Object would extend outside the page.");
  }
  }
  replacement.width = std::clamp(replacement.width * scale, 2.0f, 200.0f);
  replacement.replacementFor = static_cast<uint32_t>(index);
  replacement.layerAction=0;
  auto &selected = pages_[index_];
  if (storedStrokes_ >= MaxStrokes ||
      replacement.points.size() > MaxPoints - storedPoints_)
    throw std::runtime_error("The document has reached its object limit.");
  clearRedo(selected);
  selected.history.push_back(std::move(replacement));
  ++storedStrokes_;
  storedPoints_ += selected.history.back().points.size();
}
void Board::arrangeObject(size_t index,bool front){
  end();
  Stroke replacement=visibleVector(index);
  replacement.replacementFor=static_cast<uint32_t>(index);
  replacement.layerAction=front?1:-1;
  if(storedStrokes_>=MaxStrokes||replacement.points.size()>MaxPoints-storedPoints_)
    throw std::runtime_error("The document has reached its object limit.");
  auto& selected=pages_[index_];clearRedo(selected);
  storedPoints_+=replacement.points.size();++storedStrokes_;
  selected.history.push_back(std::move(replacement));
}
void Board::addCompass(uint32_t color, float width, Point center, Point edge) {
  if (!valid(center) || !valid(edge))
    throw std::runtime_error("Invalid circle coordinate.");
  float radius = std::hypot(edge.x - center.x, edge.y - center.y);
  if (radius < 1 || center.x - radius < 0 || center.x + radius > Width ||
      center.y - radius < 0 || center.y + radius > Height)
    throw std::runtime_error("The compass circle must fit inside the page.");
  addShape(Shape::Ellipse, color, width, {center.x - radius, center.y - radius},
           {center.x + radius, center.y + radius});
}
void Board::save(const fs::path &path) const {
  std::ostringstream out(std::ios::binary);
  out.write(Magic, 4);
  write<uint32_t>(out, static_cast<uint32_t>(pages_.size()));
  write<uint32_t>(out, static_cast<uint32_t>(index_));
  size_t totalPoints = 0, totalStrokes = 0, totalImageBytes = 0;
  for (const auto &page : pages_) {
    write<uint32_t>(out, page.background);
    write<uint8_t>(out, static_cast<uint8_t>(page.pattern));
    write<uint32_t>(out, static_cast<uint32_t>(page.history.size()));
    for (const auto &stroke : page.history) {
      totalPoints += stroke.points.size();
      ++totalStrokes;
      if (totalPoints > MaxPoints || totalStrokes > MaxStrokes)
        throw std::runtime_error("The document exceeds its storage limit.");
      write<uint8_t>(out, stroke.clear ? 1 : 0);
      write<uint32_t>(out, stroke.color);
      write<float>(out, stroke.width);
      write<uint32_t>(out, static_cast<uint32_t>(stroke.points.size()));
      for (auto point : stroke.points) {
        write<float>(out, point.x);
        write<float>(out, point.y);
      }
      write<uint8_t>(out, stroke.opacity);
      write<uint8_t>(out, stroke.erase ? 1 : 0);
      write<uint8_t>(out, stroke.sticky ? 1 : 0);
      write<uint32_t>(out, static_cast<uint32_t>(stroke.annotation.size()));
      out.write(reinterpret_cast<const char *>(stroke.annotation.data()),
                static_cast<std::streamsize>(stroke.annotation.size() *
                                             sizeof(wchar_t)));
      const size_t imageSize = stroke.image && stroke.replacementFor==UINT32_MAX ? stroke.image->bytes.size() : 0;
      totalImageBytes += imageSize;
      if (totalImageBytes > MaxImages)
        throw std::runtime_error("Document image storage limit reached.");
      write<uint32_t>(out, static_cast<uint32_t>(imageSize));
      if (imageSize)
        out.write(reinterpret_cast<const char *>(stroke.image->bytes.data()),
                  static_cast<std::streamsize>(imageSize));
      write<uint32_t>(out, stroke.replacementFor);
      write<float>(out,stroke.rotation);write<float>(out,stroke.boxWidth);write<float>(out,stroke.boxHeight);
      write<int8_t>(out,stroke.layerAction);
      if (static_cast<uint64_t>(out.tellp()) > MaxFile)
        throw std::runtime_error("Document exceeds its file size limit.");
    }
  }
  atomicWrite(path, out.str());
}
Board Board::load(const fs::path &path) {
  if (fs::file_size(path) > MaxFile)
    throw std::runtime_error("The document exceeds the size limit.");
  std::ifstream in(path, std::ios::binary);
  char magic[4]{};
  if (!in.read(magic, 4) || (std::string_view(magic, 4) != Magic &&
                             std::string_view(magic, 4) != "PWB1" &&
                             std::string_view(magic, 4) != "PWB2" &&
                             std::string_view(magic, 4) != "PWB3" && std::string_view(magic,4)!="PWB4" && std::string_view(magic,4)!="PWB5"))
    throw std::runtime_error("Unrecognized whiteboard document.");
  const bool legacy = std::string_view(magic, 4) == "PWB1";
  const bool layers=std::string_view(magic,4)==Magic;
  const bool objectEdits=layers||std::string_view(magic,4)=="PWB5";
  const bool edits = objectEdits || std::string_view(magic,4)=="PWB4";
  const bool images = edits || std::string_view(magic, 4) == "PWB3";
  auto count = read<uint32_t>(in);
  auto current = read<uint32_t>(in);
  if (!count || count > MaxPages || current >= count)
    throw std::runtime_error("Invalid document page count.");
  Board board;
  board.pages_.resize(count);
  board.index_ = current;
  size_t totalPoints = 0, totalStrokes = 0, totalImageBytes = 0;
  for (auto &page : board.pages_) {
    if (!legacy) {
      page.background = read<uint32_t>(in);
      auto pattern = read<uint8_t>(in);
      if (page.background > 0xffffff || pattern > static_cast<uint8_t>(Pattern::Isometric))
        throw std::runtime_error("Invalid page background.");
      page.pattern = static_cast<Pattern>(pattern);
    }
    auto strokes = read<uint32_t>(in);
    totalStrokes += strokes;
    if (totalStrokes > MaxStrokes)
      throw std::runtime_error("The document exceeds the stroke limit.");
    for (uint32_t j = 0; j < strokes; ++j) {
      auto flag = read<uint8_t>(in);
      auto color = read<uint32_t>(in);
      auto width = read<float>(in);
      auto points = read<uint32_t>(in);
      totalPoints += points;
      if (flag > 1 || color > 0xffffff || totalPoints > MaxPoints ||
          (flag == 0 && (!validWidth(width) || !points)) ||
          (flag == 1 && points))
        throw std::runtime_error("Invalid drawing record.");
      Stroke stroke{color, width, {}, flag == 1};
      stroke.points.reserve(points);
      for (uint32_t k = 0; k < points; ++k) {
        Point p{read<float>(in), read<float>(in)};
        if (!valid(p))
          throw std::runtime_error("Invalid drawing coordinate.");
        stroke.points.push_back(p);
      }
      if (!legacy) {
        stroke.opacity = read<uint8_t>(in);
        auto erase = read<uint8_t>(in), sticky = read<uint8_t>(in);
        auto textSize = read<uint32_t>(in);
        if (!stroke.opacity || erase > 1 || sticky > 1 || textSize > 1024 ||
            (flag && (erase || sticky || textSize)) ||
            (textSize && (erase || points != 1)) || (sticky && !textSize))
          throw std::runtime_error("Invalid annotation or drawing style.");
        stroke.erase = erase == 1;
        stroke.sticky = sticky == 1;
        stroke.annotation.resize(textSize);
        if (textSize &&
            !in.read(reinterpret_cast<char *>(stroke.annotation.data()),
                     static_cast<std::streamsize>(textSize * sizeof(wchar_t))))
          throw std::runtime_error("Truncated annotation.");
      }
      if (images) {
        auto length = read<uint32_t>(in);
        totalImageBytes += length;
        if (length > MaxImage || totalImageBytes > MaxImages ||
            (length &&
             (stroke.clear || stroke.erase || !stroke.annotation.empty() ||
              stroke.points.size() != 2 ||
              stroke.points[1].x <= stroke.points[0].x ||
              stroke.points[1].y <= stroke.points[0].y)))
          throw std::runtime_error("Invalid embedded image record.");
        if (length) {
          std::vector<unsigned char> bytes(length);
          if (!in.read(reinterpret_cast<char *>(bytes.data()), length))
            throw std::runtime_error("Truncated embedded image.");
          stroke.image = decodeImage(std::move(bytes));
        }
      }
      if(edits){
        stroke.replacementFor=read<uint32_t>(in);
        if(stroke.replacementFor!=UINT32_MAX){
          if(stroke.replacementFor>=j||!editable(stroke)||
             !editable(page.history[stroke.replacementFor])||
             page.history[stroke.replacementFor].replacementFor!=UINT32_MAX||
             stroke.replacementFor<visibleStart(page))
            throw std::runtime_error("Invalid object replacement record.");
          const auto& base=page.history[stroke.replacementFor];
          if(objectEdits){
            if(stroke.image||stroke.annotation!=base.annotation||stroke.sticky!=base.sticky)
              throw std::runtime_error("Invalid replacement object type.");
            stroke.image=base.image;
            if(stroke.image&&(stroke.points.size()!=2||stroke.points[1].x<=stroke.points[0].x||stroke.points[1].y<=stroke.points[0].y))
              throw std::runtime_error("Invalid transformed image.");
          } else if(base.image||!base.annotation.empty()||stroke.image||!stroke.annotation.empty())
            throw std::runtime_error("Invalid legacy replacement object.");
        }
        if(objectEdits){
          stroke.rotation=read<float>(in);stroke.boxWidth=read<float>(in);stroke.boxHeight=read<float>(in);
          if(!std::isfinite(stroke.rotation)||std::abs(stroke.rotation)>std::numbers::pi_v<float>||
             !std::isfinite(stroke.boxWidth)||!std::isfinite(stroke.boxHeight)||stroke.boxWidth<0||stroke.boxHeight<0||
             ((stroke.rotation!=0||stroke.boxWidth!=0||stroke.boxHeight!=0)&&
               ((!stroke.image&&stroke.annotation.empty())||!objectFits(objectBounds(stroke),stroke.rotation))))
            throw std::runtime_error("Invalid object geometry.");
        }
        if(layers){
          stroke.layerAction=read<int8_t>(in);
          if(stroke.layerAction<-1||stroke.layerAction>1||(stroke.layerAction!=0&&stroke.replacementFor==UINT32_MAX))
            throw std::runtime_error("Invalid object stacking record.");
        }
      }
      page.history.push_back(std::move(stroke));
    }
  }
  if (in.peek() != std::char_traits<char>::eof())
    throw std::runtime_error("Unexpected trailing document data.");
  board.storedPoints_ = totalPoints;
  board.storedStrokes_ = totalStrokes;
  return board;
}
void Board::paint(Graphics &graphics) const { paintPage(graphics, page()); }
void Board::paintPageAt(size_t index, Graphics &graphics) const {
  paintPage(graphics, pages_.at(index));
}
void Board::exportPng(const fs::path &path) const {
  Bitmap bitmap(static_cast<INT>(Width), static_cast<INT>(Height),
                PixelFormat32bppARGB);
  Graphics graphics(&bitmap);
  paint(graphics);
  const CLSID png = {0x557cf406,
                     0x1a04,
                     0x11d3,
                     {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
  atomicWrite(path, encode(bitmap, png));
}
void Board::exportPdf(const fs::path &path) const {
  std::vector<std::string> objects;
  objects.push_back("<< /Type /Catalog /Pages 2 0 R >>");
  std::string kids = "[";
  objects.emplace_back();
  for (size_t i = 0; i < pages_.size(); ++i) {
    const auto &page = pages_[i];
    const bool raster =
        page.pattern != Pattern::Plain ||
        std::any_of(page.history.begin(), page.history.end(),
                    [](const auto &stroke) {
                      return stroke.erase || stroke.opacity != 255 ||
                             !stroke.annotation.empty() || stroke.image;
                    });
    auto pageId = objects.size() + 1, contentId = pageId + 1,
         imageId = pageId + 2;
    kids += std::to_string(pageId) + " 0 R ";
    auto stream = raster
                      ? std::string("q\n1800 0 0 1050 0 0 cm\n/Image Do\nQ\n")
                      : pdfPage(page);
    auto resources = raster ? "<< /XObject << /Image " +
                                  std::to_string(imageId) + " 0 R >> >>"
                            : "<< >>";
    objects.push_back(
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 1800 1050] /Resources " +
        resources + " /Contents " + std::to_string(contentId) + " 0 R >>");
    objects.push_back("<< /Length " + std::to_string(stream.size()) +
                      " >>\nstream\n" + stream + "endstream");
    if (raster) {
      auto image = renderPdfImage(page);
      objects.push_back(
          "<< /Type /XObject /Subtype /Image /Width 1800 /Height 1050 "
          "/ColorSpace "
          "/DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode /Length " +
          std::to_string(image.size()) + " >>\nstream\n" + image +
          "\nendstream");
    }
  }
  kids += "]";
  objects[1] = "<< /Type /Pages /Count " + std::to_string(pages_.size()) +
               " /Kids " + kids + " >>";
  std::string pdf = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
  std::vector<size_t> offsets{0};
  for (size_t i = 0; i < objects.size(); ++i) {
    offsets.push_back(pdf.size());
    pdf += std::to_string(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
  }
  auto xref = pdf.size();
  std::ostringstream table;
  table.imbue(std::locale::classic());
  table << "xref\n0 " << offsets.size() << "\n0000000000 65535 f \n";
  for (size_t i = 1; i < offsets.size(); ++i)
    table << std::setw(10) << std::setfill('0') << offsets[i] << " 00000 n \n";
  table << "trailer\n<< /Size " << offsets.size()
        << " /Root 1 0 R >>\nstartxref\n"
        << xref << "\n%%EOF\n";
  pdf += table.str();
  atomicWrite(path, pdf);
}
} // namespace whiteboard
