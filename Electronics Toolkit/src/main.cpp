#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "calculations.h"
#include "history.h"
#include "phoneway_style.h"
#include "report.h"
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <uxtheme.h>
#pragma comment(lib, "uxtheme.lib")

#include <algorithm>
#include <array>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace toolkit;
constexpr wchar_t windowClass[] = L"PhonewayElectronicsToolkitWindow";
constexpr wchar_t previewClass[] = L"PhonewayResistorPreview";
constexpr COLORREF pageColor = RGB(248, 250, 252);
constexpr COLORREF ink = RGB(18, 33, 50);
constexpr COLORREF muted = RGB(72, 90, 109);
constexpr COLORREF accent = RGB(0, 94, 110);
constexpr COLORREF headerColor = RGB(19, 41, 58);
constexpr int navigationId = 100;
constexpr int searchId = 101, categoryId = 102, copyId = 110, resetId = 111,
              historyId = 112, reportId = 113, themeId = 114, helpId = 115,
              printId = 116;
constexpr int inputId = 200;
constexpr int unitId = 300;

struct Controls {
  HWND label{};
  HWND input{};
  HWND unit{};
  bool choice{};
};

struct GdiDelete {
  void operator()(void *handle) const {
    if (handle)
      DeleteObject(handle);
  }
};
using GdiObject = std::unique_ptr<void, GdiDelete>;

class Window {
public:
  explicit Window(HWND handle)
      : handle_(handle), dpi_(GetDpiForWindow(handle)) {}

  void initialize() {
    pageBrush_.reset(CreateSolidBrush(dark_ ? RGB(13, 30, 43) : pageColor));
    controlBrush_.reset(CreateSolidBrush(RGB(32, 51, 65)));
    headerBrush_.reset(CreateSolidBrush(headerColor));
    institute_ =
        control(L"STATIC", L"PHONEWAY TECHNICAL INSTITUTE", SS_LEFT, 0);
    product_ = control(L"STATIC", L"Electronics Toolkit", SS_LEFT, 0);
    offline_ = control(L"STATIC", L"Offline  |  Windows x64", SS_RIGHT, 0);
    navCaption_ = control(L"STATIC", L"SEARCH CALCULATORS", SS_LEFT, 0);
    search_ = control(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, searchId,
                      WS_EX_CLIENTEDGE);

    category_ = control(L"COMBOBOX", L"",
                        WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, categoryId);
    for (const auto *name :
         {L"All categories", L"Basic electrical", L"Resistor engineering",
          L"Capacitors and filters", L"Inductors and AC", L"Semiconductors",
          L"Batteries and charging", L"PCB engineering"})
      SendMessageW(category_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
    SendMessageW(category_, CB_SETCURSEL, 0, 0);
    SetWindowTheme(category_, L"", L"");
    navigation_ =
        control(L"LISTBOX", L"",
                WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                    LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                navigationId, WS_EX_CLIENTEDGE);
    title_ = control(L"STATIC", L"", SS_LEFT, 0);
    help_ = control(L"STATIC", L"", SS_LEFT, 0);
    resultCaption_ = control(L"STATIC", L"RESULTS", SS_LEFT, 0);
    result_ = control(L"EDIT", L"",
                      WS_TABSTOP | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
                          WS_VSCROLL,
                      0, WS_EX_CLIENTEDGE);
    footer_ =
        control(L"STATIC", L"Results update automatically as you enter values.",
                SS_LEFT, 0);
    copy_ = control(L"BUTTON", L"Copy result", WS_TABSTOP, copyId);
    reset_ = control(L"BUTTON", L"Reset", WS_TABSTOP, resetId);
    historyButton_ = control(L"BUTTON", L"History", WS_TABSTOP, historyId);
    reportButton_ = control(L"BUTTON", L"Export report", WS_TABSTOP, reportId);
    themeButton_ = control(L"BUTTON", L"Light", WS_TABSTOP, themeId);
    helpButton_ = control(L"BUTTON", L"Help / About", WS_TABSTOP, helpId);
    printButton_ = control(L"BUTTON", L"Print", WS_TABSTOP, printId);
    wchar_t custom[32768]{};
    DWORD customLength =
        GetEnvironmentVariableW(L"PHONEWAY_ET_HISTORY_FILE", custom, 32768);
    if (customLength && customLength < 32768)
      historyPath_ = custom;
    else {
      PWSTR directory = nullptr;
      if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT,
                                         nullptr, &directory))) {
        historyPath_ = std::filesystem::path(directory) / L"Phoneway" /
                       L"ElectronicsToolkit" / L"history.pth";
        CoTaskMemFree(directory);
      }
    }
    bool historyError = false;
    try {
      if (!historyPath_.empty())
        history_ = phoneway_history::loadHistory(historyPath_);
    } catch (const std::exception &) {
      historyError = true;
      historyPath_.clear();
    }
    rebuildNavigation();
    selectMode(Mode::Ohm);
    if (historyError)
      SetWindowTextW(
          footer_,
          L"Stored history is unreadable. Session history is available.");
    updateFonts();
    SetFocus(navigation_);
  }

  void selectMode(Mode mode) {
    for (auto &field : fields_) {
      DestroyWindow(field.label);
      DestroyWindow(field.input);
      if (field.unit)
        DestroyWindow(field.unit);
    }
    fields_.clear();
    if (preview_) {
      DestroyWindow(preview_);
      preview_ = nullptr;
    }
    mode_ = mode;
    const Calculator &spec = calculator(mode);
    SetWindowTextW(title_, spec.title.c_str());
    SetWindowTextW(help_, spec.help.c_str());
    for (size_t index = 0; index < spec.fields.size(); ++index) {
      const auto &field = spec.fields[index];
      Controls row;
      row.label = control(L"STATIC", field.label.c_str(), SS_LEFT, 0);
      row.choice = !field.choices.empty();
      if (row.choice) {
        row.input = control(L"COMBOBOX", L"",
                            WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                            inputId + static_cast<int>(index));
        for (const auto &choice : field.choices)
          SendMessageW(row.input, CB_ADDSTRING, 0,
                       reinterpret_cast<LPARAM>(choice.c_str()));
        SendMessageW(row.input, CB_SETCURSEL, std::stoi(field.initial), 0);
        SetWindowTheme(row.input, L"", L"");
      } else {
        row.input =
            control(L"EDIT", field.initial.c_str(), WS_TABSTOP | ES_AUTOHSCROLL,
                    inputId + static_cast<int>(index), WS_EX_CLIENTEDGE);
        SendMessageW(row.input, EM_SETLIMITTEXT, 128, 0);
        if (!field.textCode && field.quantity != Quantity::Number)
          row.unit = control(L"COMBOBOX", L"",
                             WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                             unitId + static_cast<int>(index));
        if (row.unit) {
          for (const auto &unit : units(field.quantity))
            SendMessageW(row.unit, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(unit.label.data()));
          SendMessageW(row.unit, CB_SETCURSEL, field.initialUnit, 0);
          SetWindowTheme(row.unit, L"", L"");
        }
      }
      fields_.push_back(row);
    }
    if (mode_ == Mode::Bands || mode_ == Mode::Bands3 ||
        mode_ == Mode::Bands5 || mode_ == Mode::Bands6)
      preview_ = control(previewClass, L"Resistor band preview", 0, 0);
    // Place the dynamic controls before the result in the keyboard navigation
    // order.
    SetWindowPos(resultCaption_, HWND_BOTTOM, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(result_, HWND_BOTTOM, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(footer_, HWND_BOTTOM, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    applyFonts();
    layout();
    update();
  }

  void update() {
    const auto &specs = calculator(mode_).fields;
    if (fields_.size() != specs.size())
      return;
    try {
      historyShown_ = false;
      SetWindowTextW(historyButton_, L"History");
      std::vector<Value> values;
      std::wstring inputs;
      std::optional<Result> special;
      for (size_t index = 0; index < fields_.size(); ++index) {
        const auto &row = fields_[index];
        const auto &field = specs[index];
        if (row.choice) {
          const auto choice = SendMessageW(row.input, CB_GETCURSEL, 0, 0);
          values.push_back(
              choice == CB_ERR ? Value{} : Value{static_cast<double>(choice)});
          if (choice >= 0)
            inputs += field.label + L": " +
                      field.choices.at(static_cast<size_t>(choice)) + L"\r\n";
        } else {
          std::array<wchar_t, 129> buffer{};
          GetWindowTextW(row.input, buffer.data(),
                         static_cast<int>(buffer.size()));
          if (field.textCode) {
            special = calculateSmd(buffer.data());
            inputs += field.label + L": " + buffer.data() + L"\r\n";
            continue;
          }
          if (!row.unit) {
            values.push_back(parseInput(buffer.data(), 1, field.allowZero));
            inputs += field.label + L": " + buffer.data() + L"\r\n";
            continue;
          }
          const auto choice = SendMessageW(row.unit, CB_GETCURSEL, 0, 0);
          if (choice == CB_ERR)
            throw std::invalid_argument("Select an engineering unit.");
          values.push_back(parseInput(
              buffer.data(),
              units(field.quantity).at(static_cast<size_t>(choice)).factor,
              field.allowZero));
          inputs +=
              field.label + L": " +
              (buffer[0] ? std::wstring(buffer.data()) : L"Blank") + L" " +
              std::wstring(
                  units(field.quantity).at(static_cast<size_t>(choice)).label) +
              L"\r\n";
        }
      }
      auto result = special ? std::move(*special) : calculate(mode_, values);
      std::wstring content = result.error;
      for (const auto &reading : result.readings) {
        if (!content.empty())
          content += L"\r\n";
        content += reading.label + L"    " + formatReading(reading);
      }
      lastResult_ = content;
      if (result.error.empty()) {
        lastReport_ =
            L"PHONEWAY TECHNICAL INSTITUTE\r\n" + calculator(mode_).title +
            L"\r\n\r\nFormula and assumptions\r\n" + calculator(mode_).help +
            L"\r\n\r\nInputs\r\n" + inputs + L"\r\nResults\r\n" + content;
        if (history_.empty() || history_.back() != lastReport_) {
          if (history_.size() >= 30)
            history_.erase(history_.begin());
          history_.push_back(lastReport_);
          historyDirty_ = true;
          SetTimer(handle_, 1, 700, nullptr);
        }
        content += L"\r\n\r\nCalculation inputs\r\n" + inputs;
        EnableWindow(copy_, TRUE);
        EnableWindow(reportButton_, TRUE);
        EnableWindow(printButton_, TRUE);
      } else {
        lastReport_.clear();
        EnableWindow(copy_, FALSE);
        EnableWindow(reportButton_, FALSE);
        EnableWindow(printButton_, FALSE);
      }
      SetWindowTextW(result_, content.c_str());
    } catch (const std::exception &exception) {
      const std::string message(exception.what());
      const std::wstring display(message.begin(), message.end());
      SetWindowTextW(result_, display.c_str());
      lastReport_.clear();
      EnableWindow(copy_, FALSE);
      EnableWindow(reportButton_, FALSE);
      EnableWindow(printButton_, FALSE);
    }
    if (preview_)
      InvalidateRect(preview_, nullptr, TRUE);
  }

  void command(WPARAM parameter) {
    int id = LOWORD(parameter);
    int notification = HIWORD(parameter);
    if (id == navigationId && notification == LBN_SELCHANGE) {
      const auto selected = SendMessageW(navigation_, LB_GETCURSEL, 0, 0);
      if (selected >= 0 && static_cast<size_t>(selected) < visibleModes_.size())
        selectMode(visibleModes_[static_cast<size_t>(selected)]);
    } else if ((id == searchId && notification == EN_CHANGE) ||
               (id == categoryId && notification == CBN_SELCHANGE))
      rebuildNavigation();
    else if (id == copyId && notification == BN_CLICKED)
      copyResult();
    else if (id == resetId && notification == BN_CLICKED)
      selectMode(mode_);
    else if (id == historyId && notification == BN_CLICKED)
      showHistory();
    else if (id == reportId && notification == BN_CLICKED)
      exportReport();
    else if (id == printId && notification == BN_CLICKED)
      printReport();
    else if (id == themeId && notification == BN_CLICKED)
      toggleTheme();
    else if (id == helpId && notification == BN_CLICKED)
      showHelp();
    else if ((id >= inputId && id < inputId + 6 &&
              (notification == EN_CHANGE || notification == CBN_SELCHANGE)) ||
             (id >= unitId && id < unitId + 6 &&
              notification == CBN_SELCHANGE)) {
      update();
    }
  }

  int px(int value) const { return MulDiv(value, static_cast<int>(dpi_), 96); }

  void layout() {
    RECT client{};
    GetClientRect(handle_, &client);
    const int width = MulDiv(client.right, 96, static_cast<int>(dpi_));
    const int height = MulDiv(client.bottom, 96, static_cast<int>(dpi_));
    const int contentX = 302;
    const int contentWidth = width - contentX - 30;
    move(institute_, 26, 13, 360, 22);
    move(product_, 24, 37, 480, 42);
    move(offline_, width - 470, 32, 210, 28);
    move(themeButton_, width - 248, 30, 104, 32);
    move(helpButton_, width - 136, 30, 112, 32);
    move(navCaption_, 24, 114, 250, 22);
    move(search_, 24, 140, 250, 32);
    move(category_, 24, 181, 250, 230);
    move(navigation_, 24, 222, 250, height - 255);
    move(title_, contentX, 111, contentWidth, 39);
    move(help_, contentX, 158, contentWidth, 92);
    int y = 256;
    for (const auto &row : fields_) {
      move(row.label, contentX, y + 5, 200, 29);
      const int available = contentWidth - 207;
      if (row.choice || !row.unit)
        move(row.input, contentX + 207, y, available, row.choice ? 210 : 31);
      else {
        move(row.input, contentX + 207, y, available - 110, 31);
        move(row.unit, contentX + 207 + available - 102, y, 102, 180);
      }
      y += 38;
    }
    if (preview_) {
      move(preview_, contentX, y, contentWidth, 56);
      y += 62;
    }
    y += 8;
    move(resultCaption_, contentX, y, contentWidth, 22);
    y += 28;
    move(result_, contentX, y, contentWidth, height - y - 82);
    int x = contentX;
    for (auto [button, size] :
         {std::pair{copy_, 100}, std::pair{reset_, 76},
          std::pair{historyButton_, 94}, std::pair{reportButton_, 118},
          std::pair{printButton_, 62}}) {
      move(button, x, height - 73, size, 30);
      x += size + 7;
    }
    move(footer_, contentX, height - 34, contentWidth, 25);
    InvalidateRect(handle_, nullptr, TRUE);
  }

  void paint() {
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(handle_, &paint);
    RECT client{};
    GetClientRect(handle_, &client);
    FillRect(dc, &client, static_cast<HBRUSH>(pageBrush_.get()));
    RECT header{0, 0, client.right, px(93)};
    FillRect(dc, &header, static_cast<HBRUSH>(headerBrush_.get()));
    RECT stripe{0, px(93), client.right, px(97)};
    GdiObject stripeBrush(CreateSolidBrush(accent));
    FillRect(dc, &stripe, static_cast<HBRUSH>(stripeBrush.get()));
    EndPaint(handle_, &paint);
  }

  LRESULT color(HDC dc, HWND child) {
    if (child == institute_ || child == product_ || child == offline_) {
      SetBkColor(dc, headerColor);
      SetTextColor(dc,
                   child == product_ ? RGB(255, 255, 255) : RGB(182, 218, 224));
      return reinterpret_cast<LRESULT>(headerBrush_.get());
    }
    if (child == result_) {
      SetBkColor(dc, dark_ ? RGB(32, 51, 65) : RGB(255, 255, 255));
      SetTextColor(dc, dark_ ? RGB(121, 239, 230) : accent);
      return reinterpret_cast<LRESULT>(dark_ ? controlBrush_.get()
                                             : GetStockObject(WHITE_BRUSH));
    }
    SetBkColor(dc, dark_ ? RGB(13, 30, 43) : pageColor);
    SetTextColor(dc,
                 dark_ ? RGB(229, 237, 245) : (child == title_ ? ink : muted));
    return reinterpret_cast<LRESULT>(pageBrush_.get());
  }

  LRESULT inputColor(HDC dc) {
    SetBkColor(dc, dark_ ? RGB(32, 51, 65) : RGB(255, 255, 255));
    SetTextColor(dc, dark_ ? RGB(235, 245, 250) : ink);
    return reinterpret_cast<LRESULT>(dark_ ? controlBrush_.get()
                                           : GetStockObject(WHITE_BRUSH));
  }

  void drawNavigation(const DRAWITEMSTRUCT &item) {
    if (item.itemID >= visibleModes_.size())
      return;
    bool selected = (item.itemState & ODS_SELECTED) != 0;
    GdiObject brush(CreateSolidBrush(
        selected ? RGB(0, 102, 115)
                 : (dark_ ? RGB(25, 44, 58) : RGB(255, 255, 255))));
    FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(brush.get()));
    if (selected) {
      RECT stripe = item.rcItem;
      stripe.right = stripe.left + px(4);
      GdiObject highlight(CreateSolidBrush(RGB(60, 220, 213)));
      FillRect(item.hDC, &stripe, static_cast<HBRUSH>(highlight.get()));
    }
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, (selected || dark_) ? RGB(248, 250, 252) : ink);
    RECT textRect = item.rcItem;
    textRect.left += px(12);
    textRect.right -= px(6);
    const auto &name = calculator(visibleModes_[item.itemID]).title;
    DrawTextW(item.hDC, name.c_str(), -1, &textRect,
              DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (item.itemState & ODS_FOCUS)
      DrawFocusRect(item.hDC, &item.rcItem);
  }
  void drawControlButton(const DRAWITEMSTRUCT &item) {
    const bool headerButton = item.CtlID == themeId || item.CtlID == helpId;
    phoneway_ui::drawButton(item, RGB(0, 105, 119), dark_ || headerButton,
                            item.CtlID == copyId || item.CtlID == reportId);
  }

  bool shortcut(const MSG &message) {
    if (message.message != WM_KEYDOWN)
      return false;
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (ctrl && message.wParam == 'F') {
      SetFocus(search_);
      return true;
    }
    if (ctrl && message.wParam == 'R') {
      selectMode(mode_);
      return true;
    }
    if (ctrl && message.wParam == 'P') {
      printReport();
      return true;
    }
    if (ctrl && message.wParam == 'S') {
      exportReport();
      return true;
    }
    if (message.wParam == VK_F1) {
      showHelp();
      return true;
    }
    return false;
  }

  void paintPreview(HWND preview) {
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(preview, &paint);
    RECT rect{};
    GetClientRect(preview, &rect);
    FillRect(dc, &rect, static_cast<HBRUSH>(pageBrush_.get()));
    if (fields_.size() >= 3 && fields_.size() <= 6) {
      const auto x = [&](int value) {
        return rect.right / 2 + px(value - 185);
      };
      const auto y = [&](int value) {
        return rect.bottom / 2 + px(value - 28);
      };
      GdiObject lead(CreatePen(PS_SOLID, px(5), RGB(140, 145, 148)));
      HGDIOBJ oldPen = SelectObject(dc, lead.get());
      MoveToEx(dc, x(0), y(28), nullptr);
      LineTo(dc, x(370), y(28));
      SelectObject(dc, oldPen);
      GdiObject body(CreateSolidBrush(RGB(234, 213, 169)));
      HGDIOBJ oldBrush = SelectObject(dc, body.get());
      RoundRect(dc, x(42), y(5), x(328), y(51), px(25), px(25));
      SelectObject(dc, oldBrush);
      constexpr int positions[] = {78, 126, 174, 273};
      constexpr int toleranceColors[] = {1, 2, 5, 6, 7, 8, 10, 11};
      constexpr int coefficientColors[] = {1, 2, 3, 4, 6, 7};
      for (size_t i = 0; i < fields_.size(); ++i) {
        int selected = static_cast<int>(
            SendMessageW(fields_[i].input, CB_GETCURSEL, 0, 0));
        if (selected < 0)
          continue;
        if (i == 0)
          ++selected;
        if ((mode_ == Mode::Bands && i == 3) ||
            ((mode_ == Mode::Bands5 || mode_ == Mode::Bands6) && i == 4))
          selected = toleranceColors[selected];
        if (mode_ == Mode::Bands6 && i == 5)
          selected = coefficientColors[selected];
        const auto color = bandColors().at(static_cast<size_t>(selected));
        GdiObject brush(CreateSolidBrush(
            RGB((color >> 16) & 255, (color >> 8) & 255, color & 255)));
        const int position =
            mode_ == Mode::Bands ? positions[i] : 70 + static_cast<int>(i) * 42;
        RECT band{x(position), y(6), x(position + 18), y(50)};
        FillRect(dc, &band, static_cast<HBRUSH>(brush.get()));
      }
    }
    EndPaint(preview, &paint);
  }

  void flushHistory() {
    if (!historyDirty_ || historyPath_.empty())
      return;
    try {
      phoneway_history::saveHistory(historyPath_, history_);
      historyDirty_ = false;
    } catch (const std::exception &) {
      SetWindowTextW(footer_,
                     L"Unable to persist history. Session history is available.");
    }
  }
  void dpiChanged(UINT dpi, const RECT &rect) {
    dpi_ = dpi;
    updateFonts();
    SetWindowPos(handle_, nullptr, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
    layout();
  }

private:
  HWND handle_;
  UINT dpi_;
  Mode mode_ = Mode::Ohm;
  HWND institute_{}, product_{}, offline_{}, navCaption_{}, navigation_{},
      title_{}, help_{}, resultCaption_{}, result_{}, footer_{}, preview_{},
      search_{}, category_{}, copy_{}, reset_{}, historyButton_{},
      reportButton_{}, themeButton_{}, helpButton_{}, printButton_{};
  std::vector<Controls> fields_;
  std::vector<Mode> visibleModes_;
  std::vector<std::wstring> history_;
  std::filesystem::path historyPath_;
  std::wstring lastReport_, lastResult_;
  bool dark_ = true, historyShown_ = false, historyDirty_ = false;
  GdiObject pageBrush_, headerBrush_, controlBrush_, bodyFont_, headingFont_,
      smallFont_, resultFont_;

  static std::wstring text(HWND control) {
    std::wstring value(static_cast<size_t>(GetWindowTextLengthW(control)) + 1,
                       L'\0');
    GetWindowTextW(control, value.data(), static_cast<int>(value.size()));
    value.resize(wcslen(value.c_str()));
    return value;
  }
  static std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(), towlower);
    return value;
  }
  void rebuildNavigation() {
    if (!navigation_)
      return;
    auto query = lower(text(search_));
    auto selectedCategory = text(category_);
    SendMessageW(navigation_, LB_RESETCONTENT, 0, 0);
    visibleModes_.clear();
    for (size_t index = 0; index < static_cast<size_t>(Mode::Count); ++index) {
      auto mode = static_cast<Mode>(index);
      auto group = std::wstring(category(mode));
      const auto &spec = calculator(mode);
      if (selectedCategory != L"All categories" && !selectedCategory.empty() &&
          selectedCategory != group)
        continue;
      if (!query.empty() &&
          lower(spec.title + L" " + group + L" " + spec.help).find(query) ==
              std::wstring::npos)
        continue;
      visibleModes_.push_back(mode);
      SendMessageW(navigation_, LB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(spec.title.c_str()));
    }
    if (auto found =
            std::find(visibleModes_.begin(), visibleModes_.end(), mode_);
        found != visibleModes_.end())
      SendMessageW(navigation_, LB_SETCURSEL,
                   std::distance(visibleModes_.begin(), found), 0);
    if (visibleModes_.empty())
      SetWindowTextW(footer_, L"No calculators match the search and category.");
    else
      SetWindowTextW(footer_,
                     L"Results update automatically as you enter values.");
  }
  void copyResult() {
    if (lastResult_.empty() || lastReport_.empty())
      return;
    const size_t size = (lastResult_.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!memory)
      return;
    auto bytes = GlobalLock(memory);
    if (!bytes) {
      GlobalFree(memory);
      return;
    }
    std::memcpy(bytes, lastResult_.c_str(), size);
    GlobalUnlock(memory);
    if (!OpenClipboard(handle_)) {
      GlobalFree(memory);
      return;
    }
    bool copied =
        EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
    if (!copied)
      GlobalFree(memory);
    CloseClipboard();
    SetWindowTextW(footer_,
                   copied ? L"Result copied." : L"Unable to copy the result.");
  }
  void showHistory() {
    if (historyShown_) {
      update();
      return;
    }
    historyShown_ = true;
    std::wstring list = L"Recent calculations\r\n\r\n";
    for (auto it = history_.rbegin(); it != history_.rend(); ++it)
      list += *it + L"\r\n\r\n";
    SetWindowTextW(result_, list.c_str());
    SetWindowTextW(historyButton_, L"Live result");
  }
  void showHelp() {
    MessageBoxW(handle_,
                L"Phoneway Electronics Toolkit 1.4.0\n\nChoose a calculator by "
                L"category or search. "
                L"Formulas and assumptions appear above each input. Select "
                L"units, review the result, "
                L"then copy, export or print a report.\n\nCtrl+F: "
                L"Search\nCtrl+R: Reset\nCtrl+S: Export "
                L"report\nCtrl+P: Print report\nF1: Help\n\nPHONEWAY TECHNICAL "
                L"INSTITUTE",
                L"Help and About", MB_OK | MB_ICONINFORMATION);
  }
  void toggleTheme() {
    dark_ = !dark_;
    pageBrush_.reset(CreateSolidBrush(dark_ ? RGB(13, 30, 43) : pageColor));
    controlBrush_.reset(CreateSolidBrush(RGB(32, 51, 65)));
    SetWindowTextW(themeButton_, dark_ ? L"Light" : L"Dark");
    RedrawWindow(handle_, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
  }
  void printReport() {
    if (lastReport_.empty())
      return;
    PRINTDLGW dialog{sizeof(dialog)};
    dialog.hwndOwner = handle_;
    dialog.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION |
                   PD_USEDEVMODECOPIESANDCOLLATE;
    if (!PrintDlgW(&dialog)) {
      if (CommDlgExtendedError())
        SetWindowTextW(footer_, L"Unable to open the printer.");
      return;
    }
    HDC dc = dialog.hDC;
    int dpiX = GetDeviceCaps(dc, LOGPIXELSX),
        dpiY = GetDeviceCaps(dc, LOGPIXELSY);
    RECT area{dpiX / 2, dpiY / 2, GetDeviceCaps(dc, HORZRES) - dpiX / 2,
              GetDeviceCaps(dc, VERTRES) - dpiY / 2};
    GdiObject font(CreateFontW(-MulDiv(11, dpiY, 72), 0, 0, 0, FW_NORMAL, 0, 0,
                               0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI"));
    auto original = SelectObject(dc, font.get());
    DOCINFOW document{sizeof(document), L"Phoneway Calculation Report"};
    bool ok = StartDocW(dc, &document) > 0;
    size_t offset = 0;
    while (ok && offset < lastReport_.size()) {
      ok = StartPage(dc) > 0;
      if (!ok)
        break;
      size_t low = offset + 1, high = lastReport_.size(), fit = offset;
      while (low <= high) {
        const size_t mid = low + (high - low) / 2;
        RECT measured = area;
        DrawTextW(dc, lastReport_.c_str() + offset, static_cast<int>(mid - offset), &measured,
                  DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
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
        fit = std::min(lastReport_.size(), offset + 1);
      RECT page = area;
      ok = DrawTextW(dc, lastReport_.c_str() + offset, static_cast<int>(fit - offset), &page,
                     DT_WORDBREAK | DT_NOPREFIX) > 0 &&
           EndPage(dc) > 0;
      offset = fit;
    }
    if (ok)
      ok = EndDoc(dc) > 0;
    else
      AbortDoc(dc);
    SelectObject(dc, original);
    DeleteDC(dc);
    if (dialog.hDevMode)
      GlobalFree(dialog.hDevMode);
    if (dialog.hDevNames)
      GlobalFree(dialog.hDevNames);
    SetWindowTextW(footer_, ok ? L"Report sent to the selected printer."
                               : L"Unable to print the complete report.");
  }
  void exportReport() {
    if (lastReport_.empty())
      return;
    wchar_t path[32768] = L"Phoneway-calculation";
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = handle_;
    dialog.lpstrFilter =
        L"Text report (*.txt)\0*.txt\0PDF report (*.pdf)\0*.pdf\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = 32768;
    dialog.nFilterIndex = 1;
    dialog.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&dialog))
      return;
    auto destination = std::filesystem::path(path);
    bool pdf = dialog.nFilterIndex == 2;
    auto extension = destination.extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   towlower);
    if (extension.empty()) {
      destination += pdf ? L".pdf" : L".txt";
      if (std::filesystem::exists(destination) &&
          MessageBoxW(handle_, L"Replace the existing report?",
                      L"Export report", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    } else if (extension == L".pdf")
      pdf = true;
    else if (extension == L".txt")
      pdf = false;
    else {
      SetWindowTextW(footer_, L"Choose a .txt or .pdf extension.");
      return;
    }
    std::string data;
    if (pdf) {
      try {
        data = makePdfReport(lastReport_);
      } catch (const std::exception &error) {
        std::string message = error.what();
        SetWindowTextW(footer_,
                       std::wstring(message.begin(), message.end()).c_str());
        return;
      }
    } else {
      const int count = WideCharToMultiByte(
          CP_UTF8, 0, lastReport_.data(), static_cast<int>(lastReport_.size()),
          nullptr, 0, nullptr, nullptr);
      if (count <= 0) {
        SetWindowTextW(footer_, L"Report encoding failed.");
        return;
      }
      data.resize(static_cast<size_t>(count));
      WideCharToMultiByte(CP_UTF8, 0, lastReport_.data(),
                          static_cast<int>(lastReport_.size()), data.data(),
                          count, nullptr, nullptr);
    }
    auto temporary =
        destination.parent_path() /
        (L".phoneway-report-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()) + L".tmp");
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
      SetWindowTextW(footer_, L"Unable to create report.");
      return;
    }
    DWORD written = 0;
    bool ok = WriteFile(file, data.data(), static_cast<DWORD>(data.size()),
                        &written, nullptr) &&
              written == data.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (ok)
      ok = MoveFileExW(temporary.c_str(), destination.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok)
      DeleteFileW(temporary.c_str());
    SetWindowTextW(footer_,
                   ok ? L"Report exported." : L"Unable to save report.");
  }

  HWND control(const wchar_t *type, const wchar_t *text, DWORD style, int id,
               DWORD extended = 0) {
    style = phoneway_ui::styledButton(type, style);
    HWND result = CreateWindowExW(
        extended, type, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0,
        handle_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleW(nullptr), nullptr);
    if (!result)
      throw std::runtime_error("Unable to create a calculator control.");
    return result;
  }

  void move(HWND window, int x, int y, int width, int height) const {
    if (window)
      MoveWindow(window, px(x), px(y), px((std::max)(width, 1)),
                 px((std::max)(height, 1)), TRUE);
  }

  GdiObject font(int points, int weight) const {
    return GdiObject(CreateFontW(
        -MulDiv(points, static_cast<int>(dpi_), 72), 0, 0, 0, weight, FALSE,
        FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI"));
  }

  void setFont(HWND window, const GdiObject &chosen) const {
    if (window && chosen)
      SendMessageW(window, WM_SETFONT, reinterpret_cast<WPARAM>(chosen.get()),
                   TRUE);
  }

  void applyFonts() {
    for (HWND window : {navigation_, help_, search_, category_})
      setFont(window, bodyFont_);
    for (HWND window :
         {institute_, offline_, navCaption_, resultCaption_, footer_})
      setFont(window, smallFont_);
    for (HWND window : {title_, product_})
      setFont(window, headingFont_);
    setFont(result_, resultFont_);
    for (HWND button : {copy_, reset_, historyButton_, reportButton_,
                        printButton_, themeButton_, helpButton_})
      setFont(button, smallFont_);
    for (const auto &row : fields_) {
      setFont(row.label, bodyFont_);
      setFont(row.input, bodyFont_);
      setFont(row.unit, bodyFont_);
    }
    SendMessageW(navigation_, LB_SETITEMHEIGHT, 0, px(40));
  }

  void updateFonts() {
    // Keep the former fonts alive until all controls have received the
    // replacements.
    auto oldBody = std::move(bodyFont_), oldHeading = std::move(headingFont_);
    auto oldSmall = std::move(smallFont_), oldResult = std::move(resultFont_);
    bodyFont_ = font(13, FW_NORMAL);
    headingFont_ = font(23, FW_SEMIBOLD);
    smallFont_ = font(10, FW_SEMIBOLD);
    resultFont_ = font(14, FW_SEMIBOLD);
    applyFonts();
  }
};

LRESULT CALLBACK previewProc(HWND hwnd, UINT message, WPARAM wparam,
                             LPARAM lparam) {
  if (message == WM_PAINT) {
    auto *window = reinterpret_cast<Window *>(
        GetWindowLongPtrW(GetParent(hwnd), GWLP_USERDATA));
    if (window) {
      window->paintPreview(hwnd);
      return 0;
    }
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wparam,
                            LPARAM lparam) {
  auto *window =
      reinterpret_cast<Window *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  try {
    switch (message) {
    case WM_CREATE: {
      auto instance = std::make_unique<Window>(hwnd);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                        reinterpret_cast<LONG_PTR>(instance.get()));
      try {
        instance->initialize();
      } catch (...) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        throw;
      }
      instance.release();
      return 0;
    }
    case WM_COMMAND:
      if (window)
        window->command(wparam);
      return 0;
    case WM_SIZE:
      if (window)
        window->layout();
      return 0;
    case WM_PAINT:
      if (window) {
        window->paint();
        return 0;
      }
      break;
    case WM_ERASEBKGND:
      return 1;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
      if (window)
        return window->inputColor(reinterpret_cast<HDC>(wparam));
      break;
    case WM_DRAWITEM:
      if (window && wparam == navigationId) {
        window->drawNavigation(*reinterpret_cast<DRAWITEMSTRUCT *>(lparam));
        return TRUE;
      }
      if (window &&
          reinterpret_cast<DRAWITEMSTRUCT *>(lparam)->CtlType == ODT_BUTTON) {
        window->drawControlButton(*reinterpret_cast<DRAWITEMSTRUCT *>(lparam));
        return TRUE;
      }
      break;
    case WM_CTLCOLORSTATIC:
      if (window)
        return window->color(reinterpret_cast<HDC>(wparam),
                             reinterpret_cast<HWND>(lparam));
      break;
    case WM_DPICHANGED:
      if (window)
        window->dpiChanged(HIWORD(wparam), *reinterpret_cast<RECT *>(lparam));
      return 0;
    case WM_TIMER:
      if (window && wparam == 1) {
        KillTimer(hwnd, 1);
        window->flushHistory();
        return 0;
      }
      break;
    case WM_CLOSE:
      if (window)
        window->flushHistory();
      break;
    case WM_GETMINMAXINFO: {
      auto *info = reinterpret_cast<MINMAXINFO *>(lparam);
      UINT dpi = GetDpiForWindow(hwnd);
      info->ptMinTrackSize.x = MulDiv(1050, dpi ? dpi : 96, 96);
      info->ptMinTrackSize.y = MulDiv(760, dpi ? dpi : 96, 96);
      return 0;
    }
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    case WM_NCDESTROY:
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
      delete window;
      break;
    }
  } catch (...) {
    MessageBoxW(hwnd,
                L"The toolkit could not initialize or update its controls.",
                L"Phoneway Electronics Toolkit", MB_OK | MB_ICONERROR);
    return message == WM_CREATE ? -1 : 0;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&controls);
  WNDCLASSW preview{};
  preview.lpfnWndProc = previewProc;
  preview.hInstance = instance;
  preview.lpszClassName = previewClass;
  WNDCLASSW window{};
  window.lpfnWndProc = windowProc;
  window.hInstance = instance;
  window.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  window.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
  window.hbrBackground = CreateSolidBrush(pageColor);
  window.lpszClassName = windowClass;
  if (!RegisterClassW(&preview) || !RegisterClassW(&window))
    return 1;
  const UINT dpi = GetDpiForSystem();
  HWND hwnd = CreateWindowExW(0, windowClass, L"Phoneway Electronics Toolkit",
                              WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                              CW_USEDEFAULT, CW_USEDEFAULT,
                              MulDiv(1160, dpi, 96), MulDiv(810, dpi, 96),
                              nullptr, nullptr, instance, nullptr);
  if (!hwnd)
    return 1;
  ShowWindow(hwnd, show);
  UpdateWindow(hwnd);
  MSG message{};
  BOOL status;
  while ((status = GetMessageW(&message, nullptr, 0, 0)) > 0) {
    auto *toolkit =
        reinterpret_cast<Window *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (toolkit && toolkit->shortcut(message))
      continue;
    if (!IsDialogMessageW(hwnd, &message)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  return status == -1 ? 1 : static_cast<int>(message.wParam);
}
