#define NOMINMAX
#include "board.h"
#include "pdf_import.h"
#include "phoneway_style.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <commctrl.h>
#include <commdlg.h>
#include <memory>
#include <optional>
#include <iomanip>
#include <sstream>
#include <numbers>
#include <shellapi.h>
#include <shlobj.h>
#include <stdexcept>
#include <thread>
#include <windowsx.h>

namespace {
using namespace whiteboard;
using namespace Gdiplus;
constexpr wchar_t canvasClass[] = L"PhonewayWhiteboardCanvas";
enum {
  Pen = 101,
  Erase,
  ColorPicker,
  Thickness,
  Undo,
  Redo,
  Clear,
  NewPage,
  Previous,
  Next,
  NewDocument,
  Open,
  Save,
  PNG,
  PDF,
  Canvas,
  Status,
  PageLabel,
  ToolChoice,
  AnnotationText,
  Background,
  PatternChoice,
  Duplicate,
  MoveLeft,
  MoveRight,
  ZoomOut,
  ZoomIn,
  ZoomReset,
  Presentation,
  ToolbarPosition,
  TimerMinutes,
  TimerToggle,
  TimerLabel,
  Help,
  InsertImage,
  ImportPdf,
  PageGallery,
  ClassTools,
  CaptureDisplay,
  ClassroomCalculator,
  ClassroomFile = 200, ClassroomSelect, ClassroomPen, ClassroomErase,
  ClassroomText, ClassroomShapes, ClassroomInsert, ClassroomTools,
  ClassroomUndo, ClassroomRedo, ClassroomBackground, ClassroomPrevious,
  ClassroomPages, ClassroomNext, ClassroomAdd, ClassroomScreen,
  ClassroomEditor, ClassroomPanel, ClassroomCustom, ClassroomTimer, ClassroomInfo, ClassroomPaperCustom,
  ClassroomPenMode = 240, ClassroomSize = 250, ClassroomColor = 260, ExtraInk = 300,
  ClassroomPattern = 280, ClassroomPaper = 290, ClassroomTool = 320
};
constexpr int Theme = 180;
constexpr UINT pdfComplete = WM_APP + 1, saveComplete = WM_APP + 2;
struct PdfResult {
  std::vector<std::vector<unsigned char>> images;
  std::wstring error;
};
enum class Tool {
  Freehand,
  Brush,
  Highlighter,
  Line,
  Arrow,
  Rectangle,
  Ellipse,
  Triangle,
  Text,
  Sticky,
  Laser,
  MoveVector,
  ScaleVector,
  RotateVector,
  Compass,
  Measure,
  Ruler,
  Protractor,
  BringFront,
  SendBack
};
enum class Panel { None, Pen, Eraser, Background, Annotation, Timer, Pages };
constexpr std::array<uint32_t,24> inkPalette{
  0xffffff,0x131722,0xf8cc45,0xfb755b,0xf04455,0xc45cef,0x9d91fa,0x559df5,
  0x83eaf2,0x26c8db,0x29d0a0,0x6ecb5e,0xc6e95e,0xfba55d,0xa6afc0,0x8059d5,
  0xffaed5,0xdb2777,0x991b1b,0x92400e,0xffec99,0x059669,0x2563eb,0x000000};
int inkIndex(int id) {
  if (id>=ClassroomColor && id<ClassroomColor+16) return id-ClassroomColor;
  if (id>=ExtraInk && id<ExtraInk+8) return 16+id-ExtraInk;
  return -1;
}
constexpr std::array<uint32_t,6> paperPalette{
  0x10141e,0x000000,0x263b37,0xfdfdfd,0xfaf0d9,0xe8edf6};
constexpr std::array<int,5> strokeSizes{3,6,12,24,48};
struct App {
  HWND window{}, canvas{}, brand{}, heading{}, pen{}, erase{}, color{}, size{},
      undo{}, redo{}, clear{}, add{}, prev{}, next{}, newDoc{}, open{}, save{},
      png{}, pdf{}, status{}, pageLabel{};
  HWND pageGallery{}, classTools{}, tools{}, annotation{}, background{}, pattern{},
      duplicate{}, moveLeft{}, moveRight{}, zoomOut{}, zoomIn{}, zoomReset{},
      presentation{}, toolbarPosition{}, timerMinutes{}, timerToggle{},
      timerLabel{}, help{}, theme{}, imageButton{}, pdfImport{};
  std::vector<HWND> classroomControls;
  Panel panel = Panel::None;
  bool classroom = false;
  bool dark = true;
  UINT dpi = 96;
  HFONT body{}, title{};
  HBRUSH headerBrush = CreateSolidBrush(RGB(19, 41, 58));
  HBRUSH pageBrush = CreateSolidBrush(RGB(18, 30, 43));
  HBRUSH inputBrush = CreateSolidBrush(RGB(33, 49, 64));
  Board board;
  uint32_t ink = 0x382598;
  bool erasing = false, drawing = false, dirty = false;
  Tool tool = Tool::Freehand;
  whiteboard::Point start{}, end{};
  std::optional<size_t> selectedObject;
  float zoom = 1, panX = 0, panY = 0;
  bool panning = false, fullscreen = false, toolbarBottom = false;
  POINT panStart{};
  float panOriginX = 0, panOriginY = 0;
  WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
  LONG_PTR windowStyle = 0;
  uint64_t timerEnd = 0, timerRemaining = 0;
  UINT32 pointer = 0;
  std::filesystem::path document, recovery;
  bool recoveryOwned = false;
  bool importing = false;
  bool capturing=false;
  RECT captureRegion{};
  std::thread importWorker;
  std::thread saveWorker;
  bool saving = false;
  std::unique_ptr<Bitmap> canvasCache;
  int cacheW = 0, cacheH = 0;
  bool cacheDirty = true;
  whiteboard::Point lastDraw{};
  ~App() {
    if (importWorker.joinable())
      importWorker.join();
    if (saveWorker.joinable())
      saveWorker.join();
    if (body)
      DeleteObject(body);
    if (title)
      DeleteObject(title);
    if (headerBrush)
      DeleteObject(headerBrush);
    if (pageBrush)
      DeleteObject(pageBrush);
    if (inputBrush)
      DeleteObject(inputBrush);
  }
};

void updateFonts(App* app, UINT dpi){
  HFONT oldBody=app->body,oldTitle=app->title;
  app->dpi=dpi;
  app->body=CreateFontW(-MulDiv(18,dpi,96),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
  app->title=CreateFontW(-MulDiv(27,dpi,96),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
  for(HWND child=GetWindow(app->window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
    SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(child==app->heading?app->title:app->body),TRUE);
  if(oldBody)DeleteObject(oldBody);
  if(oldTitle)DeleteObject(oldTitle);
}
void layout(App *app);
void refreshClassroom(App *app);
void command(App *app, int id);
void report(App *app, const std::wstring &message) {
  SetWindowTextW(app->status, message.c_str());
  if (app->classroom) {
    auto status = GetDlgItem(app->window, ClassroomInfo);
    if (status) InvalidateRect(status, nullptr, FALSE);
  }
}
void error(App *app, const std::exception &exception) {
  std::string message(exception.what());
  std::wstring wide(message.begin(), message.end());
  report(app, wide);
}
void refresh(App *app) {
  if (app->pageGallery) {
    auto count = SendMessageW(app->pageGallery, CB_GETCOUNT, 0, 0);
    if (count != static_cast<LRESULT>(app->board.pageCount())) {
      SendMessageW(app->pageGallery, CB_RESETCONTENT, 0, 0);
      for (size_t index = 0; index < app->board.pageCount(); ++index) {
        auto label = L"Page " + std::to_wstring(index + 1);
        SendMessageW(app->pageGallery, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(label.c_str()));
      }
    }
    SendMessageW(app->pageGallery, CB_SETCURSEL, app->board.index(), 0);
  }
  EnableWindow(app->undo, !app->board.page().history.empty());
  EnableWindow(app->redo, !app->board.page().redo.empty());
  EnableWindow(app->clear, !app->board.page().history.empty());
  EnableWindow(app->prev, app->board.index() > 0);
  EnableWindow(app->next, app->board.index() + 1 < app->board.pageCount());
  EnableWindow(app->moveLeft, app->board.index() > 0);
  EnableWindow(app->moveRight, app->board.index() + 1 < app->board.pageCount());
  SendMessageW(app->pattern, CB_SETCURSEL,
               static_cast<int>(app->board.page().pattern), 0);
  EnableWindow(app->annotation,
               app->tool == Tool::Text || app->tool == Tool::Sticky);
  SetWindowTextW(app->pageLabel,
                 (L"Page " + std::to_wstring(app->board.index() + 1) + L" of " +
                  std::to_wstring(app->board.pageCount()))
                     .c_str());
  SendMessageW(app->pen, BM_SETCHECK,
               !app->erasing && app->tool == Tool::Freehand ? BST_CHECKED
                                                            : BST_UNCHECKED,
               0);
  SendMessageW(app->erase, BM_SETCHECK,
               app->erasing ? BST_CHECKED : BST_UNCHECKED, 0);
  refreshClassroom(app);
  app->cacheDirty = true;
  InvalidateRect(app->canvas, nullptr, FALSE);
}
void changed(App *app) {
  app->dirty = true;
  refresh(app);
}
void invalidateCanvas(App *app) {
  app->cacheDirty = true;
  if (app->canvas)
    InvalidateRect(app->canvas, nullptr, FALSE);
}
HWND control(App *app, const wchar_t *type, const wchar_t *label, DWORD style,
             int id = 0, DWORD ex = 0) {
  style = phoneway_ui::styledButton(type, style);
  HWND hwnd = CreateWindowExW(ex, type, label, WS_CHILD | WS_VISIBLE | style, 0,
                              0, 0, 0, app->window,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                              GetModuleHandleW(nullptr), nullptr);
  SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(app->body), TRUE);
  return hwnd;
}
void showEditor(App *app, bool visible) {
  for (auto hwnd : {app->brand,app->heading,app->pen,app->erase,app->color,
       app->size,app->undo,app->redo,app->clear,app->add,app->prev,app->next,
       app->newDoc,app->open,app->save,app->png,app->pdf,app->status,app->pageLabel,
       app->tools,app->annotation,app->background,app->pattern,app->duplicate,
       app->moveLeft,app->moveRight,app->zoomOut,app->zoomIn,app->zoomReset,
       app->presentation,app->toolbarPosition,app->classTools,app->pageGallery,
       app->timerMinutes,app->timerToggle,app->timerLabel,app->help,app->theme,app->imageButton,app->pdfImport})
    ShowWindow(hwnd, visible ? SW_SHOWNA : SW_HIDE);
}
void refreshClassroom(App *app) {
  if (!app->classroom) return;
  auto button = [&](int id){return GetDlgItem(app->window,id);};
  EnableWindow(button(ClassroomUndo),IsWindowEnabled(app->undo));
  EnableWindow(button(ClassroomRedo),IsWindowEnabled(app->redo));
  EnableWindow(button(ClassroomPrevious),IsWindowEnabled(app->prev));
  EnableWindow(button(ClassroomNext),IsWindowEnabled(app->next));
  auto pages=std::to_wstring(app->board.index()+1)+L" / "+std::to_wstring(app->board.pageCount());
  SetWindowTextW(button(ClassroomPages),pages.c_str());
  for(auto hwnd:app->classroomControls) InvalidateRect(hwnd,nullptr,FALSE);
}
void layoutClassroom(App *app, int w, int h) {
  showEditor(app,false);
  SetWindowTextW(GetDlgItem(app->window,ClassroomEditor),L"Editor");
  for(auto hwnd:app->classroomControls) ShowWindow(hwnd,SW_HIDE);
  SetWindowLongPtrW(app->canvas,GWL_EXSTYLE,GetWindowLongPtrW(app->canvas,GWL_EXSTYLE)&~WS_EX_CLIENTEDGE);
  SetWindowPos(app->canvas,HWND_BOTTOM,0,0,w,h,SWP_FRAMECHANGED|SWP_NOACTIVATE);
  const int dpi=static_cast<int>(GetDpiForWindow(app->window));
  const int gap=std::max(3,MulDiv(5,dpi,96));
  const int unit=std::min(MulDiv(77,dpi,96),(w-2*gap)/15-gap);
  const int height=std::min(MulDiv(70,dpi,96),h/5);
  const int y=app->toolbarBottom?h-height-2*gap:2*gap;
  const int x=(w-(15*unit+14*gap))/2;
  auto place=[&](int id,int left,int top,int width,int tall){
    auto hwnd=GetDlgItem(app->window,id);
    SetWindowPos(hwnd,HWND_TOP,left,top,std::max(width,1),std::max(tall,1),SWP_NOACTIVATE|SWP_SHOWWINDOW);
  };
  for(int i=0;i<15;++i) place(ClassroomFile+i,x+i*(unit+gap),y,unit,height);
  int cornerY=app->toolbarBottom?2*gap:h-height-2*gap;
  place(ClassroomScreen,w-unit-2*gap,cornerY,unit,height);
  place(ClassroomEditor,w-2*unit-3*gap,cornerY,unit,height);
  place(ClassroomInfo,2*gap,cornerY,std::min(w-3*unit-6*gap,MulDiv(500,dpi,96)),height);
  const int themeW=MulDiv(104,dpi,96), helpW=MulDiv(90,dpi,96), themeH=MulDiv(32,dpi,96);
  const int themeY=app->toolbarBottom?y-themeH-gap:y+height+gap;
  SetWindowPos(app->help,HWND_TOP,w-helpW-2*gap,themeY,helpW,themeH,SWP_NOACTIVATE|SWP_SHOWWINDOW);
  SetWindowPos(app->theme,HWND_TOP,w-helpW-themeW-3*gap,themeY,themeW,themeH,SWP_NOACTIVATE|SWP_SHOWWINDOW);
  int panelWidth=std::min(w-4*gap, MulDiv(520,dpi,96));
  int px=std::clamp(x+2*(unit+gap),2*gap,w-panelWidth-2*gap);
  int cell=std::max(24,MulDiv(42,dpi,96));
  int row=cell+gap, panelHeight=0;
  if(app->panel==Panel::Pen) panelHeight=5*row+3*gap;
  if(app->panel==Panel::Eraser) panelHeight=row+3*gap;
  if(app->panel==Panel::Background) {panelHeight=3*row+3*gap;px=w-panelWidth-2*gap;}
  if(app->panel==Panel::Annotation||app->panel==Panel::Timer) panelHeight=row+3*gap;
  if(app->panel==Panel::Pages) {panelHeight=2*row+3*gap;px=w-panelWidth-2*gap;}
  if(!panelHeight)return;
  int py=app->toolbarBottom?y-panelHeight-gap:y+height+gap;
  place(ClassroomPanel,px,py,panelWidth,panelHeight);
  auto cells=[&](int first,int count,int top) {
    int cw=(panelWidth-(count+1)*gap)/count;
    for(int i=0;i<count;++i)place(first+i,px+gap+i*(cw+gap),py+gap+top*row,cw,cell);
  };
  if(app->panel==Panel::Pen){
    int cw=(panelWidth-5*gap)/4;for(int i=0;i<3;++i)place(ClassroomPenMode+i,px+gap+i*(cw+gap),py+gap,cw,cell);cells(ClassroomSize,5,1);
    cells(ClassroomColor,8,2);cells(ClassroomColor+8,8,3);cells(ExtraInk,8,4);
    place(ClassroomCustom,px+gap+3*(cw+gap),py+gap,cw,cell);
  }else if(app->panel==Panel::Eraser) cells(ClassroomSize,5,0);
  else if(app->panel==Panel::Background){cells(ClassroomPattern,5,0);cells(ClassroomPaper,6,1);place(ClassroomPaperCustom,px+gap,py+gap+2*row,panelWidth-2*gap,cell);}
  else if(app->panel==Panel::Annotation){
    place(AnnotationText,px+gap,py+gap,panelWidth-2*gap,cell);
  }else if(app->panel==Panel::Timer){
    place(TimerMinutes,px+gap,py+gap,panelWidth/5,cell);
    place(TimerToggle,px+panelWidth/5+2*gap,py+gap,panelWidth/2,cell);
    place(TimerLabel,px+panelWidth*3/4,py+gap,panelWidth/5,cell);
  }else if(app->panel==Panel::Pages){
    place(PageGallery,px+gap,py+gap,panelWidth-2*gap,6*cell);
    place(Duplicate,px+gap,py+gap+row,panelWidth/3-2*gap,cell);
    place(MoveLeft,px+panelWidth/3,py+gap+row,panelWidth/3-gap,cell);
    place(MoveRight,px+2*panelWidth/3,py+gap+row,panelWidth/3-gap,cell);
  }
}
void layout(App *app) {
  RECT rect{};
  GetClientRect(app->window, &rect);
  int w = rect.right, h = rect.bottom;
  if(w<=0||h<=0)return;
  app->cacheDirty = true;
  if(app->classroom){layoutClassroom(app,w,h);return;}
  for(auto hwnd:app->classroomControls)ShowWindow(hwnd,SW_HIDE);
  SetWindowLongPtrW(app->canvas,GWL_EXSTYLE,GetWindowLongPtrW(app->canvas,GWL_EXSTYLE)|WS_EX_CLIENTEDGE);
  SetWindowPos(app->canvas,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED|SWP_NOACTIVATE);
  int dpi=static_cast<int>(GetDpiForWindow(app->window));
  w=MulDiv(w,96,dpi);h=MulDiv(h,96,dpi);
  auto move = [dpi](HWND hwnd, int x, int y, int width, int height) {
    MoveWindow(hwnd,MulDiv(x,dpi,96),MulDiv(y,dpi,96),
      std::max(1,MulDiv(width,dpi,96)),std::max(1,MulDiv(height,dpi,96)),TRUE);
  };
  if (app->fullscreen) {
    ShowWindow(app->classTools,SW_HIDE);
    move(app->canvas, 0, 0, w, h);
    return;
  }
  move(app->brand, 22, 10, 440, 23);
  move(app->heading, 22, 35, 400, 35);
  move(app->newDoc, w - 450, 28, 95, 32);
  move(app->open, w - 345, 28, 95, 32);
  move(app->save, w - 240, 28, 95, 32);
  move(app->png, w - 135, 28, 111, 32);
  move(app->imageButton, w - 705, 28, 118, 32);
  move(app->pdfImport, w - 578, 28, 118, 32);
  const int toolbar = app->toolbarBottom ? h - 173 : 81;
  move(app->pen, 22, toolbar, 75, 31);
  move(app->erase, 105, toolbar, 85, 31);
  move(app->color, 198, toolbar, 85, 31);
  move(app->size, 291, toolbar, 120, 33);
  move(app->undo, 419, toolbar, 75, 31);
  move(app->redo, 502, toolbar, 75, 31);
  move(app->clear, 585, toolbar, 75, 31);
  move(app->pdf, w - 135, toolbar, 111, 31);
  move(app->presentation, 670, toolbar, 145, 31);
  move(app->toolbarPosition, 823, toolbar, 122, 31);
  move(app->pageGallery, 953, toolbar, 74, 250);
  const int second = toolbar + 41;
  move(app->tools, 22, second, 180, 245);
  const bool annotationActive =
      app->tool == Tool::Text || app->tool == Tool::Sticky;
  const int shift = annotationActive ? 0 : 250;
  ShowWindow(app->annotation, annotationActive ? SW_SHOWNA : SW_HIDE);
  move(app->annotation, 211, second, 245, 30);
  move(app->background, 465 - shift, second, 135, 31);
  move(app->pattern, 609 - shift, second, 145, 130);
  move(app->zoomOut, 765 - shift, second, 65, 31);
  move(app->zoomIn, 838 - shift, second, 65, 31);
  move(app->zoomReset, 911 - shift, second, 90, 31);
  move(app->theme, w - 248, second, 104, 31);
  move(app->help, w - 136, second, 112, 31);
  if(app->classTools){
    ShowWindow(app->classTools,annotationActive?SW_HIDE:SW_SHOWNA);
    const int toolsX = std::min(765, w - 248 - 250);
    move(app->classTools, toolsX, second, 122, 31);
  }
  auto switchWorkspace=GetDlgItem(app->window,ClassroomEditor);
  SetWindowTextW(switchWorkspace,L"Classroom");
  if(!annotationActive){
    const int editorX = std::min(896, w - 248 - 120);
    move(switchWorkspace, editorX, second, 112, 31);
    ShowWindow(switchWorkspace,SW_SHOWNA);
  }
  move(app->canvas, 22, app->toolbarBottom ? 85 : 169, w - 44, h - 270);
  move(app->prev, 22, h - 84, 80, 31);
  move(app->next, 110, h - 84, 80, 31);
  move(app->add, 198, h - 84, 115, 31);
  move(app->duplicate, 322, h - 84, 105, 31);
  move(app->moveLeft, 435, h - 84, 90, 31);
  move(app->moveRight, 533, h - 84, 95, 31);
  move(app->pageLabel, 640, h - 80, 130, 25);
  move(app->timerMinutes, w - 345, h - 84, 50, 31);
  move(app->timerToggle, w - 288, h - 84, 128, 31);
  move(app->timerLabel, w - 150, h - 80, 124, 25);
  move(app->status, 22, h - 42, w - 44, 30);
}
RectF boardRect(App *app) {
  RECT r{};
  GetClientRect(app->canvas, &r);
  float scale = std::min(static_cast<float>(r.right) / Width,
                         static_cast<float>(r.bottom) / Height) *
                app->zoom;
  float w = Width * scale, h = Height * scale;
  return {(r.right - w) / 2 + app->panX, (r.bottom - h) / 2 + app->panY, w, h};
}
bool pointAt(App *app, POINT pixel, whiteboard::Point &point, bool clamp) {
  auto rect = boardRect(app);
  if (rect.Width <= 0 || rect.Height <= 0)
    return false;
  float x = (pixel.x - rect.X) * Width / rect.Width,
        y = (pixel.y - rect.Y) * Height / rect.Height;
  if (!clamp && (x < 0 || y < 0 || x > Width || y > Height))
    return false;
  point = {std::clamp(x, 0.0f, Width), std::clamp(y, 0.0f, Height)};
  return true;
}
bool objectTool(Tool tool) {
  return tool >= Tool::MoveVector && tool <= Tool::RotateVector;
}
bool guideTool(Tool tool) {
  return tool == Tool::Compass || tool == Tool::Measure || tool==Tool::Ruler || tool==Tool::Protractor;
}
bool shapeTool(Tool tool) {
  return tool >= Tool::Line && tool <= Tool::Triangle;
}
Shape selectedShape(Tool tool) {
  return static_cast<Shape>(static_cast<int>(tool) -
                            static_cast<int>(Tool::Line));
}
float brushWidth(App *app) {
  return static_cast<float>(SendMessageW(app->size, TBM_GETPOS, 0, 0));
}
std::wstring controlText(HWND window) {
  std::wstring value(static_cast<size_t>(GetWindowTextLengthW(window)) + 1,
                     L'\0');
  GetWindowTextW(window, value.data(), static_cast<int>(value.size()));
  value.resize(wcslen(value.c_str()));
  return value;
}
void drawStart(App *app, POINT pixel) {
  whiteboard::Point p{};
  if (app->importing || app->drawing || !pointAt(app, pixel, p, false))
    return;
  float width = static_cast<float>(SendMessageW(app->size, TBM_GETPOS, 0, 0));
  if(!app->erasing&&(app->tool==Tool::BringFront||app->tool==Tool::SendBack)){
    auto selection=app->board.hitVector(p);
    if(!selection){report(app,L"Select a visible object.");return;}
    app->board.arrangeObject(*selection,app->tool==Tool::BringFront);changed(app);return;
  }
  if (!app->erasing && (objectTool(app->tool) || guideTool(app->tool))) {
    app->selectedObject.reset();
    if (objectTool(app->tool)) {
      app->selectedObject = app->board.hitVector(p);
      if (!app->selectedObject) {
        report(app, L"Select a visible drawing, image or annotation.");
        return;
      }
    }
    app->start = app->end = p;
    app->drawing = true;
    InvalidateRect(app->canvas, nullptr, FALSE);
    return;
  }
  if (!app->erasing && (app->tool == Tool::Text || app->tool == Tool::Sticky)) {
    app->board.addAnnotation(controlText(app->annotation), app->ink,
                             std::max(20.0f, width * 3), p,
                             app->tool == Tool::Sticky);
    changed(app);
    return;
  }
  if (!app->erasing && (shapeTool(app->tool) || app->tool == Tool::Laser)) {
    app->start = app->end = p;
    app->drawing = true;
    InvalidateRect(app->canvas, nullptr, FALSE);
    return;
  }
  const bool highlight = !app->erasing && app->tool == Tool::Highlighter;
  app->board.begin(app->erasing ? 0xffffff : app->ink,
                   app->erasing               ? width * 4
                   : highlight                ? std::min(200.0f, width * 3)
                   : app->tool == Tool::Brush ? width * 2
                                              : width,
                   p, highlight ? 100 : 255, app->erasing);
  app->drawing = true;
  app->dirty = true;
  app->lastDraw = p;
  app->cacheDirty = true;
  InvalidateRect(app->canvas, nullptr, FALSE);
}
void drawMove(App *app, POINT pixel) {
  whiteboard::Point p{};
  if (app->drawing && pointAt(app, pixel, p, true)) {
    if (!app->erasing && (shapeTool(app->tool) || app->tool == Tool::Laser ||
                          objectTool(app->tool) || guideTool(app->tool)))
      app->end = p;
    else
      app->board.append(p);
    if (!app->erasing && !shapeTool(app->tool) && app->tool != Tool::Laser &&
        !objectTool(app->tool) && !guideTool(app->tool) && app->canvasCache &&
        !app->cacheDirty) {
      Graphics graphics(app->canvasCache.get());
      auto rect = boardRect(app);
      graphics.TranslateTransform(rect.X, rect.Y);
      graphics.ScaleTransform(rect.Width / Width, rect.Height / Height);
      graphics.SetSmoothingMode(SmoothingModeAntiAlias);
      const bool highlight = app->tool == Tool::Highlighter;
      const float width = highlight ? std::min(200.0f, brushWidth(app) * 3)
                          : app->tool == Tool::Brush ? brushWidth(app) * 2
                                                     : brushWidth(app);
      Color color((highlight ? 100u : 255u) << 24 | app->ink);
      Gdiplus::Pen pen(color, width);
      pen.SetStartCap(LineCapRound);
      pen.SetEndCap(LineCapRound);
      graphics.DrawLine(&pen, app->lastDraw.x, app->lastDraw.y, p.x, p.y);
      RECT dirty{
          static_cast<LONG>(rect.X + std::min(app->lastDraw.x, p.x) * rect.Width / Width - width),
          static_cast<LONG>(rect.Y + std::min(app->lastDraw.y, p.y) * rect.Height / Height - width),
          static_cast<LONG>(rect.X + std::max(app->lastDraw.x, p.x) * rect.Width / Width + width + 2),
          static_cast<LONG>(rect.Y + std::max(app->lastDraw.y, p.y) * rect.Height / Height + width + 2)};
      app->lastDraw = p;
      InvalidateRect(app->canvas, &dirty, FALSE);
      return;
    }
    app->lastDraw = p;
    app->cacheDirty = true;
    InvalidateRect(app->canvas, nullptr, FALSE);
  }
}
void drawEnd(App *app) {
  if (app->drawing) {
    app->drawing = false;
    if (!app->erasing && objectTool(app->tool) && app->selectedObject) {
      auto delta = whiteboard::Point{app->end.x - app->start.x,
                                     app->end.y - app->start.y};
      if (std::hypot(delta.x, delta.y) > 1) {
        float scale = app->tool == Tool::ScaleVector
                          ? std::clamp(1 + delta.x / 200, 0.1f, 5.0f)
                          : 1;
        float rotation = app->tool == Tool::RotateVector ? delta.x * 0.01f : 0;
        app->board.transformVector(
            *app->selectedObject,
            app->tool == Tool::MoveVector ? delta : whiteboard::Point{}, scale,
            rotation);
        changed(app);
      }
      app->selectedObject.reset();
      InvalidateRect(app->canvas, nullptr, FALSE);
    } else if (!app->erasing && app->tool == Tool::Compass) {
      app->board.addCompass(app->ink, brushWidth(app), app->start, app->end);
      changed(app);
    } else if (!app->erasing && (app->tool == Tool::Measure || app->tool==Tool::Ruler || app->tool==Tool::Protractor)) {
      auto dx = app->end.x - app->start.x, dy = app->end.y - app->start.y;
      report(app, L"Distance: " +
                      std::to_wstring(
                          static_cast<int>(std::round(std::hypot(dx, dy)))) +
                      L" logical px | Angle: " +
                      std::to_wstring(static_cast<int>(std::round(
                          std::atan2(-dy, dx) * 180 / 3.141592653589793))) +
                      L"°");
      InvalidateRect(app->canvas, nullptr, FALSE);
    } else if (!app->erasing && shapeTool(app->tool)) {
      app->board.addShape(selectedShape(app->tool), app->ink, brushWidth(app),
                          app->start, app->end);
      changed(app);
    } else if (!app->erasing && app->tool == Tool::Laser)
      InvalidateRect(app->canvas, nullptr, FALSE);
    else {
      app->board.end();
      changed(app);
    }
  }
  app->pointer = 0;
}
LRESULT CALLBACK canvasProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  auto app = reinterpret_cast<App *>(
      GetWindowLongPtrW(GetParent(hwnd), GWLP_USERDATA));
  if (!app)
    return DefWindowProcW(hwnd, msg, wparam, lparam);
  try {
    switch (msg) {
    case WM_PAINT: {
      PAINTSTRUCT paint{};
      HDC dc = BeginPaint(hwnd, &paint);
      RECT r{};
      GetClientRect(hwnd, &r);
      if (r.right > 0 && r.bottom > 0) {
        if (!app->canvasCache || app->cacheDirty || app->cacheW != r.right || app->cacheH != r.bottom) {
          app->canvasCache = std::make_unique<Bitmap>(r.right, r.bottom);
          Graphics cached(app->canvasCache.get());
          cached.Clear(app->classroom ? Color(0xff000000u|app->board.page().background)
                                      : Color(255, 225, 231, 237));
          auto cachedRect = boardRect(app);
          cached.TranslateTransform(cachedRect.X, cachedRect.Y);
          cached.ScaleTransform(cachedRect.Width / Width, cachedRect.Height / Height);
          cached.SetClip(RectF(0, 0, Width, Height));
          app->board.paint(cached);
          app->cacheW = r.right;
          app->cacheH = r.bottom;
          app->cacheDirty = false;
        }
        const bool overlay = app->drawing && !app->erasing &&
                             (shapeTool(app->tool) || guideTool(app->tool) ||
                              objectTool(app->tool) || app->tool == Tool::Laser);
        if (!overlay) {
          Graphics target(dc);
          target.DrawImage(app->canvasCache.get(), 0, 0);
          EndPaint(hwnd, &paint);
          return 0;
        }
        Bitmap buffer(r.right, r.bottom);
        Graphics graphics(&buffer);
        graphics.DrawImage(app->canvasCache.get(), 0, 0);
        auto rect = boardRect(app);
        graphics.TranslateTransform(rect.X, rect.Y);
        graphics.ScaleTransform(rect.Width / Width, rect.Height / Height);
        graphics.SetClip(RectF(0, 0, Width, Height));
        if (app->drawing && !app->erasing && shapeTool(app->tool)) {
          auto points =
              shapePoints(selectedShape(app->tool), app->start, app->end);
          std::vector<PointF> visual;
          for (auto p : points)
            visual.emplace_back(p.x, p.y);
          Gdiplus::Pen pen(Color(0xff000000u | app->ink), brushWidth(app));
          pen.SetLineJoin(LineJoinRound);
          graphics.DrawLines(&pen, visual.data(),
                             static_cast<INT>(visual.size()));
        }
        if (app->drawing && !app->erasing &&
            (guideTool(app->tool) || objectTool(app->tool))) {
          Gdiplus::Pen guide(Color(220, 100, 70, 190), 3);
          guide.SetDashStyle(DashStyleDash);
          if (app->tool == Tool::Compass) {
            float radius = std::hypot(app->end.x - app->start.x,
                                      app->end.y - app->start.y);
            graphics.DrawEllipse(&guide, app->start.x - radius,
                                 app->start.y - radius, 2 * radius, 2 * radius);
          }
          graphics.DrawLine(&guide, app->start.x, app->start.y, app->end.x,
                            app->end.y);
          if(app->tool==Tool::Ruler){
              float dx=app->end.x-app->start.x,dy=app->end.y-app->start.y,length=std::hypot(dx,dy);
              if(length>1){
                auto state=graphics.Save();graphics.TranslateTransform(app->start.x,app->start.y);
                graphics.RotateTransform(std::atan2(dy,dx)*180/std::numbers::pi_v<float>);
                SolidBrush fill(Color(100,230,217,255));graphics.FillRectangle(&fill,0.0f,-35.0f,length,35.0f);
                Gdiplus::Pen ink(Color(230,65,46,125),2);
                graphics.DrawRectangle(&ink,0.0f,-35.0f,length,35.0f);
                for(int mark=0;mark<=static_cast<int>(length/35);++mark)
                  graphics.DrawLine(&ink,mark*35.0f,0.0f,mark*35.0f,mark%5==0?-26.0f:-12.0f);
                graphics.Restore(state);
              }
          }else if(app->tool==Tool::Protractor){
              constexpr float radius=150;
              SolidBrush tint(Color(65,130,100,220));
              graphics.FillPie(&tint,app->start.x-radius,app->start.y-radius,2*radius,2*radius,180.0f,180.0f);
              Gdiplus::Pen marks(Color(230,65,46,125),2);
              graphics.DrawArc(&marks,app->start.x-radius,app->start.y-radius,2*radius,2*radius,180,180);
              for(int degrees=0;degrees<=180;degrees+=10){
                  float radians=degrees*std::numbers::pi_v<float>/180;
                  float inner=degrees%30==0?radius-18:radius-8;
                  graphics.DrawLine(&marks,app->start.x+inner*std::cos(radians),app->start.y-inner*std::sin(radians),
                    app->start.x+radius*std::cos(radians),app->start.y-radius*std::sin(radians));
              }
          }
        }
        if (app->drawing && !app->erasing && app->tool == Tool::Laser) {
          SolidBrush glow(Color(90, 255, 0, 40));
          graphics.FillEllipse(&glow, app->end.x - 24, app->end.y - 24, 48.0f,
                               48.0f);
          SolidBrush dot(Color(255, 255, 36, 64));
          graphics.FillEllipse(&dot, app->end.x - 6, app->end.y - 6, 12.0f,
                               12.0f);
        }
        Graphics target(dc);
        target.DrawImage(&buffer, 0, 0);
      }
      EndPaint(hwnd, &paint);
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_LBUTTONDOWN:
      if (!app->pointer) {
        if(app->classroom && app->panel!=Panel::None && app->panel!=Panel::Annotation){
          app->panel=Panel::None;layout(app);
        }
        SetFocus(hwnd);
        drawStart(app, {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
        if (app->drawing)
          SetCapture(hwnd);
      }
      return 0;
    case WM_MOUSEMOVE:
      if (app->panning) {
        app->panX = app->panOriginX + GET_X_LPARAM(lparam) - app->panStart.x;
        app->panY = app->panOriginY + GET_Y_LPARAM(lparam) - app->panStart.y;
        app->cacheDirty = true;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      if (!app->pointer && (wparam & MK_LBUTTON))
        drawMove(app, {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
      return 0;
    case WM_MBUTTONDOWN:
      if (app->zoom > 1 && !app->drawing) {
        app->panning = true;
        app->panStart = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        app->panOriginX = app->panX;
        app->panOriginY = app->panY;
        SetCapture(hwnd);
      }
      return 0;
    case WM_MBUTTONUP:
      app->panning = false;
      if (GetCapture() == hwnd)
        ReleaseCapture();
      return 0;
    case WM_MOUSEWHEEL:
      app->zoom = std::clamp(
          app->zoom * (GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? 1.25f : .8f), 1.0f,
          4.0f);
      if (app->zoom == 1)
        app->panX = app->panY = 0;
      app->cacheDirty = true;
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_LBUTTONUP:
      if (!app->pointer) {
        drawMove(app, {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
        drawEnd(app);
        if (GetCapture() == hwnd)
          ReleaseCapture();
      }
      return 0;
    case WM_CAPTURECHANGED:
      app->panning = false;
      if (!app->pointer)
        drawEnd(app);
      return 0;
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP: {
      UINT32 id = GET_POINTERID_WPARAM(wparam);
      POINTER_INFO info{};
      if (!GetPointerInfo(id, &info) ||
          (info.pointerType != PT_TOUCH && info.pointerType != PT_PEN))
        break;
      POINT p = info.ptPixelLocation;
      ScreenToClient(hwnd, &p);
      if (msg == WM_POINTERDOWN && !app->drawing) {
        if(app->classroom && app->panel!=Panel::None && app->panel!=Panel::Annotation){
          app->panel=Panel::None;layout(app);
        }
        app->pointer = id;
        SetFocus(hwnd);
        drawStart(app, p);
        if (!app->drawing)
          app->pointer = 0;
      } else if (app->pointer == id) {
        drawMove(app, p);
        if (msg == WM_POINTERUP)
          drawEnd(app);
      }
      return 0;
    }
    case WM_POINTERCAPTURECHANGED:
      if (app->pointer == GET_POINTERID_WPARAM(wparam))
        drawEnd(app);
      return 0;
    }
  } catch (const std::exception &exception) {
    drawEnd(app);
    error(app, exception);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

std::filesystem::path fileDialog(App *app, bool save, const wchar_t *filter,
                                 const wchar_t *extension) {
  wchar_t filename[32768]{};
  OPENFILENAMEW dialog{sizeof(dialog)};
  dialog.hwndOwner = app->window;
  dialog.lpstrFilter = filter;
  dialog.lpstrFile = filename;
  dialog.nMaxFile = 32768;
  dialog.lpstrDefExt = extension;
  dialog.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST |
                 (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  return (save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog))
             ? std::filesystem::path(filename)
             : std::filesystem::path{};
}
void discardRecovery(App *app) {
  if (app->recoveryOwned) {
    std::error_code err;
    std::filesystem::remove(app->recovery, err);
    app->recoveryOwned = false;
  }
}
bool saveBoard(App *app) {
  if (app->document.empty()) {
    auto path =
        fileDialog(app, true, L"Phoneway Whiteboard (*.pwb)\0*.pwb\0", L"pwb");
    if (path.empty())
      return false;
    app->document = path;
  }
  app->board.save(app->document);
  app->dirty = false;
  discardRecovery(app);
  report(app, L"Whiteboard saved.");
  return true;
}
bool confirmChanges(App *app) {
  if (!app->dirty)
    return true;
  int choice = MessageBoxW(
      app->window, L"Save changes to the current whiteboard?",
      L"Phoneway Digital Whiteboard", MB_YESNOCANCEL | MB_ICONQUESTION);
  if (choice == IDCANCEL)
    return false;
  if (choice == IDYES)
    return saveBoard(app);
  discardRecovery(app);
  return true;
}
void autosave(App *app) {
  if (!app->dirty || app->drawing || app->recovery.empty() || app->saving)
    return;
  if (app->saveWorker.joinable())
    app->saveWorker.join();
  app->saving = true;
  app->dirty = false;
  Board snapshot = app->board;
  const auto path = app->recovery;
  const HWND window = app->window;
  app->saveWorker = std::thread([window, snapshot = std::move(snapshot), path] {
    auto result = std::make_unique<std::wstring>();
    try {
      snapshot.save(path);
    } catch (const std::exception &exception) {
      std::string message(exception.what());
      *result = std::wstring(message.begin(), message.end());
    }
    if (PostMessageW(window, saveComplete, 0, reinterpret_cast<LPARAM>(result.get())))
      result.release();
  });
}
bool recover(App *app) {
  if (app->recovery.empty() || !std::filesystem::exists(app->recovery))
    return false;
  if (MessageBoxW(app->window, L"A recovery copy is available. Reopen it?",
                  L"Phoneway Digital Whiteboard",
                  MB_YESNO | MB_ICONQUESTION) != IDYES)
    return false;
  app->board = Board::load(app->recovery);
  app->dirty = true;
  app->recoveryOwned = true;
  refresh(app);
  report(app, L"Recovery copy reopened.");
  return true;
}
void startPdfImport(App *app, const std::filesystem::path &path) {
  if (path.empty() || app->importing)
    return;
  if (app->importWorker.joinable())
    app->importWorker.join();
  app->importing = true;
  report(app, L"Rendering PDF pages for annotation…");
  EnableWindow(app->pdfImport, FALSE);
  app->importWorker = std::thread([window = app->window, path] {
    auto result = std::make_unique<PdfResult>();
    try {
      result->images = renderPdfPages(path);
    } catch (const std::exception &exception) {
      std::string message(exception.what());
      result->error.assign(message.begin(), message.end());
    }
    if (PostMessageW(window, pdfComplete, 0,
                     reinterpret_cast<LPARAM>(result.get())))
      result.release();
  });
}
void presentation(App *app) {
  app->fullscreen = !app->fullscreen;
  app->panel=Panel::None;
  for (HWND control : {app->brand,
                       app->heading,
                       app->pen,
                       app->erase,
                       app->color,
                       app->size,
                       app->undo,
                       app->redo,
                       app->clear,
                       app->add,
                       app->prev,
                       app->next,
                       app->newDoc,
                       app->open,
                       app->save,
                       app->png,
                       app->pdf,
                       app->status,
                       app->pageLabel,
                       app->tools,
                       app->annotation,
                       app->background,
                       app->pattern,
                       app->duplicate,
                       app->moveLeft,
                       app->moveRight,
                       app->zoomOut,
                       app->zoomIn,
                       app->zoomReset,
                       app->presentation,
                       app->toolbarPosition,
                       app->classTools,
                       app->pageGallery,
                       app->timerMinutes,
                       app->timerToggle,
                       app->timerLabel,
                       app->help,
                       app->imageButton,
                       app->pdfImport})
    ShowWindow(control, (app->classroom||app->fullscreen) ? SW_HIDE : SW_SHOWNA);
  if (app->fullscreen) {
    GetWindowPlacement(app->window, &app->placement);
    app->windowStyle = GetWindowLongPtrW(app->window, GWL_STYLE);
    SetWindowLongPtrW(app->window, GWL_STYLE,
                      WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(app->window, MONITOR_DEFAULTTONEAREST),
                    &monitor);
    SetWindowPos(
        app->window, HWND_TOP, monitor.rcMonitor.left, monitor.rcMonitor.top,
        monitor.rcMonitor.right - monitor.rcMonitor.left,
        monitor.rcMonitor.bottom - monitor.rcMonitor.top, SWP_FRAMECHANGED);
  } else {
    SetWindowLongPtrW(app->window, GWL_STYLE, app->windowStyle);
    SetWindowPlacement(app->window, &app->placement);
    SetWindowPos(app->window, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
  }
  layout(app);
  SetFocus(app->canvas);
  InvalidateRect(app->canvas, nullptr, FALSE);
}
void timerUpdate(App *app) {
  if (app->timerEnd) {
    const auto now = GetTickCount64();
    app->timerRemaining = now < app->timerEnd ? app->timerEnd - now : 0;
    if (!app->timerRemaining) {
      app->timerEnd = 0;
      SetWindowTextW(app->timerToggle, L"Start timer");
      report(app, L"Classroom timer finished.");
    }
  }
  const auto seconds = (app->timerRemaining + 999) / 1000;
  wchar_t value[50]{};
  swprintf_s(value, L"%02llu:%02llu",
             static_cast<unsigned long long>(seconds / 60),
             static_cast<unsigned long long>(seconds % 60));
  SetWindowTextW(app->timerLabel, value);
}
void timerToggle(App *app) {
  if (app->timerEnd) {
    timerUpdate(app);
    app->timerEnd = 0;
    SetWindowTextW(app->timerToggle, L"Resume timer");
    return;
  }
  if (!app->timerRemaining) {
    size_t used = 0;
    auto value = controlText(app->timerMinutes);
    auto minutes = std::stoull(value, &used);
    if (!minutes || minutes > 720 || used != value.size())
      throw std::runtime_error("Enter timer minutes from 1 to 720.");
    app->timerRemaining = minutes * 60000;
  }
  app->timerEnd = GetTickCount64() + app->timerRemaining;
  SetWindowTextW(app->timerToggle, L"Pause timer");
  timerUpdate(app);
}
INT_PTR CALLBACK calculatorDialog(HWND dialog,UINT message,WPARAM wparam,LPARAM){
  if(message==WM_INITDIALOG){
    auto choice=GetDlgItem(dialog,2002);
    for(auto label:{L"Add (+)",L"Subtract (−)",L"Multiply (×)",L"Divide (÷)"})
      SendMessageW(choice,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
    SendMessageW(choice,CB_SETCURSEL,0,0);
    SetDlgItemTextW(dialog,2001,L"0");SetDlgItemTextW(dialog,2003,L"0");
    return TRUE;
  }
  if(message==WM_COMMAND){
    if(LOWORD(wparam)==IDCANCEL){EndDialog(dialog,IDCANCEL);return TRUE;}
    if(LOWORD(wparam)==2005){
      try{
        auto parse=[&](int id){auto value=controlText(GetDlgItem(dialog,id));size_t used=0;double number=std::stod(value,&used);if(used!=value.size())throw std::runtime_error("Invalid number.");return number;};
        auto selection=SendMessageW(GetDlgItem(dialog,2002),CB_GETCURSEL,0,0);
        double answer=teachingCalculation(parse(2001),parse(2003),static_cast<unsigned>(selection));
        std::wostringstream display;display<<std::setprecision(12)<<answer;
        SetDlgItemTextW(dialog,2004,display.str().c_str());
      }catch(const std::exception&){SetDlgItemTextW(dialog,2004,L"Invalid input or division by zero.");}
      return TRUE;
    }
  }
  return FALSE;
}
void captureCurrentDisplay(App* app){
  if(app->capturing||app->importing||app->drawing)return;
  MONITORINFO monitor{sizeof(monitor)};
  if(!GetMonitorInfoW(MonitorFromWindow(app->window,MONITOR_DEFAULTTONEAREST),&monitor)){
    report(app,L"Unable to locate the current monitor.");return;
  }
  if(MessageBoxW(app->window,L"Capture the current display into a new page for annotation? The captured image stays in this document.",
                 L"Capture display",MB_YESNO|MB_ICONQUESTION)!=IDYES)return;
  app->captureRegion=monitor.rcMonitor;app->capturing=true;
  ShowWindow(app->window,SW_MINIMIZE);
  if(!SetTimer(app->window,3,350,nullptr)){app->capturing=false;ShowWindow(app->window,SW_RESTORE);report(app,L"Unable to schedule screen capture.");}
}
void finishDisplayCapture(App* app){
  KillTimer(app->window,3);app->capturing=false;
  HDC screen=GetDC(nullptr);
  try{
    auto bytes=captureImage(screen,app->captureRegion);
    ReleaseDC(nullptr,screen);screen=nullptr;
    auto candidate=app->board;candidate.addPage();
    candidate.insertImageBytes(std::move(bytes),{0,0},Width,Height);
    app->board=std::move(candidate);changed(app);
    report(app,L"Display captured. Annotate the new page using drawing tools.");
  }catch(const std::exception& exception){if(screen)ReleaseDC(nullptr,screen);error(app,exception);}
  ShowWindow(app->window,SW_RESTORE);SetForegroundWindow(app->window);
}
void selectClassroomTool(App *app, Tool tool) {
  SendMessageW(app->tools,CB_SETCURSEL,static_cast<int>(tool),0);
  command(app,ToolChoice);
}
void togglePanel(App *app, Panel panel) {
  app->panel=app->panel==panel?Panel::None:panel;
  layout(app);
  refreshClassroom(app);
  if(app->panel==Panel::Annotation)SetFocus(app->annotation);
}
void paperColor(App *app,uint32_t color) {
  auto old=app->board.page().background;
  auto light=[](uint32_t c){return ((c>>16)&255)+((c>>8)&255)+(c&255)>384;};
  if(light(old)!=light(color) && (app->ink==0xffffff||app->ink==0x131722||app->ink==0x382598))
    app->ink=light(color)?0x131722:0xffffff;
  app->board.setBackground(color,app->board.page().pattern);
  changed(app);report(app,L"Board color selected.");
}
void classroomMenu(App *app,int id,std::initializer_list<std::pair<int,const wchar_t*>> entries) {
  app->panel=Panel::None;layout(app);
  HMENU menu=CreatePopupMenu();
  for(auto [action,label]:entries)
    AppendMenuW(menu,MF_STRING,action,label);
  RECT bounds{};GetWindowRect(GetDlgItem(app->window,id),&bounds);
  auto choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|
      (app->toolbarBottom?TPM_BOTTOMALIGN:TPM_TOPALIGN),
      bounds.left,app->toolbarBottom?bounds.top:bounds.bottom,0,app->window,nullptr);
  DestroyMenu(menu);
  if(choice)command(app,choice);
}
void command(App *app, int id) {
  if (app->importing) {
    report(app, L"Wait for PDF import to finish.");
    return;
  }
  if(inkIndex(id)>=0){
    app->ink=inkPalette[inkIndex(id)];app->erasing=false;refresh(app);report(app,L"Ink color selected.");return;
  }
  if(id>=ClassroomSize&&id<ClassroomSize+static_cast<int>(strokeSizes.size())){
    SendMessageW(app->size,TBM_SETPOS,TRUE,strokeSizes[id-ClassroomSize]);refreshClassroom(app);return;
  }
  if(id>=ClassroomPenMode&&id<ClassroomPenMode+3){
    selectClassroomTool(app,static_cast<Tool>(id-ClassroomPenMode));return;
  }
  if(id>=ClassroomPaper&&id<ClassroomPaper+static_cast<int>(paperPalette.size())){
    paperColor(app,paperPalette[id-ClassroomPaper]);return;
  }
  if(id>=ClassroomPattern&&id<ClassroomPattern+5){
    app->board.setBackground(app->board.page().background,static_cast<Pattern>(id-ClassroomPattern));
    changed(app);return;
  }
  if(id>=ClassroomTool&&id<=ClassroomTool+static_cast<int>(Tool::SendBack)){
    auto tool=static_cast<Tool>(id-ClassroomTool);
    app->panel=tool==Tool::Text||tool==Tool::Sticky?Panel::Annotation:Panel::None;
    selectClassroomTool(app,tool);if(app->panel==Panel::Annotation)SetFocus(app->annotation);return;
  }
  switch (id) {
  case ClassroomFile:
    classroomMenu(app,id,{{NewDocument,L"New whiteboard"},{Open,L"Open whiteboard…"},{Save,L"Save whiteboard"},{PNG,L"Export PNG…"},{PDF,L"Export PDF…"},{Clear,L"Clear page…"},{Help,L"Help and About"},{ClassroomEditor,L"Switch workspace"},{IDCANCEL,L"Close application"}});
    break;
  case IDCANCEL:SendMessageW(app->window,WM_CLOSE,0,0);break;
  case ClassroomSelect:
    classroomMenu(app,id,{{ClassroomTool+11,L"Move object"},{ClassroomTool+12,L"Scale object"},{ClassroomTool+13,L"Rotate object"},{ClassroomTool+18,L"Bring to front"},{ClassroomTool+19,L"Send to back"}});
    break;
  case ClassroomPen:
    if(app->erasing||app->tool>Tool::Highlighter)selectClassroomTool(app,Tool::Freehand);
    togglePanel(app,Panel::Pen);break;
  case ClassroomErase:
    command(app,Erase);togglePanel(app,Panel::Eraser);break;
  case ClassroomText:
    classroomMenu(app,id,{{ClassroomTool+8,L"Text"},{ClassroomTool+9,L"Sticky note"}});break;
  case ClassroomShapes:
    classroomMenu(app,id,{{ClassroomTool+3,L"Line"},{ClassroomTool+4,L"Arrow"},{ClassroomTool+5,L"Rectangle"},{ClassroomTool+6,L"Circle / ellipse"},{ClassroomTool+7,L"Triangle"}});break;
  case ClassroomInsert:
    classroomMenu(app,id,{{InsertImage,L"Insert image…"},{ImportPdf,L"Import PDF…"},{CaptureDisplay,L"Capture display for annotation"}});break;
  case ClassroomTools:
    classroomMenu(app,id,{{ClassroomTool+10,L"Laser pointer"},{ClassroomTool+14,L"Compass"},{ClassroomTool+15,L"Measure"},{ClassroomTool+16,L"Ruler"},{ClassroomTool+17,L"Protractor"},{ClassroomCalculator,L"Calculator"},{ClassroomTimer,L"Timer"},{ZoomIn,L"Zoom in"},{ZoomOut,L"Zoom out"},{ZoomReset,L"Fit canvas"},{ToolbarPosition,L"Move toolbar"}});break;
  case ClassroomTimer:togglePanel(app,Panel::Timer);break;
  case ClassroomUndo:command(app,Undo);break;
  case ClassroomRedo:command(app,Redo);break;
  case ClassroomBackground:togglePanel(app,Panel::Background);break;
  case ClassroomPrevious:command(app,Previous);break;
  case ClassroomNext:command(app,Next);break;
  case ClassroomPages:togglePanel(app,Panel::Pages);break;
  case ClassroomAdd:command(app,NewPage);break;
  case ClassroomScreen:command(app,Presentation);break;
  case ClassroomEditor:
    app->panel=Panel::None;
    if(app->fullscreen)presentation(app);
    app->classroom=!app->classroom;
    showEditor(app,!app->classroom);layout(app);refresh(app);break;
  case ClassroomCustom:command(app,ColorPicker);break;
  case ClassroomPaperCustom:command(app,Background);break;
  case Pen:
    app->erasing = false;
    app->tool = Tool::Freehand;
    SendMessageW(app->tools, CB_SETCURSEL, 0, 0);
    refresh(app);
    layout(app);
    break;
  case Erase:
    app->erasing = true;
    refresh(app);
    break;
  case ColorPicker: {
    static COLORREF custom[16]{};
    CHOOSECOLORW color{sizeof(color)};
    color.hwndOwner = app->window;
    color.lpCustColors = custom;
    color.rgbResult =
        RGB((app->ink >> 16) & 255, (app->ink >> 8) & 255, app->ink & 255);
    color.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (ChooseColorW(&color)) {
      app->ink = (static_cast<uint32_t>(GetRValue(color.rgbResult)) << 16) |
                 (static_cast<uint32_t>(GetGValue(color.rgbResult)) << 8) |
                 GetBValue(color.rgbResult);
      app->erasing = false;
      refresh(app);
    }
    break;
  }
  case ClassTools: {
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,ClassroomCalculator,L"Classroom calculator");
    AppendMenuW(menu,MF_STRING,CaptureDisplay,L"Capture display for annotation");
    RECT bounds{};GetWindowRect(app->classTools,&bounds);
    auto choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,bounds.left,bounds.bottom,0,app->window,nullptr);
    DestroyMenu(menu);if(choice)command(app,choice);
    break;
  }
  case CaptureDisplay:captureCurrentDisplay(app);break;
  case ClassroomCalculator:
    DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(200),app->window,calculatorDialog,0);
    break;
  case PageGallery: {
    auto index = SendMessageW(app->pageGallery, CB_GETCURSEL, 0, 0);
    if (index >= 0 && static_cast<size_t>(index) < app->board.pageCount()) {
      app->board.setPage(static_cast<size_t>(index));
      refresh(app);
    }
    break;
  }
  case ToolChoice: {
    auto index = SendMessageW(app->tools, CB_GETCURSEL, 0, 0);
    if (index >= 0 && index <= static_cast<int>(Tool::SendBack)) {
      app->tool = static_cast<Tool>(index);
      app->erasing = false;
      refresh(app);
      layout(app);
    }
    break;
  }
  case Background: {
    static COLORREF custom[16]{};
    auto value = app->board.page().background;
    CHOOSECOLORW color{sizeof(color)};
    color.hwndOwner = app->window;
    color.lpCustColors = custom;
    color.rgbResult = RGB((value >> 16) & 255, (value >> 8) & 255, value & 255);
    color.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (ChooseColorW(&color)) {
      paperColor(app, (static_cast<uint32_t>(GetRValue(color.rgbResult)) << 16) |
              (static_cast<uint32_t>(GetGValue(color.rgbResult)) << 8) |
              GetBValue(color.rgbResult));
    }
    break;
  }
  case PatternChoice: {
    auto index = SendMessageW(app->pattern, CB_GETCURSEL, 0, 0);
    if (index >= 0 && index <= 4) {
      app->board.setBackground(app->board.page().background,
                               static_cast<Pattern>(index));
      changed(app);
    }
    break;
  }
  case Duplicate:
    app->board.duplicatePage();
    changed(app);
    break;
  case MoveLeft:
    app->board.movePage(-1);
    changed(app);
    break;
  case MoveRight:
    app->board.movePage(1);
    changed(app);
    break;
  case ZoomOut:
    app->zoom = std::max(1.0f, app->zoom * .8f);
    if (app->zoom == 1)
      app->panX = app->panY = 0;
    refresh(app);
    report(app,
           L"Zoom: " +
               std::to_wstring(static_cast<int>(std::round(app->zoom * 100))) +
               L"% of fit");
    break;
  case ZoomIn:
    app->zoom = std::min(4.0f, app->zoom * 1.25f);
    refresh(app);
    report(app,
           L"Zoom: " +
               std::to_wstring(static_cast<int>(std::round(app->zoom * 100))) +
               L"% of fit");
    break;
  case ZoomReset:
    app->zoom = 1;
    app->panX = app->panY = 0;
    refresh(app);
    report(app, L"Canvas fitted to window.");
    break;
  case Presentation:
    presentation(app);
    break;
  case ToolbarPosition:
    app->toolbarBottom = !app->toolbarBottom;
    SetWindowTextW(app->toolbarPosition,
                   app->toolbarBottom ? L"Tools above" : L"Tools below");
    layout(app);
    break;
  case TimerToggle:
    timerToggle(app);
    break;
  case Theme:
    app->dark = !app->dark;
    if (app->pageBrush)
      DeleteObject(app->pageBrush);
    if (app->inputBrush)
      DeleteObject(app->inputBrush);
    app->pageBrush = CreateSolidBrush(app->dark ? RGB(18, 30, 43) : RGB(255, 255, 255));
    app->inputBrush = CreateSolidBrush(app->dark ? RGB(33, 49, 64) : RGB(255, 255, 255));
    SetWindowTextW(app->theme, app->dark ? L"Light" : L"Dark");
    RedrawWindow(app->window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    break;
  case Help:
    MessageBoxW(app->window,
                L"Phoneway Digital Whiteboard 1.5.0\n\nUse the classroom dock or tool selector "
                L"for brush, highlighter, shapes, "
                L"text, sticky notes and laser. Enter annotation text before "
                L"clicking the canvas. Mouse wheel "
                L"zooms; middle-button drag pans.\n\nPage Up / Down: classroom pages. Ctrl+S Save | Ctrl+O Open "
                L"| Ctrl+Z Undo | Ctrl+Y Redo | F11 "
                L"Fullscreen | F10 Switch workspace | Esc Dismiss panel or exit fullscreen.\n\nPHONEWAY TECHNICAL "
                L"INSTITUTE",
                L"Help and About", MB_OK | MB_ICONINFORMATION);
    break;
  case Undo:
    app->board.undo();
    changed(app);
    break;
  case Redo:
    app->board.redo();
    changed(app);
    break;
  case Clear:
    if (MessageBoxW(app->window,
                    L"Clear the current page? You can undo this action.",
                    L"Clear page", MB_YESNO | MB_ICONQUESTION) == IDYES) {
      app->board.clear();
      changed(app);
    }
    break;
  case NewPage: {
    auto background=app->board.page().background;auto pattern=app->board.page().pattern;
    app->board.addPage();
    if(app->classroom)app->board.setBackground(background,pattern);
    changed(app);
    break;
  }
  case Previous:
    if (app->board.index() > 0) {
      app->board.setPage(app->board.index() - 1);
      refresh(app);
    }
    break;
  case Next:
    if (app->board.index() + 1 < app->board.pageCount()) {
      app->board.setPage(app->board.index() + 1);
      refresh(app);
    }
    break;
  case NewDocument:
    if (confirmChanges(app)) {
      app->board = Board{};
      if(app->classroom){app->board.setBackground(paperPalette[1],Pattern::Plain);app->ink=0xffffff;}
      app->document.clear();
      app->dirty = false;
      refresh(app);
      report(app, L"New whiteboard.");
    }
    break;
  case Open: {
    auto path =
        fileDialog(app, false, L"Phoneway Whiteboard (*.pwb)\0*.pwb\0", L"pwb");
    if (!path.empty() && confirmChanges(app)) {
      auto opened = Board::load(path);
      app->board = std::move(opened);
      app->document = path;
      app->dirty = false;
      refresh(app);
      report(app, L"Whiteboard opened.");
    }
    break;
  }
  case Save:
    saveBoard(app);
    break;
  case PNG: {
    auto path = fileDialog(app, true, L"PNG image (*.png)\0*.png\0", L"png");
    if (!path.empty()) {
      app->board.exportPng(path);
      report(app, L"Current page exported to PNG.");
    }
    break;
  }
  case InsertImage: {
    auto path = fileDialog(
        app, false,
        L"Images (*.png;*.jpg;*.jpeg;*.bmp)\0*.png;*.jpg;*.jpeg;*.bmp\0",
        L"png");
    if (!path.empty()) {
      app->board.insertImage(path, {160, 120}, 650, 450);
      changed(app);
      report(app, L"Image inserted on the current page.");
    }
    break;
  }
  case ImportPdf: {
    auto path =
        fileDialog(app, false, L"PDF document (*.pdf)\0*.pdf\0", L"pdf");
    startPdfImport(app, path);
    break;
  }
  case PDF: {
    auto path = fileDialog(app, true, L"PDF document (*.pdf)\0*.pdf\0", L"pdf");
    if (!path.empty()) {
      app->board.exportPdf(path);
      report(app, L"All pages exported to PDF.");
    }
    break;
  }
  }
}
void rounded(Graphics& g,RectF bounds,REAL radius,Color color) {
  GraphicsPath path;
  REAL d=radius*2;
  path.AddArc(bounds.X,bounds.Y,d,d,180,90);
  path.AddArc(bounds.GetRight()-d,bounds.Y,d,d,270,90);
  path.AddArc(bounds.GetRight()-d,bounds.GetBottom()-d,d,d,0,90);
  path.AddArc(bounds.X,bounds.GetBottom()-d,d,d,90,90);
  path.CloseFigure();
  SolidBrush brush(color);g.FillPath(&brush,&path);
}
void drawClassroom(App* app,const DRAWITEMSTRUCT& item) {
  int id=static_cast<int>(item.CtlID);
  Graphics g(item.hDC);g.SetSmoothingMode(SmoothingModeAntiAlias);
  float width=static_cast<float>(item.rcItem.right),height=static_cast<float>(item.rcItem.bottom);
  float dpi=static_cast<float>(GetDpiForWindow(app->window))/96.0f;
  Color boardColor(0xff000000u|app->board.page().background);
  g.Clear(boardColor);
  Color surface(255,39,43,58),active(255,95,74,174),textColor(255,238,240,249);
  bool disabled=(item.itemState&ODS_DISABLED)!=0;
  bool selected=(id==ClassroomPen&&!app->erasing&&app->tool<=Tool::Highlighter)||
    (id==ClassroomErase&&app->erasing)||(id==ClassroomBackground&&app->panel==Panel::Background)||
    (id==ClassroomPages&&app->panel==Panel::Pages)||
    (id==ClassroomSelect&&objectTool(app->tool))||
    (id==ClassroomShapes&&shapeTool(app->tool))||
    (id==ClassroomText&&(app->tool==Tool::Text||app->tool==Tool::Sticky));
  if(id>=ClassroomPenMode&&id<ClassroomPenMode+3)
    selected=!app->erasing&&static_cast<int>(app->tool)==id-ClassroomPenMode;
  if(id>=ClassroomSize&&id<ClassroomSize+5)
    selected=brushWidth(app)==strokeSizes[id-ClassroomSize];
  if(id>=ClassroomPattern&&id<ClassroomPattern+5)
    selected=static_cast<int>(app->board.page().pattern)==id-ClassroomPattern;
  if(inkIndex(id)>=0) selected=app->ink==inkPalette[inkIndex(id)];
  if(id>=ClassroomPaper&&id<ClassroomPaper+6) selected=app->board.page().background==paperPalette[id-ClassroomPaper];
  Color fill=selected||item.itemState&ODS_SELECTED?active:surface;
  if(id==ClassroomPanel)fill=Color(255,27,31,44);
  rounded(g,RectF(1,1,width-2,height-2),std::min(12*dpi,height/3),fill);
  FontFamily family(L"Segoe UI");
  auto label=[&](const std::wstring& value,RectF box,float size,Color tone, bool center=true) {
    Font font(&family,size,FontStyleRegular,UnitPixel);
    StringFormat format;format.SetAlignment(center?StringAlignmentCenter:StringAlignmentNear);
    format.SetLineAlignment(StringAlignmentCenter);format.SetTrimming(StringTrimmingEllipsisCharacter);
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    SolidBrush brush(tone);g.DrawString(value.c_str(),-1,&font,box,&format,&brush);
  };
  Color ink=disabled?Color(255,112,119,137):textColor;
  if(id==ClassroomPanel)return;
  if(id==ClassroomInfo){
    label(L"PHONEWAY  /  CLASSROOM",RectF(12*dpi,2*dpi,width-24*dpi,height*.48f),15*dpi,Color(255,190,178,255),false);
    label(controlText(app->status),RectF(12*dpi,height*.48f,width-24*dpi,height*.48f),12*dpi,textColor,false);return;
  }
  if((inkIndex(id)>=0)||(id>=ClassroomPaper&&id<ClassroomPaper+6)){
    uint32_t color=inkIndex(id)<0?paperPalette[id-ClassroomPaper]:inkPalette[inkIndex(id)];
    float r=std::min(width,height)*.28f;
    SolidBrush brush(Color(0xff000000u|color));
    g.FillEllipse(&brush,width/2-r,height/2-r,r*2,r*2);
    Gdiplus::Pen ring(selected?Color(255,201,185,255):Color(255,128,137,155),selected?3*dpi:1*dpi);
    g.DrawEllipse(&ring,width/2-r-2,height/2-r-2,r*2+4,r*2+4);
  }else if(id>=ClassroomSize&&id<ClassroomSize+5){
    float radius=std::min(height*.27f,2*dpi+static_cast<float>(strokeSizes[id-ClassroomSize])*.22f*dpi);
    SolidBrush dot(ink);g.FillEllipse(&dot,width/2-radius,height*.37f-radius,2*radius,2*radius);
    label(controlText(item.hwndItem),RectF(0,height*.62f,width,height*.34f),11*dpi,ink);
  }else if(id>=ClassroomFile&&id<=ClassroomEditor){
    auto state=g.Save();float scale=std::min(width/42,height/64);
    g.TranslateTransform(width/2,height*.38f);g.ScaleTransform(scale,scale);
    Gdiplus::Pen pen(ink,2.2f);pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    auto line=[&](float x,float y,float u,float v){g.DrawLine(&pen,x,y,u,v);};
    auto rect=[&](float x,float y,float u,float v){g.DrawRectangle(&pen,x,y,u,v);};
    switch(id){
      case ClassroomFile:line(-11,-7,11,-7);line(-11,0,11,0);line(-11,7,11,7);break;
      case ClassroomSelect:line(-8,-11,-8,10);line(-8,-11,9,4);line(-8,10,-2,4);line(-2,4,9,4);break;
      case ClassroomPen:line(-9,10,8,-10);line(-9,10,-11,12);line(4,-12,10,-6);line(-9,10,-2,8);break;
      case ClassroomErase:line(-10,4,2,-10);line(2,-10,11,-2);line(11,-2,0,10);line(0,10,-5,10);line(-5,10,-10,4);break;
      case ClassroomText:line(-10,-9,10,-9);line(0,-9,0,10);line(-4,10,4,10);break;
      case ClassroomShapes:rect(-11,-10,13,13);g.DrawEllipse(&pen,0.0f,0.0f,14.0f,14.0f);break;
      case ClassroomInsert:rect(-11,-10,22,20);line(-9,7,-3,1);line(-3,1,2,6);line(2,6,7,0);line(7,0,10,4);break;
      case ClassroomTools:rect(-11,-4,22,15);rect(-5,-9,10,5);line(-11,2,11,2);break;
      case ClassroomUndo:case ClassroomRedo:{float d=id==ClassroomUndo?1.0f:-1.0f;line(-10*d,-2,-3*d,-9);line(-10*d,-2,-3*d,5);g.DrawArc(&pen,-8.0f,-3.0f,20.0f,18.0f,id==ClassroomUndo?210.0f:180.0f,130.0f);break;}
      case ClassroomBackground:rect(-10,-10,20,20);line(-10,0,10,0);line(0,-10,0,10);break;
      case ClassroomPrevious:line(5,-9,-5,0);line(-5,0,5,9);break;
      case ClassroomNext:line(-5,-9,5,0);line(5,0,-5,9);break;
      case ClassroomPages:rect(-9,-9,17,18);line(-4,-4,4,-4);line(-4,1,4,1);break;
      case ClassroomAdd:g.DrawEllipse(&pen,-10.0f,-10.0f,20.0f,20.0f);line(-5,0,5,0);line(0,-5,0,5);break;
      case ClassroomScreen:rect(-11,-8,22,16);line(0,8,0,12);line(-5,12,5,12);break;
      case ClassroomEditor:rect(-11,-9,22,18);line(-4,-9,-4,9);line(-4,-3,11,-3);break;
    }
    g.Restore(state);
    label(controlText(item.hwndItem),RectF(2,height*.68f,width-4,height*.28f),std::min(12*dpi,width/5.5f),ink);
    if(id==ClassroomPen&&selected){SolidBrush marker(Color(0xff000000u|app->ink));g.FillEllipse(&marker,width-12*dpi,5*dpi,7*dpi,7*dpi);}
  }else label(controlText(item.hwndItem),RectF(2,0,width-4,height),std::min(13*dpi,width/7),ink);
  if(item.itemState&ODS_FOCUS) {RECT r=item.rcItem;InflateRect(&r,-4,-4);DrawFocusRect(item.hDC,&r);}
}
LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  auto app = reinterpret_cast<App *>(GetWindowLongPtrW(window, GWLP_USERDATA));
  try {
    switch (message) {
    case WM_CREATE: {
      app = new App{};
      app->window = window;
      SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
      updateFonts(app, GetDpiForWindow(window));
      app->brand = control(app, L"STATIC", L"PHONEWAY TECHNICAL INSTITUTE", 0);
      app->heading = control(app, L"STATIC", L"Digital Whiteboard", 0);
      SendMessageW(app->heading, WM_SETFONT,
                   reinterpret_cast<WPARAM>(app->title), TRUE);
      auto button = [&](int id, const wchar_t *label,
                        DWORD style = BS_PUSHBUTTON) {
        return control(app, L"BUTTON", label, WS_TABSTOP | style, id);
      };
      app->pen = button(Pen, L"Pen", BS_AUTORADIOBUTTON | BS_PUSHLIKE);
      app->erase = button(Erase, L"Eraser", BS_AUTORADIOBUTTON | BS_PUSHLIKE);
      app->color = button(ColorPicker, L"Color…");
      app->size = control(app, TRACKBAR_CLASSW, L"Brush thickness",
                          WS_TABSTOP | TBS_AUTOTICKS, Thickness);
      SendMessageW(app->size, TBM_SETRANGE, TRUE, MAKELONG(2, 50));
      SendMessageW(app->size, TBM_SETPOS, TRUE, 6);
      SendMessageW(app->size, TBM_SETTICFREQ, 8, 0);
      app->undo = button(Undo, L"Undo");
      app->redo = button(Redo, L"Redo");
      app->clear = button(Clear, L"Clear…");
      app->add = button(NewPage, L"New page");
      app->prev = button(Previous, L"Previous");
      app->next = button(Next, L"Next");
      app->newDoc = button(NewDocument, L"New");
      app->open = button(Open, L"Open…");
      app->save = button(Save, L"Save");
      app->png = button(PNG, L"Export PNG");
      app->pdf = button(PDF, L"Export PDF");
      app->imageButton = button(InsertImage, L"Insert image");
      app->pdfImport = button(ImportPdf, L"Import PDF");
      app->classTools=button(ClassTools,L"Class tools");
      app->pageGallery =
          control(app, L"COMBOBOX", L"",
                  WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED |
                      CBS_HASSTRINGS | WS_VSCROLL,
                  PageGallery);
      SendMessageW(app->pageGallery, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1),
                   26);
      SendMessageW(app->pageGallery, CB_SETITEMHEIGHT, 0, 72);
      SendMessageW(app->pageGallery, CB_SETDROPPEDWIDTH, 225, 0);
      app->tools =
          control(app, L"COMBOBOX", L"",
                  WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, ToolChoice);
      for (const auto *tool :
           {L"Freehand pen", L"Brush", L"Highlighter", L"Line", L"Arrow",
            L"Rectangle", L"Ellipse / circle", L"Triangle", L"Text",
            L"Sticky note", L"Laser pointer", L"Move object", L"Scale object",
            L"Rotate object", L"Compass circle", L"Measure distance/angle", L"Ruler guide", L"Protractor guide", L"Bring to front", L"Send to back"})
        SendMessageW(app->tools, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(tool));
      SendMessageW(app->tools, CB_SETCURSEL, 0, 0);
      app->annotation = control(app, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL,
                                AnnotationText, WS_EX_CLIENTEDGE);
      SendMessageW(app->annotation, EM_SETCUEBANNER, TRUE,
                   reinterpret_cast<LPARAM>(L"Annotation text"));
      SendMessageW(app->annotation, EM_SETLIMITTEXT, 1024, 0);
      app->background = button(Background, L"Background…");
      app->pattern = control(app, L"COMBOBOX", L"",
                             WS_TABSTOP | CBS_DROPDOWNLIST, PatternChoice);
      for (const auto *pattern : {L"Plain", L"Grid", L"Ruled", L"Dots", L"Iso grid"})
        SendMessageW(app->pattern, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(pattern));
      app->duplicate = button(Duplicate, L"Duplicate");
      app->moveLeft = button(MoveLeft, L"Left");
      app->moveRight = button(MoveRight, L"Right");
      app->zoomOut = button(ZoomOut, L"−");
      app->zoomIn = button(ZoomIn, L"+");
      app->zoomReset = button(ZoomReset, L"Fit canvas");
      app->presentation = button(Presentation, L"Presentation");
      app->toolbarPosition = button(ToolbarPosition, L"Tools below");
      app->timerMinutes = control(app, L"EDIT", L"5", WS_TABSTOP | ES_NUMBER,
                                  TimerMinutes, WS_EX_CLIENTEDGE);
      app->timerToggle = button(TimerToggle, L"Start timer");
      app->timerLabel = control(app, L"STATIC", L"00:00", 0, TimerLabel);
      app->help = button(Help, L"Help");
      app->theme = button(Theme, L"Light");
      app->canvas = control(app, canvasClass, L"Whiteboard drawing area",
                            WS_TABSTOP | WS_CLIPSIBLINGS, Canvas, WS_EX_CLIENTEDGE);
      RegisterPointerInputTarget(app->canvas, PT_TOUCH);
      RegisterPointerInputTarget(app->canvas, PT_PEN);
      app->pageLabel = control(app, L"STATIC", L"", 0, PageLabel);
      const wchar_t* dockLabels[]={L"File",L"Select",L"Pen",L"Eraser",L"Text",L"Shapes",L"Insert",L"Tools",L"Undo",L"Redo",L"Board",L"Previous",L"1 / 1",L"Next",L"New page",L"Screen",L"Editor"};
      auto classroomButton=[&](int id,const wchar_t* label){
        auto hwnd=control(app,L"BUTTON",label,WS_TABSTOP|BS_OWNERDRAW|WS_CLIPSIBLINGS,id);
        app->classroomControls.push_back(hwnd);ShowWindow(hwnd,SW_HIDE);
      };
      for(int i=0;i<17;++i)classroomButton(ClassroomFile+i,dockLabels[i]);
      auto classroomSurface=[&](int id,const wchar_t* label){
        auto hwnd=control(app,L"STATIC",label,SS_OWNERDRAW|WS_CLIPSIBLINGS,id);
        app->classroomControls.push_back(hwnd);ShowWindow(hwnd,SW_HIDE);
      };
      classroomSurface(ClassroomPanel,L"Tool settings");
      classroomSurface(ClassroomInfo,L"Phoneway classroom");
      classroomButton(ClassroomPaperCustom,L"Custom background color…");
      classroomButton(ClassroomCustom,L"Custom");
      for(int i=0;i<3;++i)classroomButton(ClassroomPenMode+i, i==0?L"Pen":i==1?L"Brush":L"Highlight");
      for(int i=0;i<5;++i)classroomButton(ClassroomSize+i,std::to_wstring(strokeSizes[i]).c_str());
      const wchar_t* colors[]={L"White",L"Graphite",L"Yellow",L"Coral",L"Red",L"Orchid",L"Lavender",L"Blue",L"Ice",L"Cyan",L"Mint",L"Green",L"Lime",L"Orange",L"Silver",L"Violet"};
      for(int i=0;i<16;++i)classroomButton(ClassroomColor+i,colors[i]);
      const wchar_t* extraColors[]={L"Rose",L"Magenta",L"Brick",L"Umber",L"Lemon",L"Emerald",L"Cobalt",L"Black"};
      for(int i=0;i<8;++i)classroomButton(ExtraInk+i,extraColors[i]);
      const wchar_t* papers[]={L"Plain",L"Grid",L"Ruled",L"Dots",L"Iso grid"};
      for(int i=0;i<5;++i)classroomButton(ClassroomPattern+i,papers[i]);
      const wchar_t* paperNames[]={L"Midnight",L"Black",L"Chalkboard",L"White",L"Paper",L"Cool gray"};
      for(int i=0;i<6;++i)classroomButton(ClassroomPaper+i,paperNames[i]);
      app->status = control(app, L"STATIC",
                            L"Draw with your mouse, pen or touch.", 0, Status);
      SetTimer(window, 1, 10000, nullptr);
      SetTimer(window, 2, 250, nullptr);
      layout(app);
      refresh(app);
      return 0;
    }
    case WM_DPICHANGED:
      if(app){
        updateFonts(app,HIWORD(wparam));
        const auto suggested=reinterpret_cast<const RECT*>(lparam);
        if(!app->fullscreen)SetWindowPos(window,nullptr,suggested->left,suggested->top,
          suggested->right-suggested->left,suggested->bottom-suggested->top,SWP_NOZORDER|SWP_NOACTIVATE);
        layout(app);
      }
      return 0;
    case WM_SIZE:
      if (app) {
        app->cacheDirty = true;
        layout(app);
      }
      return 0;
    case WM_ERASEBKGND:
      if (app) {
        RECT r{};
        GetClientRect(window, &r);
        HDC dc = reinterpret_cast<HDC>(wparam);
        if(app->classroom){
          auto c=app->board.page().background;auto brush=CreateSolidBrush(RGB((c>>16)&255,(c>>8)&255,c&255));
          FillRect(dc,&r,brush);DeleteObject(brush);return 1;
        }
        FillRect(dc, &r, app->pageBrush);
        r.bottom = MulDiv(76,GetDpiForWindow(window),96);
        FillRect(dc, &r, app->headerBrush);
        return 1;
      }

      break;
    case WM_DRAWITEM:
      if(app && !app->classroom && wparam==ClassroomEditor){
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(lparam);
        phoneway_ui::drawButton(item,RGB(100,71,173),false,true);return TRUE;
      }
      if(app && wparam>=ClassroomFile && wparam<ClassroomTool){
        drawClassroom(app,*reinterpret_cast<const DRAWITEMSTRUCT*>(lparam));return TRUE;
      }
      if (app && wparam == PageGallery) {
        const auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(lparam);
        bool selected = (item.itemState & ODS_SELECTED) != 0;
        HBRUSH fill = CreateSolidBrush(selected ? (app->dark ? RGB(56, 73, 99) : RGB(225, 219, 250))
                                                : (app->dark ? RGB(33, 49, 64) : RGB(255, 255, 255)));
        FillRect(item.hDC, &item.rcItem, fill);
        DeleteObject(fill);
        if (item.itemID >= app->board.pageCount())
          return TRUE;
        RECT text = item.rcItem;
        auto label = L"Page " + std::to_wstring(item.itemID + 1);
        if (!(item.itemState & ODS_COMBOBOXEDIT)) {
          Graphics graphics(item.hDC);
          auto state = graphics.Save();
          graphics.TranslateTransform(static_cast<float>(text.left + 4),
                                      static_cast<float>(text.top + 4));
          graphics.ScaleTransform(105 / Width, 64 / Height);
          graphics.SetClip(RectF(0, 0, Width, Height));
          app->board.paintPageAt(item.itemID, graphics);
          graphics.Restore(state);
          text.left += 118;
        }
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, app->dark ? RGB(236, 241, 247) : RGB(42, 31, 73));
        DrawTextW(item.hDC, label.c_str(), -1, &text,
                  DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        if (item.itemState & ODS_FOCUS)
          DrawFocusRect(item.hDC, &item.rcItem);
        return TRUE;
      }
      if (app &&
          reinterpret_cast<DRAWITEMSTRUCT *>(lparam)->CtlType == ODT_BUTTON) {
        const auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(lparam);
        bool header = item.CtlID == InsertImage || item.CtlID == ImportPdf ||
                      item.CtlID == NewDocument || item.CtlID == Open ||
                      item.CtlID == Save || item.CtlID == PNG;
        phoneway_ui::drawButton(item, RGB(100, 71, 173), header || app->dark || item.CtlID == Theme || item.CtlID == Help,
                                item.CtlID == Save || item.CtlID == ImportPdf ||
                                    item.CtlID == Presentation);
        return TRUE;
      }
      break;
    case WM_CTLCOLORSTATIC:
      if (app && (reinterpret_cast<HWND>(lparam) == app->brand ||
                  reinterpret_cast<HWND>(lparam) == app->heading)) {
        HDC dc = reinterpret_cast<HDC>(wparam);
        SetBkColor(dc, RGB(19, 41, 58));
        SetTextColor(dc, RGB(248, 250, 252));
        return reinterpret_cast<LRESULT>(app->headerBrush);
      }
      if (app) {
        HDC dc = reinterpret_cast<HDC>(wparam);
        SetBkColor(dc, app->dark ? RGB(18, 30, 43) : RGB(255, 255, 255));
        SetTextColor(dc, app->dark ? RGB(236, 241, 247) : RGB(26, 44, 62));
        return reinterpret_cast<LRESULT>(app->pageBrush);
      }
      break;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
      if (app) {
        HDC dc = reinterpret_cast<HDC>(wparam);
        SetBkColor(dc, app->dark ? RGB(33, 49, 64) : RGB(255, 255, 255));
        SetTextColor(dc, app->dark ? RGB(236, 241, 247) : RGB(26, 44, 62));
        return reinterpret_cast<LRESULT>(app->inputBrush);
      }
      break;
    case WM_GETMINMAXINFO:
      {int dpi=GetDpiForWindow(window);
      auto limits=reinterpret_cast<MINMAXINFO *>(lparam);
      MONITORINFO monitor{sizeof(monitor)};
      GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);
      limits->ptMinTrackSize={std::min<LONG>(MulDiv(app&&app->classroom?900:1280,dpi,96),monitor.rcWork.right-monitor.rcWork.left),
                             std::min<LONG>(MulDiv(app&&app->classroom?520:740,dpi,96),monitor.rcWork.bottom-monitor.rcWork.top)};}
      return 0;
    case WM_COMMAND:
      if (app &&
          (HIWORD(wparam) == BN_CLICKED ||
           ((LOWORD(wparam) == ToolChoice || LOWORD(wparam) == PatternChoice ||
             LOWORD(wparam) == PageGallery) &&
            HIWORD(wparam) == CBN_SELCHANGE)))
        command(app, LOWORD(wparam));
      return 0;
    case WM_TIMER:
      if (app) {
        if (wparam == 1)
          autosave(app);
        else if (wparam == 2)
          timerUpdate(app);
        else if(wparam==3 && app->capturing)finishDisplayCapture(app);
      }
      return 0;
    case saveComplete: {
      std::unique_ptr<std::wstring> result(reinterpret_cast<std::wstring *>(lparam));
      if (app) {
        if (app->saveWorker.joinable())
          app->saveWorker.join();
        app->saving = false;
        if (result && !result->empty()) {
          app->dirty = true;
          report(app, *result);
        } else {
          app->recoveryOwned = true;
          report(app, L"Recovery copy saved.");
        }
      }
      return 0;
    }
    case pdfComplete: {
      std::unique_ptr<PdfResult> result(reinterpret_cast<PdfResult *>(lparam));
      if (app->importWorker.joinable())
        app->importWorker.join();
      app->importing = false;
      EnableWindow(app->pdfImport, TRUE);
      if (!result->error.empty()) {
        report(app, result->error);
        return 0;
      }
      Board candidate = app->board;
      const bool empty =
          candidate.pageCount() == 1 && candidate.page().history.empty();
      size_t first = empty ? 0 : candidate.pageCount();
      for (size_t i = 0; i < result->images.size(); ++i) {
        if (!empty || i)
          candidate.addPage();
        candidate.insertImageBytes(std::move(result->images[i]), {0, 0}, Width,
                                   Height);
      }
      candidate.setPage(first);
      app->board = std::move(candidate);
      changed(app);
      report(app,
             L"PDF pages imported. Draw or annotate on the imported pages.");
      return 0;
    }
    case WM_CLOSE:
      if (app && app->importing) {
        report(app, L"Wait for PDF import to finish before closing.");
        return 0;
      }
      if (app && !confirmChanges(app))
        return 0;
      break;
    case WM_DESTROY:
      KillTimer(window, 1);
      KillTimer(window, 2);
      KillTimer(window, 3);
      SetWindowLongPtrW(window, GWLP_USERDATA, 0);
      delete app;
      PostQuitMessage(0);
      return 0;
    }
  } catch (const std::exception &exception) {
    if (app)
      error(app, exception);
    return message == WM_CREATE ? -1 : 0;
  }
  return DefWindowProcW(window, message, wparam, lparam);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
  bool editor=false, classroomWindow=false, openedDocument=false;
  int argc=0;
  wchar_t **argv=CommandLineToArgvW(GetCommandLineW(),&argc);
  for(int i=1;argv&&i+1<argc;i+=2){
    if(std::wstring_view(argv[i])==L"--workspace"){
      editor=std::wstring_view(argv[i+1])==L"editor";
      classroomWindow=std::wstring_view(argv[i+1])==L"window";
    }
  }
  SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  GdiplusStartupInput gdip;
  ULONG_PTR token = 0;
  if (GdiplusStartup(&token, &gdip, nullptr) != Ok)
    return 1;
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_BAR_CLASSES};
  InitCommonControlsEx(&controls);
  WNDCLASSW canvas{};
  canvas.lpfnWndProc = canvasProc;
  canvas.hInstance = instance;
  canvas.hCursor = LoadCursorW(nullptr, IDC_CROSS);
  canvas.lpszClassName = canvasClass;
  RegisterClassW(&canvas);
  WNDCLASSW cls{};
  cls.lpfnWndProc = proc;
  cls.hInstance = instance;
  cls.lpszClassName = L"PhonewayDigitalWhiteboard";
  cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
  cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  if (!RegisterClassW(&cls))
    return 1;
  int initialWidth=1280,initialHeight=850;
  if(!editor){
    int dpi=GetDpiForSystem();initialWidth=MulDiv(1280,dpi,96);initialHeight=MulDiv(850,dpi,96);
  }
  HWND window = CreateWindowExW(
      0, cls.lpszClassName, L"Phoneway Digital Whiteboard",
      WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, initialWidth,
      initialHeight, nullptr, nullptr, instance, nullptr);
  if (!window)
    return 1;
  auto app = reinterpret_cast<App *>(GetWindowLongPtrW(window, GWLP_USERDATA));
  std::filesystem::path importPath;
  try {
    if (argv) {
      for (int i = 1; i + 1 < argc; i += 2) {
        if (std::wstring_view(argv[i]) == L"--workspace") {
          editor=std::wstring_view(argv[i+1])==L"editor";
          classroomWindow=std::wstring_view(argv[i+1])==L"window";
        } else if (std::wstring_view(argv[i]) == L"--recovery")
          app->recovery = argv[i + 1];
        else if (std::wstring_view(argv[i]) == L"--document")
          app->document = argv[i + 1];
        else if (std::wstring_view(argv[i]) == L"--import-pdf")
          importPath = argv[i + 1];
      }
      LocalFree(argv);
    }
    if (app->recovery.empty()) {
      PWSTR path = nullptr;
      if (SUCCEEDED(
              SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path))) {
        std::filesystem::path folder =
            std::filesystem::path(path) / L"Phoneway" / L"Whiteboard";
        CoTaskMemFree(path);
        std::filesystem::create_directories(folder);
        app->recovery = folder / L"recovery.pwb";
      }
    }
    if (!app->document.empty() && std::filesystem::exists(app->document)) {
      app->board = Board::load(app->document);
      openedDocument=true;
      refresh(app);
      report(app, L"Whiteboard opened.");
    } else
      recover(app);
  } catch (const std::exception &exception) {
    error(app, exception);
  }
  if(!editor){
    app->classroom=true;app->toolbarBottom=true;
    if(!openedDocument && !app->dirty && app->board.pageCount()==1 && app->board.page().history.empty())
      app->board.setBackground(paperPalette[1],Pattern::Plain);
    auto color=app->board.page().background;
    app->ink=(((color>>16)&255)+((color>>8)&255)+(color&255)>384)?0x131722:0xffffff;
    layout(app);refresh(app);
  }
  ShowWindow(window, show);
  if(!editor&&!classroomWindow)presentation(app);
  UpdateWindow(window);
  if (!importPath.empty())
    startPdfImport(app, importPath);
  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    if (message.message == WM_KEYDOWN) {
      auto current =
          reinterpret_cast<App *>(GetWindowLongPtrW(window, GWLP_USERDATA));
      if (current) {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        int action = 0;
        if(message.wParam==VK_F10)action=ClassroomEditor;
        else if(message.wParam==VK_ESCAPE && current->classroom && current->panel!=Panel::None){current->panel=Panel::None;layout(current);continue;}
        else if(current->classroom && current->panel==Panel::None && !ctrl &&
                (message.wParam==VK_PRIOR || message.wParam==VK_NEXT)){
          if(!(message.lParam & (1LL<<30)))action=message.wParam==VK_PRIOR?Previous:Next;
          else continue;
        }
        else if (message.wParam == VK_F11 ||
            (message.wParam == VK_ESCAPE && current->fullscreen))
          action = Presentation;
        else if (message.wParam == VK_F1)
          action = Help;
        else if (ctrl && message.wParam == 'S')
          action = Save;
        else if (ctrl && message.wParam == 'O')
          action = Open;
        else if (ctrl && message.wParam == 'Z' &&
                 GetFocus() != current->annotation)
          action = Undo;
        else if (ctrl && message.wParam == 'Y' &&
                 GetFocus() != current->annotation)
          action = Redo;
        if (action) {
          SendMessageW(window, WM_COMMAND, MAKEWPARAM(action, BN_CLICKED), 0);
          continue;
        }
      }
    }
    if (!IsDialogMessageW(window, &message)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  CoUninitialize();
  GdiplusShutdown(token);
  return static_cast<int>(message.wParam);
}
