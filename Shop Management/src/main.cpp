#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <uxtheme.h>
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "dwmapi.lib")

#include "phoneway_style.h"
#include "shop_engine.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <string>
#include <vector>

namespace {

using namespace shop;

constexpr COLORREF pageColor = RGB(248, 250, 252);
constexpr COLORREF darkPage = RGB(18, 30, 43);
constexpr COLORREF darkInput = RGB(33, 49, 64);
constexpr COLORREF ink = RGB(18, 33, 50);
constexpr COLORREF darkInk = RGB(236, 241, 247);
constexpr COLORREF headerColor = RGB(19, 41, 58);
constexpr int navBase = 100;
constexpr int listId = 200;
constexpr int cartId = 201;
constexpr int fieldBase = 300;
constexpr int comboA = 320;
constexpr int comboB = 321;
constexpr int comboDriveId = 322;
constexpr int searchId = 330;
constexpr int searchButtonId = 331;
constexpr int actionBase = 400;
constexpr int themeId = 500;
constexpr int helpId = 501;
constexpr int caseCustomerId = 600;
constexpr int caseShopId = 601;
constexpr int repairCustomerId = 602;
constexpr int repairNumberId = 603;
constexpr int repairBrandId = 604;
constexpr int repairModelId = 605;
constexpr int repairImeiId = 606;
constexpr int repairSnapId = 607;
constexpr int repairNoSnapId = 608;
constexpr int repairClearImeiId = 609;
constexpr int repairAppearanceId = 610;
constexpr int repairIssueId = 611;
constexpr int repairPartId = 612;
constexpr int repairDiagnosisId = 613;
constexpr int repairAmountId = 614;
constexpr int repairDeliveryId = 615;
constexpr int repairSaveId = 616;
constexpr int repairAlertId = 617;
constexpr int repairPrintId = 618;
constexpr int repairExampleId = 619;
constexpr int repairAdvanceId = 620;
constexpr int repairAddPartId = 621;
constexpr int repairPayId = 622;
constexpr int repairCancelId = 623;
constexpr int repairLockId = 624;
constexpr int repairAccessoriesId = 625;
constexpr int repairPaidId = 626;
constexpr int repairLabourId = 627;
constexpr int repairLabelBase = 640;

enum View { DashboardView, CustomersView, InventoryView, SalesView, RepairsView, ReportsView, SettingsView };

struct App {
  HWND window{};
  HWND title{};
  HWND status{};
  HWND nav[7]{};
  HWND labels[6]{};
  HWND fields[6]{};
  HWND comboCustomer{};
  HWND comboProduct{};
  HWND comboDrive{};
  HWND searchField{};
  HWND searchButton{};
  HWND actions[6]{};
  HWND list{};
  HWND cart{};
  HWND theme{};
  HWND help{};
  HWND repairLabels[15]{};
  HWND caseCustomer{};
  HWND caseShop{};
  HWND repairCustomer{};
  HWND repairNumber{};
  HWND repairBrand{};
  HWND repairModel{};
  HWND repairImei{};
  HWND repairSnap{};
  HWND repairNoSnap{};
  HWND repairClearImei{};
  HWND repairAppearance{};
  HWND repairIssue{};
  HWND repairPart{};
  HWND repairDiagnosis{};
  HWND repairAmount{};
  HWND repairDelivery{};
  HWND repairSave{};
  HWND repairAlert{};
  HWND repairPrint{};
  HWND repairExample{};
  HWND repairAdvance{};
  HWND repairAddPart{};
  HWND repairPay{};
  HWND repairCancel{};
  HWND repairLock{};
  HWND repairAccessories{};
  HWND repairPaid{};
  HWND repairLabour{};
  bool repairShop = false;
  bool repairExampleHints = false;
  bool repairSnapped = false;
  std::wstring repairPhoto;
  std::wstring hintBrand = L"Select brand";
  std::wstring hintAppearance = L"Select appearance";
  std::wstring hintIssue = L"Select issue";
  std::wstring hintDelivery = L"Select delivery";
  std::wstring hintProduct = L"Select part";
  HFONT font{};
  HBRUSH pageBrush{};
  HBRUSH headerBrush{};
  HBRUSH inputBrush{};
  bool dark = true;
  int view = DashboardView;
  Shop data;
  std::filesystem::path path;
  std::vector<Line> saleCart;
  std::wstring selectedId;
};

App *appFrom(HWND window) {
  return reinterpret_cast<App *>(GetWindowLongPtrW(window, GWLP_USERDATA));
}

int px(HWND window, int value) {
  return MulDiv(value, static_cast<int>(GetDpiForWindow(window)), 96);
}

void enableDarkModeSupport() {
  HMODULE theme = LoadLibraryW(L"uxtheme.dll");
  if (!theme)
    return;
  using SetPreferredAppMode = int(WINAPI *)(int);
  auto setMode = reinterpret_cast<SetPreferredAppMode>(GetProcAddress(theme, MAKEINTRESOURCEA(135)));
  if (setMode)
    setMode(1);
}

void allowDarkWindow(HWND window, bool dark) {
  if (!window)
    return;
  HMODULE theme = GetModuleHandleW(L"uxtheme.dll");
  if (!theme)
    theme = LoadLibraryW(L"uxtheme.dll");
  if (!theme)
    return;
  using AllowDarkModeForWindow = BOOL(WINAPI *)(HWND, BOOL);
  auto allow = reinterpret_cast<AllowDarkModeForWindow>(GetProcAddress(theme, MAKEINTRESOURCEA(133)));
  if (allow)
    allow(window, dark ? TRUE : FALSE);
}

void themeScrollable(HWND window, bool dark) {
  if (!window)
    return;
  allowDarkWindow(window, dark);
  SetWindowTheme(window, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
  SendMessageW(window, WM_THEMECHANGED, 0, 0);
}

void applyFrame(HWND window, bool dark) {
  BOOL value = dark ? TRUE : FALSE;
  if (FAILED(DwmSetWindowAttribute(window, 20, &value, sizeof(value))))
    DwmSetWindowAttribute(window, 19, &value, sizeof(value));
}

void fitWindow(HWND window) {
  RECT work{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  RECT wr{};
  GetWindowRect(window, &wr);
  const int margin = px(window, 12);
  const int maxW = (work.right - work.left) - margin * 2;
  const int maxH = (work.bottom - work.top) - margin * 2;
  int width = wr.right - wr.left;
  int height = wr.bottom - wr.top;
  if (width > maxW)
    width = maxW;
  if (height > maxH)
    height = maxH;
  int x = wr.left;
  int y = wr.top;
  if (x < work.left + margin)
    x = work.left + margin;
  if (y < work.top + margin)
    y = work.top + margin;
  if (x + width > work.right - margin)
    x = work.right - margin - width;
  if (y + height > work.bottom - margin)
    y = work.bottom - margin - height;
  SetWindowPos(window, nullptr, x, y, width, height, SWP_NOZORDER);
}

bool looksLikeDate(const std::wstring &text) {
  return text.size() >= 10 && text[4] == L'-' && text[7] == L'-';
}

std::wstring textOf(HWND control) {
  const int length = GetWindowTextLengthW(control);
  std::wstring text(static_cast<size_t>(length) + 1, L'\0');
  GetWindowTextW(control, text.data(), length + 1);
  text.resize(static_cast<size_t>(length));
  return text;
}

void setText(HWND control, const std::wstring &text) {
  SetWindowTextW(control, text.c_str());
}

std::wstring money(const App &app, std::int64_t value) {
  return formatMoney(value, app.data.settings.currency);
}

void fail(HWND window, const std::exception &error) {
  MessageBoxA(window, error.what(), "Shop Management", MB_OK | MB_ICONWARNING);
}

LRESULT CALLBACK editProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data);
void fillEntries(App &app, bool rebuildColumns = true);
void layout(App &app);
void fitColumnsForView(App &app);

HWND make(App &app, const wchar_t *cls, const wchar_t *label, DWORD style, int id, DWORD ex = 0) {
  style = phoneway_ui::styledButton(cls, style);
  HWND control = CreateWindowExW(ex, cls, label, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, app.window,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
  SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(app.font), TRUE);
  if (wcscmp(cls, L"EDIT") == 0) {
    SendMessageW(control, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(px(app.window, 8), px(app.window, 8)));
    SetWindowSubclass(control, editProc, 4, reinterpret_cast<DWORD_PTR>(&app));
    SetWindowPos(control, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  }
  return control;
}

const wchar_t hintProp[] = L"PhonewayHint";

bool editHintHidden(HWND window) {
  const HWND focus = GetFocus();
  if (focus == window)
    return true;
  wchar_t cls[16]{};
  const HWND parent = GetParent(window);
  if (parent && GetClassNameW(parent, cls, 16) && wcscmp(cls, L"ComboBox") == 0)
    return focus == parent || SendMessageW(parent, CB_GETDROPPEDSTATE, 0, 0) != 0;
  return false;
}

int editTextHeight(HWND window) {
  HFONT font = reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0));
  HDC dc = GetDC(window);
  HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
  TEXTMETRICW metric{};
  GetTextMetricsW(dc, &metric);
  if (old)
    SelectObject(dc, old);
  ReleaseDC(window, dc);
  return metric.tmHeight;
}

LRESULT CALLBACK editProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
  auto *app = reinterpret_cast<App *>(data);
  if (message == WM_NCDESTROY) {
    auto *hint = static_cast<wchar_t *>(GetPropW(window, hintProp));
    if (hint) {
      RemovePropW(window, hintProp);
      free(hint);
    }
    RemoveWindowSubclass(window, editProc, 4);
  }
  if (message == WM_NCCALCSIZE && (GetWindowLongW(window, GWL_STYLE) & ES_MULTILINE) == 0) {
    const LRESULT result = DefSubclassProc(window, message, wparam, lparam);
    RECT *rect = wparam ? &reinterpret_cast<NCCALCSIZE_PARAMS *>(lparam)->rgrc[0] : reinterpret_cast<RECT *>(lparam);
    const int textH = editTextHeight(window);
    const int clientH = rect->bottom - rect->top;
    if (textH > 0 && clientH > textH) {
      const int pad = (clientH - textH) / 2;
      rect->top += pad;
      rect->bottom -= pad;
    }
    return result;
  }
  const LRESULT result = DefSubclassProc(window, message, wparam, lparam);
  if (message == WM_NCPAINT || message == WM_PAINT) {
    RECT windowRect{};
    RECT clientRect{};
    GetWindowRect(window, &windowRect);
    GetClientRect(window, &clientRect);
    POINT origin{0, 0};
    ClientToScreen(window, &origin);
    const int clientTop = origin.y - windowRect.top;
    const int clientBottom = clientTop + clientRect.bottom;
    const int width = windowRect.right - windowRect.left;
    const int height = windowRect.bottom - windowRect.top;
    HDC dc = GetWindowDC(window);
    HBRUSH brush = app && app->inputBrush ? app->inputBrush : reinterpret_cast<HBRUSH>(GetStockObject(DKGRAY_BRUSH));
    RECT band{1, 1, width - 1, clientTop};
    if (band.bottom > band.top)
      FillRect(dc, &band, brush);
    band.top = clientBottom;
    band.bottom = height - 1;
    if (band.bottom > band.top)
      FillRect(dc, &band, brush);
    ReleaseDC(window, dc);
  }
  if (app && window == app->searchField && message == WM_KEYDOWN && wparam == VK_RETURN) {
    fillEntries(*app);
    layout(*app);
    return 0;
  }
  if (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == WM_SETFONT)
    InvalidateRect(window, nullptr, TRUE);
  if (message == WM_SETFONT)
    SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  if ((message == WM_PAINT || message == WM_PRINTCLIENT) && GetWindowTextLengthW(window) == 0 && !editHintHidden(window)) {
    const auto *hint = static_cast<const wchar_t *>(GetPropW(window, hintProp));
    if (hint && hint[0]) {
      HDC dc = message == WM_PRINTCLIENT ? reinterpret_cast<HDC>(wparam) : GetDC(window);
      RECT rect{};
      GetClientRect(window, &rect);
      rect.left += px(window, 8);
      rect.right -= px(window, 8);
      HFONT font = reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0));
      HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
      SetBkMode(dc, TRANSPARENT);
      SetTextColor(dc, app && app->dark ? RGB(186, 198, 210) : RGB(90, 106, 122));
      const bool multiline = (GetWindowLongW(window, GWL_STYLE) & ES_MULTILINE) != 0;
      if (multiline) {
        rect.top += px(window, 6);
        DrawTextW(dc, hint, -1, &rect, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
      } else {
        DrawTextW(dc, hint, -1, &rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
      }
      if (old)
        SelectObject(dc, old);
      if (message != WM_PRINTCLIENT)
        ReleaseDC(window, dc);
    }
  }
  return result;
}

void setCue(HWND edit, const wchar_t *hint) {
  if (!edit)
    return;
  auto *old = static_cast<wchar_t *>(GetPropW(edit, hintProp));
  if (old) {
    RemovePropW(edit, hintProp);
    free(old);
  }
  const size_t length = wcslen(hint) + 1;
  auto *copy = static_cast<wchar_t *>(malloc(length * sizeof(wchar_t)));
  if (copy) {
    wcscpy_s(copy, length, hint);
    SetPropW(edit, hintProp, copy);
  }
  SendMessageW(edit, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(L""));
  InvalidateRect(edit, nullptr, TRUE);
}

void setComboCue(HWND combo, const wchar_t *hint) {
  COMBOBOXINFO info{sizeof(info)};
  if (combo && GetComboBoxInfo(combo, &info) && info.hwndItem) {
    setCue(info.hwndItem, hint);
    SendMessageW(info.hwndItem, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(px(combo, 8), px(combo, 8)));
    SetWindowSubclass(info.hwndItem, editProc, 4, reinterpret_cast<DWORD_PTR>(appFrom(GetParent(combo))));
    SetWindowPos(info.hwndItem, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  }
}

std::filesystem::path shopDataDir() {
  PWSTR directory = nullptr;
  std::filesystem::path dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &directory))) {
    dir = std::filesystem::path(directory) / L"Phoneway" / L"ShopManagement";
    CoTaskMemFree(directory);
  }
  return dir;
}

std::filesystem::path defaultShopPath() {
  return shopDataDir() / L"shop.json";
}

std::filesystem::path locationFile() {
  return shopDataDir() / L"location.txt";
}

bool driveReady(wchar_t letter) {
  wchar_t root[] = {letter, L':', L'\\', 0};
  const UINT type = GetDriveTypeW(root);
  return type != DRIVE_NO_ROOT_DIR && type != DRIVE_UNKNOWN;
}

std::filesystem::path driveShopPath(wchar_t letter) {
  std::wstring root;
  root += letter;
  root += L":\\Phoneway\\ShopManagement\\shop.json";
  return root;
}

wchar_t pathDrive(const std::filesystem::path &path) {
  const std::wstring text = path.wstring();
  if (text.size() >= 2 && text[1] == L':')
    return static_cast<wchar_t>(towupper(text[0]));
  return 0;
}

void writeLocation(const std::filesystem::path &path) {
  const auto file = locationFile();
  if (file.empty())
    return;
  std::filesystem::create_directories(file.parent_path());
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  if (!out)
    throw Error("The data location could not be saved.");
  const std::wstring text = path.wstring();
  const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
  std::string utf8(static_cast<size_t>(bytes > 0 ? bytes - 1 : 0), '\0');
  if (bytes > 1)
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, utf8.data(), bytes, nullptr, nullptr);
  out << utf8;
}

std::filesystem::path readSavedShopPath() {
  const auto file = locationFile();
  if (file.empty() || !std::filesystem::exists(file))
    return defaultShopPath();
  std::ifstream in(file, std::ios::binary);
  std::string utf8;
  std::getline(in, utf8);
  if (utf8.empty())
    return defaultShopPath();
  const int chars = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
  std::wstring text(static_cast<size_t>(chars > 0 ? chars - 1 : 0), L'\0');
  if (chars > 1)
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, text.data(), chars);
  const std::filesystem::path saved = text;
  const wchar_t drive = pathDrive(saved);
  if (drive && !driveReady(drive))
    return defaultShopPath();
  return saved;
}

void persist(App &app) {
  saveShop(app.path, app.data);
  auto backup = app.path;
  backup.replace_filename(L"shop-backup.json");
  saveShop(backup, app.data);
}

void fillDriveCombo(App &app) {
  if (!app.comboDrive)
    return;
  SendMessageW(app.comboDrive, CB_RESETCONTENT, 0, 0);
  SendMessageW(app.comboDrive, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"This PC"));
  SendMessageW(app.comboDrive, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(driveReady(L'D') ? L"D drive" : L"D drive (not connected)"));
  SendMessageW(app.comboDrive, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(driveReady(L'E') ? L"E drive" : L"E drive (not connected)"));
  const wchar_t drive = pathDrive(app.path);
  int chosen = 0;
  if (drive == L'D')
    chosen = 1;
  else if (drive == L'E')
    chosen = 2;
  SendMessageW(app.comboDrive, CB_SETCURSEL, chosen, 0);
}

void applyDataDrive(App &app) {
  const int index = static_cast<int>(SendMessageW(app.comboDrive, CB_GETCURSEL, 0, 0));
  std::filesystem::path target = defaultShopPath();
  if (index == 1) {
    if (!driveReady(L'D'))
      throw Error("D drive is not connected.");
    target = driveShopPath(L'D');
  } else if (index == 2) {
    if (!driveReady(L'E'))
      throw Error("E drive is not connected.");
    target = driveShopPath(L'E');
  }
  if (target != app.path) {
    if (std::filesystem::exists(target)) {
      app.data = loadShop(target);
    } else {
      saveShop(target, app.data);
      auto backup = target;
      backup.replace_filename(L"shop-backup.json");
      saveShop(backup, app.data);
    }
    app.path = target;
  }
  writeLocation(app.path);
}

void paintNav(App &app) {
  for (HWND button : app.nav) {
    InvalidateRect(button, nullptr, TRUE);
    UpdateWindow(button);
  }
}

void redrawApp(App &app) {
  paintNav(app);
  for (HWND field : app.fields)
    RedrawWindow(field, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_UPDATENOW);
  for (HWND field : {app.repairNumber, app.repairModel, app.repairImei, app.repairLock, app.repairAccessories, app.repairDiagnosis,
                     app.repairAmount, app.repairPaid, app.searchField})
    if (field)
      RedrawWindow(field, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_UPDATENOW);
  RedrawWindow(app.window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

void fillCombos(App &app) {
  SendMessageW(app.comboCustomer, CB_RESETCONTENT, 0, 0);
  SendMessageW(app.comboCustomer, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Walk-in customer"));
  for (const auto &customer : app.data.customers)
    SendMessageW(app.comboCustomer, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(customer.name.c_str()));
  SendMessageW(app.comboCustomer, CB_SETCURSEL, 0, 0);
  SendMessageW(app.comboProduct, CB_RESETCONTENT, 0, 0);
  for (const auto &product : app.data.products) {
    const std::wstring label = product.sku + L" · " + product.name + L" · " + std::to_wstring(product.stock);
    SendMessageW(app.comboProduct, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
  }
  if (!app.data.products.empty())
    SendMessageW(app.comboProduct, CB_SETCURSEL, 0, 0);
}

std::wstring selectedCustomerId(App &app) {
  const int index = static_cast<int>(SendMessageW(app.comboCustomer, CB_GETCURSEL, 0, 0));
  if (index <= 0 || index > static_cast<int>(app.data.customers.size()))
    return L"";
  return app.data.customers[static_cast<size_t>(index - 1)].id;
}

Product *selectedProduct(App &app) {
  const int index = static_cast<int>(SendMessageW(app.comboProduct, CB_GETCURSEL, 0, 0));
  if (index < 0 || index >= static_cast<int>(app.data.products.size()))
    return nullptr;
  return &app.data.products[static_cast<size_t>(index)];
}

void setColumns(HWND list, const std::vector<std::wstring> &columns) {
  ListView_DeleteAllItems(list);
  while (ListView_DeleteColumn(list, 0)) {
  }
  for (int i = 0; i < static_cast<int>(columns.size()); ++i) {
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH;
    column.pszText = const_cast<wchar_t *>(columns[static_cast<size_t>(i)].c_str());
    column.cx = px(list, 140);
    ListView_InsertColumn(list, i, &column);
  }
}

void fitColumns(HWND list, const int *weights, int count) {
  if (!list)
    return;
  const int columns = Header_GetItemCount(ListView_GetHeader(list));
  if (columns <= 0)
    return;
  if (!weights || count != columns) {
    weights = nullptr;
    count = columns;
  }
  RECT rect{};
  GetClientRect(list, &rect);
  const int width = rect.right;
  if (width <= 0)
    return;
  int total = 0;
  for (int i = 0; i < count; ++i)
    total += weights ? weights[i] : 1;
  if (total <= 0)
    total = count;
  int used = 0;
  for (int i = 0; i < count; ++i) {
    int cx = i == count - 1 ? width - used : width * (weights ? weights[i] : 1) / total;
    if (cx < 1)
      cx = 1;
    ListView_SetColumnWidth(list, i, cx);
    used += cx;
  }
  InvalidateRect(ListView_GetHeader(list), nullptr, TRUE);
}

void addRow(HWND list, int row, const std::vector<std::wstring> &cells, int source) {
  LVITEMW item{};
  item.mask = LVIF_TEXT | LVIF_PARAM;
  item.iItem = row;
  item.pszText = const_cast<wchar_t *>(cells.front().c_str());
  item.lParam = static_cast<LPARAM>(source);
  ListView_InsertItem(list, &item);
  for (int i = 1; i < static_cast<int>(cells.size()); ++i)
    ListView_SetItemText(list, row, i, const_cast<wchar_t *>(cells[static_cast<size_t>(i)].c_str()));
}

int selectedSource(App &app) {
  const int row = ListView_GetNextItem(app.list, -1, LVNI_SELECTED);
  if (row < 0)
    return -1;
  LVITEMW item{};
  item.mask = LVIF_PARAM;
  item.iItem = row;
  if (!ListView_GetItem(app.list, &item))
    return -1;
  return static_cast<int>(item.lParam);
}

void selectSource(App &app, int source) {
  if (!app.list || source < 0)
    return;
  const int count = ListView_GetItemCount(app.list);
  for (int row = 0; row < count; ++row) {
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (!ListView_GetItem(app.list, &item) || static_cast<int>(item.lParam) != source)
      continue;
    ListView_SetItemState(app.list, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(app.list, row, FALSE);
    return;
  }
}

std::wstring rowId(App &app) {
  const int index = selectedSource(app);
  if (index < 0)
    return L"";
  if (app.view == CustomersView && index < static_cast<int>(app.data.customers.size()))
    return app.data.customers[static_cast<size_t>(index)].id;
  if (app.view == InventoryView && index < static_cast<int>(app.data.products.size()))
    return app.data.products[static_cast<size_t>(index)].id;
  if ((app.view == SalesView || app.view == ReportsView) && index < static_cast<int>(app.data.invoices.size()))
    return app.data.invoices[static_cast<size_t>(index)].id;
  if (app.view == RepairsView && index < static_cast<int>(app.data.jobs.size()))
    return app.data.jobs[static_cast<size_t>(index)].id;
  return L"";
}

std::wstring trimText(std::wstring text) {
  while (!text.empty() && iswspace(text.front()))
    text.erase(text.begin());
  while (!text.empty() && iswspace(text.back()))
    text.pop_back();
  return text;
}

std::wstring folded(std::wstring text) {
  if (!text.empty())
    CharLowerBuffW(text.data(), static_cast<DWORD>(text.size()));
  return text;
}

std::wstring digitsOf(const std::wstring &text) {
  std::wstring digits;
  for (wchar_t ch : text)
    if (ch >= L'0' && ch <= L'9')
      digits.push_back(ch);
  return digits;
}

bool textMatches(const std::wstring &query, const std::wstring &value) {
  if (folded(value).find(folded(query)) != std::wstring::npos)
    return true;
  const std::wstring queryDigits = digitsOf(query);
  return queryDigits.size() >= 2 && digitsOf(value).find(queryDigits) != std::wstring::npos;
}

bool entryMatches(const std::wstring &query, const std::vector<std::wstring> &fields) {
  const std::wstring needle = trimText(query);
  if (needle.empty())
    return true;
  for (const auto &field : fields)
    if (textMatches(needle, field))
      return true;
  return false;
}

std::wstring searchQuery(const App &app) {
  return app.searchField ? textOf(app.searchField) : L"";
}

void show(HWND control, bool visible) {
  if (!control)
    return;
  HWND parent = GetParent(control);
  RECT rect{};
  GetWindowRect(control, &rect);
  if (parent) {
    MapWindowPoints(nullptr, parent, reinterpret_cast<POINT *>(&rect), 2);
  }
  ShowWindow(control, visible ? SW_SHOW : SW_HIDE);
  if (parent)
    InvalidateRect(parent, &rect, TRUE);
}

void showRepair(App &app, bool visible);
void fillRepairCustomers(App &app);

void prepareColumns(HWND list, const std::vector<std::wstring> &columns, bool rebuildColumns) {
  if (rebuildColumns || Header_GetItemCount(ListView_GetHeader(list)) != static_cast<int>(columns.size()))
    setColumns(list, columns);
  else
    ListView_DeleteAllItems(list);
}

void fillEntries(App &app, bool rebuildColumns) {
  if (!app.list)
    return;
  const int keep = app.view == DashboardView ? -1 : selectedSource(app);
  const std::wstring query = searchQuery(app);
  if (app.view == DashboardView) {
    prepareColumns(app.list, {L"Record", L"Detail", L"Amount", L"Status"}, rebuildColumns);
    int row = 0;
    for (int i = 0; i < static_cast<int>(app.data.invoices.size()); ++i) {
      const auto &invoice = app.data.invoices[static_cast<size_t>(i)];
      if (!entryMatches(query, {invoice.number, invoice.customerName, invoice.customerPhone, invoice.status, money(app, invoice.total)}))
        continue;
      addRow(app.list, row++, {invoice.number, invoice.customerName, money(app, invoice.total), invoice.status}, i);
      if (trimText(query).empty() && row >= 8)
        break;
    }
    for (int i = 0; i < static_cast<int>(app.data.jobs.size()); ++i) {
      const auto &job = app.data.jobs[static_cast<size_t>(i)];
      if (job.status == L"Delivered" || job.status == L"Cancelled")
        continue;
      if (!entryMatches(query, {job.number, job.customerName, job.customerPhone, job.device, job.brand, job.model, job.issue, job.status}))
        continue;
      addRow(app.list, row++, {job.number, job.device, money(app, std::max<std::int64_t>(0, job.total - job.paid)), job.status}, i);
    }
  } else if (app.view == CustomersView) {
    prepareColumns(app.list, {L"Name", L"Phone", L"Email", L"Address"}, rebuildColumns);
    int row = 0;
    for (int i = 0; i < static_cast<int>(app.data.customers.size()); ++i) {
      const auto &customer = app.data.customers[static_cast<size_t>(i)];
      if (!entryMatches(query, {customer.name, customer.phone, customer.email, customer.address, customer.notes}))
        continue;
      addRow(app.list, row++, {customer.name, customer.phone, customer.email, customer.address}, i);
    }
  } else if (app.view == InventoryView) {
    prepareColumns(app.list, {L"SKU", L"Product", L"Price", L"Stock", L"Status"}, rebuildColumns);
    int row = 0;
    for (int i = 0; i < static_cast<int>(app.data.products.size()); ++i) {
      const auto &product = app.data.products[static_cast<size_t>(i)];
      const std::wstring status = product.stock <= product.reorder ? L"Low stock" : L"In stock";
      if (!entryMatches(query, {product.sku, product.name, product.category, money(app, product.price), std::to_wstring(product.stock), status}))
        continue;
      addRow(app.list, row++,
             {product.sku, product.name, money(app, product.price), std::to_wstring(product.stock) + L" " + product.unit, status}, i);
    }
  } else if (app.view == SalesView) {
    if (rebuildColumns || Header_GetItemCount(ListView_GetHeader(app.cart)) != 3) {
      prepareColumns(app.cart, {L"Item", L"Qty", L"Amount"}, true);
      for (int i = 0; i < static_cast<int>(app.saleCart.size()); ++i) {
        const auto &item = app.saleCart[static_cast<size_t>(i)];
        addRow(app.cart, i, {item.name, std::to_wstring(item.qty), money(app, item.qty * item.price)}, i);
      }
    }
    prepareColumns(app.list, {L"Invoice", L"Customer", L"Total", L"Due", L"Status"}, rebuildColumns);
    int row = 0;
    for (int i = 0; i < static_cast<int>(app.data.invoices.size()); ++i) {
      const auto &invoice = app.data.invoices[static_cast<size_t>(i)];
      const std::wstring due = money(app, invoice.voided ? 0 : std::max<std::int64_t>(0, invoice.total - invoice.paid));
      if (!entryMatches(query, {invoice.number, invoice.customerName, invoice.customerPhone, invoice.status, invoice.date, money(app, invoice.total), due}))
        continue;
      addRow(app.list, row++, {invoice.number, invoice.customerName, money(app, invoice.total), due, invoice.status}, i);
    }
  } else if (app.view == RepairsView) {
    prepareColumns(app.list, {L"Job", L"Customer", L"Mobile Number", L"Device", L"Issue", L"Delivery", L"Status", L"Due"}, rebuildColumns);
    int row = 0;
    for (int i = 0; i < static_cast<int>(app.data.jobs.size()); ++i) {
      const auto &job = app.data.jobs[static_cast<size_t>(i)];
      const std::wstring due = money(app, job.status == L"Cancelled" ? 0 : std::max<std::int64_t>(0, job.total - job.paid));
      if (!entryMatches(query, {job.number, job.customerName, job.customerPhone, job.device, job.brand, job.model, job.serial, job.issue,
                                job.delivery, job.status, job.accessories, job.diagnosis, due}))
        continue;
      addRow(app.list, row++,
             {job.number, job.customerName, job.customerPhone, job.device, job.issue, job.delivery.empty() ? L"-" : job.delivery, job.status, due},
             i);
    }
  } else if (app.view == ReportsView) {
    const std::wstring from = textOf(app.fields[0]);
    const std::wstring to = textOf(app.fields[1]);
    prepareColumns(app.list, {L"Invoice", L"Date", L"Customer", L"Total", L"Paid"}, rebuildColumns);
    int row = 0;
    std::int64_t total = 0;
    for (int i = 0; i < static_cast<int>(app.data.invoices.size()); ++i) {
      const auto &invoice = app.data.invoices[static_cast<size_t>(i)];
      if (invoice.voided || invoice.date < from || invoice.date > to)
        continue;
      if (!entryMatches(query, {invoice.number, invoice.date, invoice.customerName, invoice.customerPhone, money(app, invoice.total),
                                money(app, invoice.paid)}))
        continue;
      addRow(app.list, row++, {invoice.number, invoice.date, invoice.customerName, money(app, invoice.total), money(app, invoice.paid)}, i);
      total += invoice.total;
    }
    setText(app.status, L"Report sales " + money(app, total) + L" from " + from + L" to " + to);
  } else if (app.view == SettingsView) {
    prepareColumns(app.list, {L"Setting", L"Value"}, rebuildColumns);
    addRow(app.list, 0, {L"Data file", app.path.wstring()}, 0);
    addRow(app.list, 1, {L"Backup file", (app.path.parent_path() / L"shop-backup.json").wstring()}, 1);
    addRow(app.list, 2, {L"Customers", std::to_wstring(app.data.customers.size())}, 2);
    addRow(app.list, 3, {L"Products", std::to_wstring(app.data.products.size())}, 3);
  }
  if (keep >= 0)
    selectSource(app, keep);
}

void refresh(App &app) {
  fillCombos(app);
  const auto stats = dashboard(app.data);
  setText(app.title, app.data.settings.shopName + L"  ·  Shop Management");
  setText(app.status, L"Today " + money(app, stats.salesToday) + L"    Month " + money(app, stats.salesMonth) +
                          L"    Open repairs " + std::to_wstring(stats.openJobs) + L"    Outstanding " +
                          money(app, stats.outstanding) + L"\nLow stock " + std::to_wstring(stats.lowStock) +
                          L"    Due today " + std::to_wstring(stats.dueToday) + L"    Overdue " + std::to_wstring(stats.overdue));

  const bool customers = app.view == CustomersView;
  const bool inventory = app.view == InventoryView;
  const bool sales = app.view == SalesView;
  const bool repairs = app.view == RepairsView;
  const bool reports = app.view == ReportsView;
  const bool settings = app.view == SettingsView;
  const bool form = customers || inventory || sales || reports || settings;

  for (int i = 0; i < 6; ++i) {
    show(app.labels[i], form);
    show(app.fields[i], form);
    setCue(app.fields[i], L"");
  }
  show(app.comboCustomer, sales);
  show(app.comboProduct, sales || inventory || repairs);
  show(app.comboDrive, settings);
  show(app.searchField, !settings);
  show(app.searchButton, !settings);
  if (!settings)
    setCue(app.searchField, L"Search customer name, mobile number or any entry");
  show(app.cart, sales);
  for (int i = 0; i < 6; ++i)
    show(app.actions[i], form);
  showRepair(app, repairs);

  if (customers) {
    setText(app.labels[0], L"Name");
    setText(app.labels[1], L"Phone");
    setText(app.labels[2], L"Email");
    setText(app.labels[3], L"Address");
    setText(app.labels[4], L"");
    setText(app.labels[5], L"");
    show(app.fields[4], false);
    show(app.fields[5], false);
    setText(app.actions[0], L"Add customer");
    setText(app.actions[1], L"Delete selected");
    show(app.actions[2], false);
    show(app.actions[3], false);
    show(app.actions[4], false);
    show(app.actions[5], false);
    setCue(app.fields[0], L"Customer name");
    setCue(app.fields[1], L"Mobile number");
    setCue(app.fields[2], L"Email");
    setCue(app.fields[3], L"Address");
  } else if (inventory) {
    setText(app.labels[0], L"SKU");
    setText(app.labels[1], L"Name");
    setText(app.labels[2], L"Price");
    setText(app.labels[3], L"Opening stock");
    setText(app.labels[4], L"Stock change");
    setText(app.labels[5], L"Reason");
    setCue(app.fields[0], L"SKU");
    setCue(app.fields[1], L"Product name");
    setCue(app.fields[2], L"Price");
    setCue(app.fields[3], L"Opening stock");
    setCue(app.fields[4], L"Stock change");
    setCue(app.fields[5], L"Reason");
    setText(app.actions[0], L"Add product");
    setText(app.actions[1], L"Update stock");
    show(app.actions[2], false);
    show(app.actions[3], false);
    show(app.actions[4], false);
    show(app.actions[5], false);
  } else if (sales) {
    setText(app.labels[0], L"Quantity");
    setText(app.labels[1], L"Discount");
    setText(app.labels[2], L"Amount paid");
    setText(app.labels[3], L"Payment for selected");
    setText(app.labels[4], L"");
    setText(app.labels[5], L"");
    show(app.labels[4], false);
    show(app.fields[4], false);
    show(app.labels[5], false);
    show(app.fields[5], false);
    setCue(app.fields[0], L"1");
    setCue(app.fields[1], L"0");
    setCue(app.fields[2], L"0");
    setCue(app.fields[3], L"Payment amount");
    setText(app.actions[0], L"Add item");
    setText(app.actions[1], L"Save sale");
    setText(app.actions[2], L"Pay selected");
    setText(app.actions[3], L"Void selected");
    show(app.actions[4], false);
    show(app.actions[5], false);
  } else if (repairs) {
    fillRepairCustomers(app);
  } else if (reports) {
    setText(app.labels[0], L"From date");
    setText(app.labels[1], L"To date");
    setText(app.labels[2], L"");
    setText(app.labels[3], L"");
    setText(app.labels[4], L"");
    setText(app.labels[5], L"");
    for (int i = 2; i < 6; ++i) {
      show(app.labels[i], false);
      show(app.fields[i], false);
    }
    setCue(app.fields[0], L"YYYY-MM-DD");
    setCue(app.fields[1], L"YYYY-MM-DD");
    if (!looksLikeDate(textOf(app.fields[0])))
      setText(app.fields[0], today().substr(0, 8) + L"01");
    if (!looksLikeDate(textOf(app.fields[1])))
      setText(app.fields[1], today());
    setText(app.actions[0], L"Show report");
    show(app.actions[1], false);
    show(app.actions[2], false);
    show(app.actions[3], false);
    show(app.actions[4], false);
    show(app.actions[5], false);
  } else if (settings) {
    setText(app.labels[0], L"Shop name");
    setText(app.labels[1], L"Phone");
    setText(app.labels[2], L"Address");
    setText(app.labels[3], L"Tax rate %");
    setText(app.labels[4], L"Currency");
    setText(app.labels[5], L"Data drive");
    show(app.labels[5], true);
    show(app.fields[5], false);
    fillDriveCombo(app);
    setCue(app.fields[0], L"Shop name");
    setCue(app.fields[1], L"Phone");
    setCue(app.fields[2], L"Address");
    setCue(app.fields[3], L"Tax rate");
    setCue(app.fields[4], L"Currency");
    setText(app.fields[0], app.data.settings.shopName);
    setText(app.fields[1], app.data.settings.phone);
    setText(app.fields[2], app.data.settings.address);
    setText(app.fields[3], std::to_wstring(static_cast<int>(app.data.settings.taxRate)));
    setText(app.fields[4], app.data.settings.currency);
    setText(app.actions[0], L"Save settings");
    setText(app.actions[1], L"Load sample shop");
    setText(app.actions[2], L"Export backup");
    setText(app.actions[3], L"Import backup");
    setText(app.actions[4], L"Clear shop data");
    show(app.actions[5], false);
  }
  fillEntries(app);
}

LRESULT CALLBACK headerProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
  auto *app = reinterpret_cast<App *>(data);
  if (message == WM_PAINT && app) {
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    HBRUSH brush = CreateSolidBrush(app->dark ? RGB(24, 38, 51) : RGB(245, 247, 250));
    FillRect(dc, &client, brush);
    DeleteObject(brush);
    const int count = Header_GetItemCount(window);
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0));
    HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, app->dark ? darkInk : ink);
    for (int i = 0; i < count; ++i) {
      RECT item{};
      Header_GetItemRect(window, i, &item);
      wchar_t text[128]{};
      HDITEMW column{};
      column.mask = HDI_TEXT;
      column.pszText = text;
      column.cchTextMax = 128;
      Header_GetItem(window, i, &column);
      RECT label = item;
      label.left += 8;
      DrawTextW(dc, text, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
      HPEN pen = CreatePen(PS_SOLID, 1, app->dark ? RGB(49, 66, 79) : RGB(214, 224, 235));
      HGDIOBJ oldPen = SelectObject(dc, pen);
      MoveToEx(dc, item.right - 1, item.top, nullptr);
      LineTo(dc, item.right - 1, item.bottom);
      SelectObject(dc, oldPen);
      DeleteObject(pen);
    }
    if (old)
      SelectObject(dc, old);
    EndPaint(window, &paint);
    return 0;
  }
  if (message == WM_ERASEBKGND)
    return 1;
  return DefSubclassProc(window, message, wparam, lparam);
}

void paintComboButton(HWND combo, HDC dc, bool dark) {
  COMBOBOXINFO info{sizeof(info)};
  if (!GetComboBoxInfo(combo, &info))
    return;
  RECT button = info.rcButton;
  if (button.right <= button.left || button.bottom <= button.top)
    return;
  const COLORREF fill = dark ? RGB(38, 57, 74) : RGB(244, 248, 252);
  const COLORREF mark = dark ? darkInk : ink;
  HBRUSH brush = CreateSolidBrush(fill);
  FillRect(dc, &button, brush);
  DeleteObject(brush);
  const int cx = (button.left + button.right) / 2;
  const int cy = (button.top + button.bottom) / 2;
  const int size = std::max(3, static_cast<int>(button.bottom - button.top) / 6);
  HPEN pen = CreatePen(PS_SOLID, std::max(1, size / 2), mark);
  HGDIOBJ old = SelectObject(dc, pen);
  MoveToEx(dc, cx - size, cy - size / 2, nullptr);
  LineTo(dc, cx, cy + size / 2);
  LineTo(dc, cx + size + 1, cy - size / 2);
  SelectObject(dc, old);
  DeleteObject(pen);
}

LRESULT CALLBACK comboProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
  auto *app = reinterpret_cast<App *>(data);
  const bool dark = app && app->dark;
  if (message == WM_PAINT) {
    const LRESULT result = DefSubclassProc(window, message, wparam, lparam);
    HDC dc = GetDC(window);
    paintComboButton(window, dc, dark);
    ReleaseDC(window, dc);
    return result;
  }
  if (message == WM_PRINTCLIENT) {
    const LRESULT result = DefSubclassProc(window, message, wparam, lparam);
    paintComboButton(window, reinterpret_cast<HDC>(wparam), dark);
    return result;
  }
  if (message == WM_SETFOCUS || message == WM_KILLFOCUS) {
    const LRESULT focused = DefSubclassProc(window, message, wparam, lparam);
    InvalidateRect(window, nullptr, TRUE);
    COMBOBOXINFO info{sizeof(info)};
    if (GetComboBoxInfo(window, &info) && info.hwndItem)
      InvalidateRect(info.hwndItem, nullptr, TRUE);
    return focused;
  }
  if (message == WM_NCDESTROY)
    RemoveWindowSubclass(window, comboProc, 3);
  return DefSubclassProc(window, message, wparam, lparam);
}

void clearComboSelection(HWND combo) {
  COMBOBOXINFO info{sizeof(info)};
  if (GetComboBoxInfo(combo, &info) && info.hwndItem)
    SendMessageW(info.hwndItem, EM_SETSEL, 0, 0);
}

void applyTheme(App &app) {
  if (app.pageBrush)
    DeleteObject(app.pageBrush);
  if (app.inputBrush)
    DeleteObject(app.inputBrush);
  app.pageBrush = CreateSolidBrush(app.dark ? darkPage : pageColor);
  app.inputBrush = CreateSolidBrush(app.dark ? darkInput : RGB(255, 255, 255));
  SetWindowTextW(app.theme, app.dark ? L"Light" : L"Dark");
  applyFrame(app.window, app.dark);
  const COLORREF background = app.dark ? darkInput : RGB(255, 255, 255);
  const COLORREF text = app.dark ? darkInk : ink;
  for (HWND list : {app.list, app.cart}) {
    ListView_SetBkColor(list, background);
    ListView_SetTextBkColor(list, background);
    ListView_SetTextColor(list, text);
    themeScrollable(list, app.dark);
    SetWindowTheme(ListView_GetHeader(list), L"", L"");
    InvalidateRect(ListView_GetHeader(list), nullptr, TRUE);
  }
  themeScrollable(app.repairDiagnosis, app.dark);
  for (HWND field : {app.repairNumber, app.repairModel, app.repairImei, app.repairLock, app.repairAccessories, app.repairAmount,
                     app.repairPaid, app.searchField, app.fields[0], app.fields[1], app.fields[2], app.fields[3], app.fields[4], app.fields[5]})
    if (field)
      themeScrollable(field, app.dark);
  for (HWND combo : {app.comboCustomer, app.comboProduct, app.comboDrive, app.repairCustomer, app.repairBrand, app.repairAppearance,
                     app.repairIssue, app.repairPart, app.repairDelivery}) {
    if (!combo)
      continue;
    allowDarkWindow(combo, app.dark);
    SetWindowTheme(combo, L"", L"");
    COMBOBOXINFO info{sizeof(info)};
    if (GetComboBoxInfo(combo, &info)) {
      if (info.hwndList) {
        themeScrollable(info.hwndList, app.dark);
        SetWindowTheme(info.hwndList, L"", L"");
      }
      if (info.hwndItem)
        SetWindowTheme(info.hwndItem, L"", L"");
    }
    InvalidateRect(combo, nullptr, TRUE);
  }
  RedrawWindow(app.window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

const wchar_t *comboHint(const App &app, HWND combo) {
  if (combo == app.repairBrand)
    return app.hintBrand.c_str();
  if (combo == app.repairAppearance)
    return app.hintAppearance.c_str();
  if (combo == app.repairIssue)
    return app.hintIssue.c_str();
  if (combo == app.repairDelivery)
    return app.hintDelivery.c_str();
  if (combo == app.comboProduct)
    return app.hintProduct.c_str();
  return L"";
}

void drawCombo(const DRAWITEMSTRUCT &item, const App *app) {
  const bool dark = app && app->dark;
  const bool closed = (item.itemState & ODS_COMBOBOXEDIT) != 0;
  const bool selected = !closed && (item.itemState & ODS_SELECTED) != 0;
  const bool disabled = (item.itemState & ODS_DISABLED) != 0;
  COLORREF background = selected ? RGB(47, 111, 191) : (dark ? darkInput : RGB(255, 255, 255));
  COLORREF foreground = selected || dark ? darkInk : ink;
  if (disabled)
    foreground = dark ? RGB(120, 136, 150) : RGB(120, 132, 144);
  HBRUSH brush = CreateSolidBrush(background);
  FillRect(item.hDC, &item.rcItem, brush);
  DeleteObject(brush);
  wchar_t text[256]{};
  if (item.itemID != static_cast<UINT>(-1))
    SendMessageW(item.hwndItem, CB_GETLBTEXT, item.itemID, reinterpret_cast<LPARAM>(text));
  else if (closed && app && GetFocus() != item.hwndItem && SendMessageW(item.hwndItem, CB_GETDROPPEDSTATE, 0, 0) == 0) {
    wcsncpy_s(text, comboHint(*app, item.hwndItem), _TRUNCATE);
    foreground = dark ? RGB(186, 198, 210) : RGB(90, 106, 122);
  }
  SetBkMode(item.hDC, TRANSPARENT);
  SetTextColor(item.hDC, foreground);
  RECT rect = item.rcItem;
  rect.left += px(item.hwndItem, 8);
  rect.right -= px(item.hwndItem, 8);
  if (closed) {
    COMBOBOXINFO info{sizeof(info)};
    if (GetComboBoxInfo(item.hwndItem, &info) && info.rcButton.left > rect.left)
      rect.right = info.rcButton.left - px(item.hwndItem, 6);
  }
  DrawTextW(item.hDC, text, -1, &rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
  if (item.itemState & ODS_FOCUS) {
    RECT focus = item.rcItem;
    InflateRect(&focus, -2, -2);
    DrawFocusRect(item.hDC, &focus);
  }
}

void styleCombo(HWND combo) {
  const int dpi = static_cast<int>(GetDpiForWindow(combo));
  SendMessageW(combo, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), MulDiv(32, dpi, 96));
  SendMessageW(combo, CB_SETITEMHEIGHT, 0, MulDiv(26, dpi, 96));
  SetWindowTheme(combo, L"", L"");
}

std::wstring comboText(HWND combo) {
  const int index = static_cast<int>(SendMessageW(combo, CB_GETCURSEL, 0, 0));
  if (index >= 0) {
    const int length = static_cast<int>(SendMessageW(combo, CB_GETLBTEXTLEN, index, 0));
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    SendMessageW(combo, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(text.data()));
    text.resize(static_cast<size_t>(length));
    return text;
  }
  return textOf(combo);
}

void fillCombo(HWND combo, const std::vector<std::wstring> &items, const std::wstring &selected) {
  SendMessageW(combo, CB_RESETCONTENT, 0, 0);
  int chosen = -1;
  for (int i = 0; i < static_cast<int>(items.size()); ++i) {
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(items[static_cast<size_t>(i)].c_str()));
    if (!selected.empty() && items[static_cast<size_t>(i)] == selected)
      chosen = i;
  }
  SendMessageW(combo, CB_SETCURSEL, chosen, 0);
}

void fillRepairCustomers(App &app) {
  const std::wstring current = textOf(app.repairCustomer);
  SendMessageW(app.repairCustomer, CB_RESETCONTENT, 0, 0);
  for (const auto &customer : app.data.customers)
    SendMessageW(app.repairCustomer, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(customer.name.c_str()));
  if (!current.empty())
    setText(app.repairCustomer, current);
}

void showRepair(App &app, bool visible) {
  for (HWND label : app.repairLabels)
    show(label, visible);
  for (HWND control : {app.caseCustomer, app.caseShop, app.repairCustomer, app.repairNumber, app.repairBrand, app.repairModel,
                       app.repairImei, app.repairSnap, app.repairNoSnap, app.repairClearImei, app.repairLock, app.repairAccessories,
                       app.repairAppearance, app.repairIssue, app.repairPart, app.repairDiagnosis, app.repairAmount, app.repairPaid,
                       app.repairDelivery, app.repairSave, app.repairAlert, app.repairPrint, app.repairExample, app.repairAdvance,
                       app.repairAddPart, app.repairPay, app.repairLabour, app.repairCancel})
    show(control, visible);
  if (visible) {
    setText(app.repairLabels[0], app.repairShop ? L"Repair shop" : L"Customer name");
    if (!app.repairExampleHints)
      setComboCue(app.repairCustomer, app.repairShop ? L"Repair shop name" : L"Customer name");
    SetWindowTextW(app.repairSnap, app.repairSnapped ? L"Snapped" : L"Snap");
  }
}

std::wstring deliveryDate(App &app) {
  const int index = static_cast<int>(SendMessageW(app.repairDelivery, CB_GETCURSEL, 0, 0));
  if (index == 1)
    return addDays(1);
  if (index == 2)
    return addDays(2);
  if (index == 3)
    return addDays(3);
  if (index == 4)
    return addDays(7);
  return today();
}

void copyText(const std::wstring &text) {
  if (!OpenClipboard(nullptr))
    return;
  EmptyClipboard();
  const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (memory) {
    memcpy(GlobalLock(memory), text.c_str(), bytes);
    GlobalUnlock(memory);
    SetClipboardData(CF_UNICODETEXT, memory);
  }
  CloseClipboard();
}

void alertJob(App &app, const Job &job) {
  const std::wstring message = L"Phoneway repair " + job.number + L"\nCustomer: " + job.customerName + L"\nMobile Number: " +
                               job.customerPhone + L"\nDevice: " + job.device + L"\nIssue: " + job.issue + L"\nDelivery: " +
                               job.delivery + L"\nAmount: " + money(app, job.total) + L"\nAdvance: " + money(app, job.paid);
  copyText(message);
  MessageBoxW(app.window, (message + L"\n\nThe alert text is copied. Send it to the customer number.").c_str(), L"Repair alert",
              MB_OK | MB_ICONINFORMATION);
}

void printJob(App &app, const Job &job) {
  PRINTDLGW dialog{sizeof(dialog)};
  dialog.hwndOwner = app.window;
  dialog.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION | PD_USEDEVMODECOPIESANDCOLLATE;
  if (!PrintDlgW(&dialog))
    return;
  const std::wstring slip = L"PHONEWAY REPAIR CASE\n" + job.number + L"\n" + job.customerName + L"  " + job.customerPhone +
                            L"\n" + job.device + L"\nIMEI / SN: " + job.serial + L"\nLock: " + job.lockCode +
                            L"\nAccessories: " + job.accessories + L"\nIssue: " + job.issue + L"\nDiagnosis: " +
                            job.diagnosis + L"\nDelivery: " + job.delivery + L"\nAmount: " + money(app, job.total) +
                            L"\nAdvance: " + money(app, job.paid);
  RECT area{200, 200, 2000, 2800};
  DOCINFOW document{sizeof(document)};
  document.lpszDocName = L"Phoneway repair case";
  bool printed = StartDocW(dialog.hDC, &document) > 0;
  if (printed) {
    printed = StartPage(dialog.hDC) > 0;
    if (printed)
      printed = DrawTextW(dialog.hDC, slip.c_str(), -1, &area, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX) > 0 && EndPage(dialog.hDC) > 0;
    if (printed)
      printed = EndDoc(dialog.hDC) > 0;
    else
      AbortDoc(dialog.hDC);
  }
  DeleteDC(dialog.hDC);
  if (dialog.hDevMode)
    GlobalFree(dialog.hDevMode);
  if (dialog.hDevNames)
    GlobalFree(dialog.hDevNames);
  if (!printed)
    throw Error("The repair slip could not be printed.");
}

void applyRepairHints(App &app, bool example) {
  app.repairExampleHints = example;
  setComboCue(app.repairCustomer, example ? L"Asha Verma" : (app.repairShop ? L"Repair shop name" : L"Customer name"));
  setCue(app.repairNumber, example ? L"9000000001" : L"10 digit mobile number");
  setCue(app.repairModel, example ? L"Galaxy A15" : L"Type the model");
  setCue(app.repairImei, example ? L"356789012345678" : L"IMEI or serial number");
  setCue(app.repairLock, example ? L"2580" : L"Password or pattern");
  setCue(app.repairAccessories, example ? L"SIM, back cover" : L"SIM, memory card, charger, back cover");
  setCue(app.repairDiagnosis, example ? L"Display is cracked and touch is not responding." : L"What is wrong with the phone");
  setCue(app.repairAmount, example ? L"3200" : L"Repair amount");
  setCue(app.repairPaid, example ? L"500" : L"Advance paid");
  setComboCue(app.repairPart, example ? L"Display" : L"Suspected part");
  app.hintBrand = example ? L"Samsung" : L"Select brand";
  app.hintAppearance = example ? L"Cracked screen" : L"Select appearance";
  app.hintIssue = example ? L"Display" : L"Select issue";
  app.hintDelivery = example ? L"Same day (" + today() + L")" : L"Select delivery";
  InvalidateRect(app.repairBrand, nullptr, TRUE);
  InvalidateRect(app.repairAppearance, nullptr, TRUE);
  InvalidateRect(app.repairIssue, nullptr, TRUE);
  InvalidateRect(app.repairDelivery, nullptr, TRUE);
}

void clearRepairForm(App &app) {
  setText(app.repairCustomer, L"");
  setText(app.repairNumber, L"");
  setText(app.repairModel, L"");
  setText(app.repairImei, L"");
  setText(app.repairLock, L"");
  setText(app.repairAccessories, L"");
  setText(app.repairDiagnosis, L"");
  setText(app.repairAmount, L"");
  setText(app.repairPaid, L"");
  setText(app.repairPart, L"");
  fillCombo(app.repairBrand, {L"Samsung", L"Apple", L"Xiaomi", L"Vivo", L"Oppo", L"Realme", L"OnePlus", L"Motorola", L"Other"}, L"");
  fillCombo(app.repairAppearance, {L"Good", L"Scratches", L"Cracked screen", L"Broken back", L"Water damage", L"Other"}, L"");
  fillCombo(app.repairIssue, {L"Display", L"Battery", L"Charging", L"Network", L"Software", L"Water damage", L"Camera", L"Speaker", L"Other"}, L"");
  fillCombo(app.repairPart, {L"Display", L"Battery", L"Charging port", L"Back panel", L"Camera", L"Speaker", L"Other"}, L"");
  const std::wstring sameDay = L"Same day (" + today() + L")";
  fillCombo(app.repairDelivery, {sameDay, L"1 day", L"2 days", L"3 days", L"1 week"}, L"");
  applyRepairHints(app, false);
  app.repairPhoto.clear();
  app.repairSnapped = false;
  SetWindowTextW(app.repairSnap, L"Snap");
}

Job saveRepairCase(App &app) {
  const std::wstring name = textOf(app.repairCustomer);
  const std::wstring number = textOf(app.repairNumber);
  if (name.empty())
    throw Error("Customer name is required.");
  if (number.empty())
    throw Error("Mobile Number is required.");
  int digits = 0;
  for (wchar_t ch : number)
    if (ch >= L'0' && ch <= L'9')
      ++digits;
  if (digits < 10)
    throw Error("Enter a mobile number with at least 10 digits.");
  const std::wstring brand = comboText(app.repairBrand);
  const std::wstring model = textOf(app.repairModel);
  if (brand.empty() || model.empty())
    throw Error("Brand and model are required.");
  const std::wstring issue = comboText(app.repairIssue);
  if (issue.empty())
    throw Error("Issue is required.");
  std::wstring customerId;
  for (const auto &customer : app.data.customers)
    if (customer.name == name)
      customerId = customer.id;
  if (customerId.empty()) {
    Customer customer;
    customer.name = name;
    customer.phone = number;
    customerId = addCustomer(app.data, customer).id;
  }
  Job job;
  job.customerId = customerId;
  job.customerPhone = number;
  job.source = app.repairShop ? L"Repair Shop" : L"Customer";
  job.brand = brand;
  job.model = model;
  job.serial = textOf(app.repairImei);
  job.lockCode = textOf(app.repairLock);
  job.accessories = textOf(app.repairAccessories);
  job.appearance = comboText(app.repairAppearance);
  job.issue = issue;
  job.suspectedPart = comboText(app.repairPart);
  job.diagnosis = textOf(app.repairDiagnosis);
  job.delivery = deliveryDate(app);
  job.photo = app.repairPhoto;
  job.snapped = app.repairSnapped;
  job.estimate = textOf(app.repairAmount).empty() ? 0 : parseMoney(textOf(app.repairAmount));
  Job &saved = createJob(app.data, job);
  const std::int64_t advance = textOf(app.repairPaid).empty() ? 0 : parseMoney(textOf(app.repairPaid));
  if (advance > 0)
    addJobPayment(app.data, saved.id, advance, L"Cash");
  return *findJob(app.data, saved.id);
}

void fillExample(App &app) {
  app.repairShop = false;
  clearRepairForm(app);
  applyRepairHints(app, true);
  showRepair(app, true);
}

void handleRepair(App &app, int id) {
  try {
    if (id == caseCustomerId || id == caseShopId) {
      app.repairShop = id == caseShopId;
      showRepair(app, true);
    } else if (id == repairSnapId) {
      wchar_t file[MAX_PATH]{};
      OPENFILENAMEW dialog{};
      dialog.lStructSize = sizeof(dialog);
      dialog.hwndOwner = app.window;
      dialog.lpstrFilter = L"Device photo\0*.jpg;*.jpeg;*.png;*.bmp\0";
      dialog.lpstrFile = file;
      dialog.nMaxFile = MAX_PATH;
      dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST;
      if (GetOpenFileNameW(&dialog)) {
        app.repairPhoto = file;
        app.repairSnapped = true;
        SetWindowTextW(app.repairSnap, L"Snapped");
      }
    } else if (id == repairNoSnapId || id == repairClearImeiId) {
      if (id == repairClearImeiId)
        setText(app.repairImei, L"");
      app.repairPhoto.clear();
      app.repairSnapped = false;
      SetWindowTextW(app.repairSnap, L"Snap");
    } else if (id == repairExampleId) {
      fillExample(app);
    } else if (id == repairSaveId || id == repairAlertId || id == repairPrintId) {
      const Job job = saveRepairCase(app);
      persist(app);
      clearRepairForm(app);
      refresh(app);
      int savedIndex = -1;
      for (int i = 0; i < static_cast<int>(app.data.jobs.size()); ++i)
        if (app.data.jobs[static_cast<size_t>(i)].id == job.id)
          savedIndex = i;
      selectSource(app, savedIndex);
      if (id == repairAlertId || id == repairPrintId)
        alertJob(app, job);
      if (id == repairPrintId)
        printJob(app, job);
    } else {
      const auto jobId = rowId(app);
      if (jobId.empty())
        throw Error("Select a repair job first.");
      auto *job = findJob(app.data, jobId);
      if (id == repairAdvanceId) {
        static const wchar_t *flow[] = {L"Received", L"Diagnosing", L"Waiting for parts", L"In repair", L"Ready", L"Delivered"};
        std::wstring next;
        for (int i = 0; i < 5; ++i)
          if (job->status == flow[i])
            next = flow[i + 1];
        if (next.empty())
          throw Error("This job cannot move forward.");
        setJobStatus(app.data, jobId, next);
      } else if (id == repairAddPartId) {
        auto *product = selectedProduct(app);
        if (!product)
          throw Error("Select a part.");
        addJobPart(app.data, jobId, product->id, 1);
      } else if (id == repairPayId) {
        const std::wstring payment = textOf(app.repairPaid).empty() ? textOf(app.repairAmount) : textOf(app.repairPaid);
        addJobPayment(app.data, jobId, parseMoney(payment.empty() ? L"0" : payment), L"Cash");
      } else if (id == repairLabourId) {
        setJobLabour(app.data, jobId, parseMoney(textOf(app.repairAmount).empty() ? L"0" : textOf(app.repairAmount)));
      } else if (id == repairCancelId) {
        setJobStatus(app.data, jobId, L"Cancelled");
      }
      persist(app);
      refresh(app);
    }
  } catch (const std::exception &error) {
    fail(app.window, error);
  }
}

void layout(App &app) {
  RECT rect{};
  GetClientRect(app.window, &rect);
  const int width = rect.right;
  const int height = rect.bottom;
  MoveWindow(app.title, px(app.window, 24), px(app.window, 14), width - px(app.window, 280), px(app.window, 28), TRUE);
  MoveWindow(app.theme, width - px(app.window, 248), px(app.window, 14), px(app.window, 104), px(app.window, 32), TRUE);
  MoveWindow(app.help, width - px(app.window, 136), px(app.window, 14), px(app.window, 112), px(app.window, 32), TRUE);
  MoveWindow(app.status, px(app.window, 24), px(app.window, 50), width - px(app.window, 48), px(app.window, 42), TRUE);
  for (int i = 0; i < 7; ++i)
    MoveWindow(app.nav[i], px(app.window, 24), px(app.window, 102 + i * 44), px(app.window, 150), px(app.window, 36), TRUE);
  const int left = px(app.window, 196);
  const int content = width - left - px(app.window, 24);
  int y = px(app.window, 102);
  for (HWND combo : {app.comboCustomer, app.comboProduct, app.comboDrive, app.repairCustomer, app.repairBrand, app.repairAppearance,
                     app.repairIssue, app.repairPart, app.repairDelivery})
    if (combo)
      styleCombo(combo);
  int fieldH = px(app.window, 32);
  if (app.repairBrand) {
    RECT comboBox{};
    GetWindowRect(app.repairBrand, &comboBox);
    if (comboBox.bottom > comboBox.top)
      fieldH = comboBox.bottom - comboBox.top;
  }
  if (app.view == RepairsView) {
    const int gap = px(app.window, 12);
    const int col = (content - gap) / 2;
    const int right = left + col + gap;
    const int labelH = px(app.window, 18);
    const int fieldY = labelH + px(app.window, 5);
    const int rowH = fieldY + fieldH + px(app.window, 10);
    const int comboH = px(app.window, 180);
    MoveWindow(app.repairLabels[11], left, y, px(app.window, 90), px(app.window, 28), TRUE);
    MoveWindow(app.caseCustomer, left + px(app.window, 96), y, px(app.window, 110), px(app.window, 30), TRUE);
    MoveWindow(app.caseShop, left + px(app.window, 214), y, px(app.window, 120), px(app.window, 30), TRUE);
    y += px(app.window, 40);
    MoveWindow(app.repairLabels[0], left, y, col, labelH, TRUE);
    MoveWindow(app.repairLabels[1], right, y, col, labelH, TRUE);
    MoveWindow(app.repairCustomer, left, y + fieldY, col, comboH, TRUE);
    MoveWindow(app.repairNumber, right, y + fieldY, col, fieldH, TRUE);
    y += rowH;
    MoveWindow(app.repairLabels[2], left, y, col, labelH, TRUE);
    MoveWindow(app.repairLabels[3], right, y, col, labelH, TRUE);
    MoveWindow(app.repairBrand, left, y + fieldY, col, comboH, TRUE);
    MoveWindow(app.repairModel, right, y + fieldY, col, fieldH, TRUE);
    y += rowH;
    const int snapW = px(app.window, 68);
    const int noSnapW = px(app.window, 78);
    const int clearW = px(app.window, 32);
    const int btnGap = px(app.window, 6);
    int imeiW = col - snapW - noSnapW - clearW - btnGap * 3;
    if (imeiW < px(app.window, 110))
      imeiW = px(app.window, 110);
    MoveWindow(app.repairLabels[4], left, y, imeiW, labelH, TRUE);
    MoveWindow(app.repairLabels[12], right, y, col, labelH, TRUE);
    MoveWindow(app.repairImei, left, y + fieldY, imeiW, fieldH, TRUE);
    MoveWindow(app.repairSnap, left + imeiW + btnGap, y + fieldY, snapW, fieldH, TRUE);
    MoveWindow(app.repairNoSnap, left + imeiW + snapW + btnGap * 2, y + fieldY, noSnapW, fieldH, TRUE);
    MoveWindow(app.repairClearImei, left + imeiW + snapW + noSnapW + btnGap * 3, y + fieldY, clearW, fieldH, TRUE);
    MoveWindow(app.repairLock, right, y + fieldY, col, fieldH, TRUE);
    y += rowH;
    MoveWindow(app.repairLabels[13], left, y, content, labelH, TRUE);
    MoveWindow(app.repairAccessories, left, y + fieldY, content, fieldH, TRUE);
    y += rowH;
    const int third = (content - gap * 2) / 3;
    MoveWindow(app.repairLabels[5], left, y, third, labelH, TRUE);
    MoveWindow(app.repairLabels[6], left + third + gap, y, third, labelH, TRUE);
    MoveWindow(app.repairLabels[7], left + (third + gap) * 2, y, third, labelH, TRUE);
    MoveWindow(app.repairAppearance, left, y + fieldY, third, comboH, TRUE);
    MoveWindow(app.repairIssue, left + third + gap, y + fieldY, third, comboH, TRUE);
    MoveWindow(app.repairPart, left + (third + gap) * 2, y + fieldY, third, comboH, TRUE);
    y += rowH;
    MoveWindow(app.repairLabels[8], left, y, content, labelH, TRUE);
    MoveWindow(app.repairDiagnosis, left, y + fieldY, content, px(app.window, 52), TRUE);
    y += fieldY + px(app.window, 62);
    const int thirdPay = (content - gap * 2) / 3;
    MoveWindow(app.repairLabels[9], left, y, thirdPay, labelH, TRUE);
    MoveWindow(app.repairLabels[14], left + thirdPay + gap, y, thirdPay, labelH, TRUE);
    MoveWindow(app.repairLabels[10], left + (thirdPay + gap) * 2, y, thirdPay, labelH, TRUE);
    MoveWindow(app.repairAmount, left, y + fieldY, thirdPay, fieldH, TRUE);
    MoveWindow(app.repairPaid, left + thirdPay + gap, y + fieldY, thirdPay, fieldH, TRUE);
    MoveWindow(app.repairDelivery, left + (thirdPay + gap) * 2, y + fieldY, thirdPay, comboH, TRUE);
    y += rowH;
    MoveWindow(app.repairSave, left, y, px(app.window, 90), px(app.window, 32), TRUE);
    MoveWindow(app.repairAlert, left + px(app.window, 98), y, px(app.window, 120), px(app.window, 32), TRUE);
    MoveWindow(app.repairPrint, left + px(app.window, 226), y, px(app.window, 170), px(app.window, 32), TRUE);
    MoveWindow(app.repairExample, left + px(app.window, 404), y, px(app.window, 100), px(app.window, 32), TRUE);
    MoveWindow(app.repairLabour, left + px(app.window, 512), y, px(app.window, 110), px(app.window, 32), TRUE);
    y += px(app.window, 40);
    MoveWindow(app.comboProduct, left, y, px(app.window, 280), comboH, TRUE);
    MoveWindow(app.repairAdvance, left + px(app.window, 290), y, px(app.window, 120), px(app.window, 30), TRUE);
    MoveWindow(app.repairAddPart, left + px(app.window, 418), y, px(app.window, 100), px(app.window, 30), TRUE);
    MoveWindow(app.repairPay, left + px(app.window, 526), y, px(app.window, 130), px(app.window, 30), TRUE);
    MoveWindow(app.repairCancel, left + px(app.window, 664), y, px(app.window, 110), px(app.window, 30), TRUE);
    y += px(app.window, 44);
  } else if (app.view != DashboardView) {
    for (int i = 0; i < 6; ++i) {
      const int col = i % 3;
      const int row = i / 3;
      const int x = left + col * (content / 3);
      const int labelH = px(app.window, 18);
      const int rowH = labelH + px(app.window, 5) + fieldH + px(app.window, 10);
      MoveWindow(app.labels[i], x, y + row * rowH, content / 3 - px(app.window, 12), labelH, TRUE);
      MoveWindow(app.fields[i], x, y + labelH + px(app.window, 5) + row * rowH, content / 3 - px(app.window, 12), fieldH, TRUE);
    }
    y += (px(app.window, 18) + px(app.window, 5) + fieldH + px(app.window, 10)) * 2 + px(app.window, 8);
    if (app.view == SettingsView && app.comboDrive) {
      const int col = 2;
      const int x = left + col * (content / 3);
      const int labelH = px(app.window, 18);
      const int rowH = labelH + px(app.window, 5) + fieldH + px(app.window, 10);
      MoveWindow(app.comboDrive, x, y - rowH - px(app.window, 8) + labelH + px(app.window, 5), content / 3 - px(app.window, 12), px(app.window, 160), TRUE);
    }
    if (app.view == SalesView || app.view == RepairsView || app.view == InventoryView) {
      MoveWindow(app.comboCustomer, left, y, content / 2 - px(app.window, 8), px(app.window, 160), TRUE);
      MoveWindow(app.comboProduct, left + content / 2, y, content / 2, px(app.window, 160), TRUE);
      y += px(app.window, 44);
    }
    for (int i = 0; i < 6; ++i)
      MoveWindow(app.actions[i], left + i * px(app.window, 140), y, px(app.window, 132), px(app.window, 34), TRUE);
    y += px(app.window, 46);
  }
  if (app.view == SalesView) {
    MoveWindow(app.cart, left, y, content, px(app.window, 110), TRUE);
    y += px(app.window, 118);
  }
  if (app.view != SettingsView && app.searchField && app.searchButton) {
    const int searchBtn = px(app.window, 110);
    const int gap = px(app.window, 8);
    MoveWindow(app.searchField, left, y, content - searchBtn - gap, fieldH, TRUE);
    MoveWindow(app.searchButton, left + content - searchBtn, y, searchBtn, fieldH, TRUE);
    y += fieldH + px(app.window, 10);
  }
  MoveWindow(app.list, left, y, content, height - y - px(app.window, 20), TRUE);
  fitColumnsForView(app);
  for (HWND combo : {app.comboCustomer, app.comboProduct, app.comboDrive, app.repairCustomer, app.repairBrand, app.repairAppearance,
                     app.repairIssue, app.repairPart, app.repairDelivery})
    if (combo)
      styleCombo(combo);
}

void fitColumnsForView(App &app) {
  if (app.view == DashboardView) {
    const int weights[] = {18, 42, 20, 20};
    fitColumns(app.list, weights, 4);
  } else if (app.view == CustomersView) {
    const int weights[] = {24, 20, 24, 32};
    fitColumns(app.list, weights, 4);
  } else if (app.view == InventoryView) {
    const int weights[] = {16, 32, 16, 16, 20};
    fitColumns(app.list, weights, 5);
  } else if (app.view == SalesView) {
    const int cartWeights[] = {52, 18, 30};
    const int weights[] = {18, 28, 18, 18, 18};
    fitColumns(app.cart, cartWeights, 3);
    fitColumns(app.list, weights, 5);
  } else if (app.view == RepairsView) {
    const int weights[] = {8, 14, 16, 16, 11, 12, 11, 12};
    fitColumns(app.list, weights, 8);
  } else if (app.view == ReportsView) {
    const int weights[] = {18, 18, 28, 18, 18};
    fitColumns(app.list, weights, 5);
  } else if (app.view == SettingsView) {
    const int weights[] = {28, 72};
    fitColumns(app.list, weights, 2);
  }
}

bool chooseFile(HWND window, bool save, std::filesystem::path &path) {
  wchar_t file[MAX_PATH]{};
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = window;
  dialog.lpstrFilter = L"Shop backup (*.json)\0*.json\0";
  dialog.lpstrFile = file;
  dialog.nMaxFile = MAX_PATH;
  dialog.Flags = OFN_EXPLORER | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
  dialog.lpstrDefExt = L"json";
  if (!(save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog)))
    return false;
  path = file;
  return true;
}

void handleAction(App &app, int index) {
  try {
    if (app.view == CustomersView) {
      if (index == 0) {
        Customer customer;
        customer.name = textOf(app.fields[0]);
        customer.phone = textOf(app.fields[1]);
        customer.email = textOf(app.fields[2]);
        customer.address = textOf(app.fields[3]);
        addCustomer(app.data, customer);
      } else if (index == 1) {
        const auto id = rowId(app);
        if (id.empty())
          throw Error("Select a customer first.");
        deleteCustomer(app.data, id);
      }
    } else if (app.view == InventoryView) {
      if (index == 0) {
        Product product;
        product.sku = textOf(app.fields[0]);
        product.name = textOf(app.fields[1]);
        product.price = parseMoney(textOf(app.fields[2]));
        product.reorder = 2;
        const int stock = textOf(app.fields[3]).empty() ? 0 : std::stoi(textOf(app.fields[3]));
        addProduct(app.data, product, stock);
      } else if (index == 1) {
        auto *product = selectedProduct(app);
        if (!product)
          throw Error("Select a product in the product list.");
        adjustStock(app.data, product->id, std::stoi(textOf(app.fields[4])), textOf(app.fields[5]));
      }
    } else if (app.view == SalesView) {
      if (index == 0) {
        auto *product = selectedProduct(app);
        if (!product)
          throw Error("Add a product before selling.");
        Line line;
        line.productId = product->id;
        line.name = product->name;
        line.qty = textOf(app.fields[0]).empty() ? 1 : std::stoi(textOf(app.fields[0]));
        line.price = product->price;
        if (line.qty < 1)
          throw Error("Quantity must be a whole number of at least 1.");
        app.saleCart.push_back(line);
      } else if (index == 1) {
        recordSale(app.data, selectedCustomerId(app), app.saleCart, parseMoney(textOf(app.fields[1]).empty() ? L"0" : textOf(app.fields[1])),
                   parseMoney(textOf(app.fields[2]).empty() ? L"0" : textOf(app.fields[2])), L"Cash", L"");
        app.saleCart.clear();
      } else if (index == 2) {
        const auto id = rowId(app);
        if (id.empty())
          throw Error("Select an invoice first.");
        addInvoicePayment(app.data, id, parseMoney(textOf(app.fields[3])), L"Cash");
      } else if (index == 3) {
        const auto id = rowId(app);
        if (id.empty())
          throw Error("Select an invoice first.");
        if (MessageBoxW(app.window, L"Void this sale and return its items to stock?", L"Shop Management", MB_YESNO | MB_ICONQUESTION) != IDYES)
          return;
        voidSale(app.data, id);
      }
    } else if (app.view == RepairsView) {
      if (index == 0) {
        Job job;
        job.customerId = selectedCustomerId(app);
        if (job.customerId.empty())
          throw Error("Choose a customer for the repair job.");
        job.device = textOf(app.fields[0]);
        job.issue = textOf(app.fields[1]);
        job.estimate = textOf(app.fields[2]).empty() ? 0 : parseMoney(textOf(app.fields[2]));
        createJob(app.data, job);
      } else {
        const auto id = rowId(app);
        if (id.empty())
          throw Error("Select a repair job first.");
        auto *job = findJob(app.data, id);
        if (index == 1) {
          static const wchar_t *flow[] = {L"Received", L"Diagnosing", L"Waiting for parts", L"In repair", L"Ready", L"Delivered"};
          std::wstring next;
          for (int i = 0; i < 5; ++i)
            if (job->status == flow[i])
              next = flow[i + 1];
          if (next.empty())
            throw Error("This job cannot move forward.");
          setJobStatus(app.data, id, next);
        } else if (index == 2) {
          auto *product = selectedProduct(app);
          if (!product)
            throw Error("Select a part.");
          addJobPart(app.data, id, product->id, std::stoi(textOf(app.fields[3])));
        } else if (index == 3) {
          setJobLabour(app.data, id, parseMoney(textOf(app.fields[4]).empty() ? L"0" : textOf(app.fields[4])));
        } else if (index == 4) {
          addJobPayment(app.data, id, parseMoney(textOf(app.fields[5])), L"Cash");
        } else if (index == 5) {
          setJobStatus(app.data, id, L"Cancelled");
        }
      }
    } else if (app.view == ReportsView) {
      refresh(app);
      return;
    } else if (app.view == SettingsView) {
      if (index == 0) {
        app.data.settings.shopName = textOf(app.fields[0]);
        app.data.settings.phone = textOf(app.fields[1]);
        app.data.settings.address = textOf(app.fields[2]);
        app.data.settings.taxRate = std::stod(textOf(app.fields[3]).empty() ? L"0" : textOf(app.fields[3]));
        app.data.settings.currency = textOf(app.fields[4]).empty() ? L"₹" : textOf(app.fields[4]);
        if (app.data.settings.shopName.empty())
          throw Error("Shop name is required.");
        applyDataDrive(app);
      } else if (index == 1) {
        if (MessageBoxW(app.window, L"Replace the current shop records with sample data?", L"Shop Management", MB_YESNO | MB_ICONQUESTION) != IDYES)
          return;
        app.data = sampleShop();
        app.saleCart.clear();
      } else if (index == 2) {
        std::filesystem::path target;
        if (!chooseFile(app.window, true, target))
          return;
        saveShop(target, app.data);
      } else if (index == 3) {
        std::filesystem::path source;
        if (!chooseFile(app.window, false, source))
          return;
        app.data = loadShop(source);
        app.saleCart.clear();
      } else if (index == 4) {
        if (MessageBoxW(app.window, L"Clear all shop records from this computer?", L"Shop Management", MB_YESNO | MB_ICONWARNING) != IDYES)
          return;
        app.data = Shop{};
        app.saleCart.clear();
      }
    }
    persist(app);
    refresh(app);
  } catch (const std::exception &error) {
    fail(app.window, error);
  }
}

LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  App *app = appFrom(window);
  switch (message) {
  case WM_CREATE: {
    auto *created = new App;
    created->window = window;
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
    created->font = CreateFontW(-MulDiv(12, static_cast<int>(GetDpiForWindow(window)), 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    created->pageBrush = CreateSolidBrush(darkPage);
    created->inputBrush = CreateSolidBrush(darkInput);
    created->headerBrush = CreateSolidBrush(headerColor);
    created->title = make(*created, L"STATIC", L"Shop Management", SS_LEFT | SS_CENTERIMAGE, 0);
    created->status = make(*created, L"STATIC", L"", SS_LEFT, 0);
    created->theme = make(*created, L"BUTTON", L"Light", WS_TABSTOP | BS_PUSHBUTTON, themeId);
    created->help = make(*created, L"BUTTON", L"Help", WS_TABSTOP | BS_PUSHBUTTON, helpId);
    const wchar_t *names[] = {L"Dashboard", L"Customers", L"Inventory", L"Sales", L"Repairs", L"Reports", L"Settings"};
    for (int i = 0; i < 7; ++i)
      created->nav[i] = make(*created, L"BUTTON", names[i], WS_TABSTOP | BS_PUSHBUTTON, navBase + i);
    for (int i = 0; i < 6; ++i) {
      created->labels[i] = make(*created, L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, 0);
      created->fields[i] = make(*created, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, fieldBase + i, WS_EX_CLIENTEDGE);
      created->actions[i] = make(*created, L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, actionBase + i);
    }
    created->comboCustomer = make(*created, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL, comboA);
    created->comboProduct = make(*created, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL, comboB);
    created->comboDrive = make(*created, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL, comboDriveId);
    styleCombo(created->comboCustomer);
    styleCombo(created->comboProduct);
    styleCombo(created->comboDrive);
    const wchar_t *repairCaptions[] = {L"Customer name", L"Mobile Number", L"Brand", L"Model", L"IMEI / SN", L"Appearance",
                                       L"Issue", L"Suspected part", L"Diagnosis", L"Amount", L"Delivery in", L"Case from",
                                       L"Device lock", L"Accessories received", L"Advance paid"};
    for (int i = 0; i < 15; ++i)
      created->repairLabels[i] = make(*created, L"STATIC", repairCaptions[i], SS_LEFT | SS_CENTERIMAGE, repairLabelBase + i);
    created->caseCustomer = make(*created, L"BUTTON", L"Customer", WS_TABSTOP | BS_PUSHBUTTON, caseCustomerId);
    created->caseShop = make(*created, L"BUTTON", L"Repair Shop", WS_TABSTOP | BS_PUSHBUTTON, caseShopId);
    created->repairCustomer = make(*created, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWN | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | CBS_AUTOHSCROLL, repairCustomerId);
    styleCombo(created->repairCustomer);
    created->repairNumber = make(*created, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, repairNumberId, WS_EX_CLIENTEDGE);
    created->repairBrand = make(*created, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL, repairBrandId);
    styleCombo(created->repairBrand);
    created->repairModel = make(*created, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, repairModelId, WS_EX_CLIENTEDGE);
    created->repairImei = make(*created, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, repairImeiId, WS_EX_CLIENTEDGE);
    created->repairSnap = make(*created, L"BUTTON", L"Snap", WS_TABSTOP | BS_PUSHBUTTON, repairSnapId);
    created->repairNoSnap = make(*created, L"BUTTON", L"No snap", WS_TABSTOP | BS_PUSHBUTTON, repairNoSnapId);
    created->repairClearImei = make(*created, L"BUTTON", L"X", WS_TABSTOP | BS_PUSHBUTTON, repairClearImeiId);
    created->repairAppearance = make(*created, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL, repairAppearanceId);
    created->repairIssue = make(*created, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL, repairIssueId);
    created->repairPart = make(*created, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWN | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | CBS_AUTOHSCROLL, repairPartId);
    styleCombo(created->repairAppearance);
    styleCombo(created->repairIssue);
    styleCombo(created->repairPart);
    created->repairDiagnosis = make(*created, L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, repairDiagnosisId, WS_EX_CLIENTEDGE);
    created->repairAmount = make(*created, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, repairAmountId, WS_EX_CLIENTEDGE);
    created->repairDelivery = make(*created, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL, repairDeliveryId);
    styleCombo(created->repairDelivery);
    for (HWND combo : {created->comboCustomer, created->comboProduct, created->comboDrive, created->repairCustomer, created->repairBrand, created->repairAppearance,
                       created->repairIssue, created->repairPart, created->repairDelivery})
      SetWindowSubclass(combo, comboProc, 3, reinterpret_cast<DWORD_PTR>(created));
    created->repairSave = make(*created, L"BUTTON", L"Save", WS_TABSTOP | BS_PUSHBUTTON, repairSaveId);
    created->repairAlert = make(*created, L"BUTTON", L"Save & Alert", WS_TABSTOP | BS_PUSHBUTTON, repairAlertId);
    created->repairPrint = make(*created, L"BUTTON", L"Save, Alert & Print", WS_TABSTOP | BS_PUSHBUTTON, repairPrintId);
    created->repairExample = make(*created, L"BUTTON", L"Example", WS_TABSTOP | BS_PUSHBUTTON, repairExampleId);
    created->repairAdvance = make(*created, L"BUTTON", L"Advance status", WS_TABSTOP | BS_PUSHBUTTON, repairAdvanceId);
    created->repairAddPart = make(*created, L"BUTTON", L"Add part", WS_TABSTOP | BS_PUSHBUTTON, repairAddPartId);
    created->repairPay = make(*created, L"BUTTON", L"Record payment", WS_TABSTOP | BS_PUSHBUTTON, repairPayId);
    created->repairCancel = make(*created, L"BUTTON", L"Cancel job", WS_TABSTOP | BS_PUSHBUTTON, repairCancelId);
    created->repairLabour = make(*created, L"BUTTON", L"Set labour", WS_TABSTOP | BS_PUSHBUTTON, repairLabourId);
    created->repairLock = make(*created, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, repairLockId, WS_EX_CLIENTEDGE);
    created->repairAccessories = make(*created, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, repairAccessoriesId, WS_EX_CLIENTEDGE);
    created->repairPaid = make(*created, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, repairPaidId, WS_EX_CLIENTEDGE);
    fillCombo(created->repairBrand, {L"Samsung", L"Apple", L"Xiaomi", L"Vivo", L"Oppo", L"Realme", L"OnePlus", L"Motorola", L"Other"}, L"");
    fillCombo(created->repairAppearance, {L"Good", L"Scratches", L"Cracked screen", L"Broken back", L"Water damage", L"Other"}, L"");
    fillCombo(created->repairIssue, {L"Display", L"Battery", L"Charging", L"Network", L"Software", L"Water damage", L"Camera", L"Speaker", L"Other"}, L"");
    fillCombo(created->repairPart, {L"Display", L"Battery", L"Charging port", L"Back panel", L"Camera", L"Speaker", L"Other"}, L"");
    const std::wstring sameDay = L"Same day (" + today() + L")";
    fillCombo(created->repairDelivery, {sameDay, L"1 day", L"2 days", L"3 days", L"1 week"}, L"");
    applyRepairHints(*created, false);
    showRepair(*created, false);
    created->searchField = make(*created, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, searchId, WS_EX_CLIENTEDGE);
    created->searchButton = make(*created, L"BUTTON", L"Search", WS_TABSTOP | BS_PUSHBUTTON, searchButtonId);
    created->list = make(*created, WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, listId, WS_EX_CLIENTEDGE);
    created->cart = make(*created, WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL, cartId, WS_EX_CLIENTEDGE);
    ListView_SetExtendedListViewStyle(created->list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    ListView_SetExtendedListViewStyle(created->cart, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    SetWindowSubclass(ListView_GetHeader(created->list), headerProc, 1, reinterpret_cast<DWORD_PTR>(created));
    SetWindowSubclass(ListView_GetHeader(created->cart), headerProc, 2, reinterpret_cast<DWORD_PTR>(created));
    wchar_t custom[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"PHONEWAY_SHOP_FILE", custom, MAX_PATH)) {
      created->path = custom;
    } else {
      created->path = readSavedShopPath();
    }
    try {
      if (!created->path.empty() && std::filesystem::exists(created->path))
        created->data = loadShop(created->path);
    } catch (const std::exception &error) {
      fail(window, error);
    }
    refresh(*created);
    applyTheme(*created);
    layout(*created);
    return 0;
  }
  case WM_GETMINMAXINFO: {
    auto *info = reinterpret_cast<MINMAXINFO *>(lparam);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int minW = MulDiv(1120, static_cast<int>(GetDpiForWindow(window)), 96);
    const int minH = MulDiv(820, static_cast<int>(GetDpiForWindow(window)), 96);
    info->ptMinTrackSize.x = std::min(minW, static_cast<int>(work.right - work.left));
    info->ptMinTrackSize.y = std::min(minH, static_cast<int>(work.bottom - work.top));
    return 0;
  }
  case WM_SIZE:
    if (app)
      layout(*app);
    return 0;
  case WM_TIMER:
    if (app && wparam == 2) {
      KillTimer(window, 2);
      fillEntries(*app, false);
      fitColumnsForView(*app);
      return 0;
    }
    break;
  case WM_DPICHANGED:
    if (app) {
      if (app->font)
        DeleteObject(app->font);
      app->font = CreateFontW(-MulDiv(12, static_cast<int>(GetDpiForWindow(window)), 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
      const auto applyFont = [&](HWND control) {
        if (control)
          SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(app->font), TRUE);
      };
      for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
        applyFont(child);
      const RECT *suggested = reinterpret_cast<RECT *>(lparam);
      SetWindowPos(window, nullptr, suggested->left, suggested->top, suggested->right - suggested->left, suggested->bottom - suggested->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      layout(*app);
    }
    return 0;
  case WM_COMMAND:
    if (!app)
      break;
    if (HIWORD(wparam) == CBN_SELCHANGE && LOWORD(wparam) == repairCustomerId) {
      const int index = static_cast<int>(SendMessageW(app->repairCustomer, CB_GETCURSEL, 0, 0));
      if (index >= 0 && index < static_cast<int>(app->data.customers.size()))
        setText(app->repairNumber, app->data.customers[static_cast<size_t>(index)].phone);
      clearComboSelection(app->repairCustomer);
      return 0;
    }
    if (HIWORD(wparam) == CBN_SELCHANGE && LOWORD(wparam) == repairPartId) {
      clearComboSelection(app->repairPart);
      return 0;
    }
    if (HIWORD(wparam) == CBN_SELCHANGE && LOWORD(wparam) == comboDriveId) {
      try {
        applyDataDrive(*app);
        persist(*app);
        refresh(*app);
        layout(*app);
      } catch (const std::exception &error) {
        fillDriveCombo(*app);
        fail(app->window, error);
      }
      return 0;
    }
    if (HIWORD(wparam) == CBN_SETFOCUS || HIWORD(wparam) == CBN_KILLFOCUS || HIWORD(wparam) == CBN_DROPDOWN ||
        HIWORD(wparam) == CBN_CLOSEUP) {
      InvalidateRect(reinterpret_cast<HWND>(lparam), nullptr, TRUE);
    }
    if (LOWORD(wparam) == searchId && HIWORD(wparam) == EN_CHANGE) {
      KillTimer(window, 2);
      SetTimer(window, 2, 180, nullptr);
      return 0;
    }
    if (HIWORD(wparam) == BN_CLICKED) {
      const int id = LOWORD(wparam);
      if (id >= caseCustomerId && id <= repairLabourId) {
        handleRepair(*app, id);
        layout(*app);
        return 0;
      }
      if (id >= navBase && id < navBase + 7) {
        const int next = id - navBase;
        if (app->view != next) {
          for (HWND field : app->fields)
            setText(field, L"");
          app->view = next;
        }
        refresh(*app);
        layout(*app);
        redrawApp(*app);
      } else if (id >= actionBase && id < actionBase + 6) {
        handleAction(*app, id - actionBase);
        layout(*app);
      } else if (id == searchButtonId) {
        KillTimer(window, 2);
        fillEntries(*app, false);
        fitColumnsForView(*app);
      } else if (id == themeId) {
        app->dark = !app->dark;
        applyTheme(*app);
      } else if (id == helpId) {
        MessageBoxW(window,
                    L"Phoneway Shop Management 1.1.0\n\nOpen Repairs to create a repair case. Choose Customer or Repair Shop, enter the name, mobile number, brand, model, IMEI, device lock, accessories, issue, advance and delivery. "
                    L"Save keeps the case. Save & Alert copies the customer message. Save, Alert & Print also prints the case slip. Example shows a sample case as hints. Click a field to clear its hint and type the real value. Use Search to show entries that match a customer name, mobile number or any other typed text.\n\nPHONEWAY TECHNICAL INSTITUTE",
                    L"Help and About", MB_OK | MB_ICONINFORMATION);
      }
    }
    return 0;
  case WM_MEASUREITEM: {
    auto *measure = reinterpret_cast<MEASUREITEMSTRUCT *>(lparam);
    if (measure && measure->CtlType == ODT_COMBOBOX) {
      measure->itemHeight = static_cast<UINT>(MulDiv(26, static_cast<int>(GetDpiForWindow(window)), 96));
      return TRUE;
    }
    break;
  }
  case WM_DRAWITEM: {
    const auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(lparam);
    if (item.CtlType == ODT_COMBOBOX) {
      drawCombo(item, app);
      return TRUE;
    }
    const bool navButton = item.CtlID >= navBase && item.CtlID < navBase + 7;
    phoneway_ui::drawButton(item, RGB(47, 111, 191), app && (app->dark || item.CtlID == themeId || item.CtlID == helpId),
                            navButton && app && item.CtlID == static_cast<UINT>(navBase + app->view), !navButton);
    return TRUE;
  }
  case WM_CTLCOLORSTATIC: {
    HDC dc = reinterpret_cast<HDC>(wparam);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, app && app->dark ? darkInk : ink);
    return reinterpret_cast<LRESULT>(app ? app->pageBrush : GetStockObject(WHITE_BRUSH));
  }
  case WM_CTLCOLOREDIT:
  case WM_CTLCOLORLISTBOX: {
    HDC dc = reinterpret_cast<HDC>(wparam);
    SetBkColor(dc, app && app->dark ? darkInput : RGB(255, 255, 255));
    SetTextColor(dc, app && app->dark ? darkInk : ink);
    return reinterpret_cast<LRESULT>(app ? app->inputBrush : GetStockObject(WHITE_BRUSH));
  }
  case WM_NOTIFY: {
    const auto *notify = reinterpret_cast<NMHDR *>(lparam);
    if (app && notify && notify->code == NM_CUSTOMDRAW &&
        (notify->hwndFrom == ListView_GetHeader(app->list) || notify->hwndFrom == ListView_GetHeader(app->cart))) {
      auto *draw = reinterpret_cast<NMCUSTOMDRAW *>(lparam);
      if (draw->dwDrawStage == CDDS_PREPAINT)
        return CDRF_NOTIFYITEMDRAW;
      if (draw->dwDrawStage == CDDS_ITEMPREPAINT) {
        HBRUSH brush = CreateSolidBrush(app->dark ? RGB(24, 38, 51) : RGB(245, 247, 250));
        FillRect(draw->hdc, &draw->rc, brush);
        DeleteObject(brush);
        wchar_t text[128]{};
        HDITEMW item{};
        item.mask = HDI_TEXT;
        item.pszText = text;
        item.cchTextMax = 128;
        Header_GetItem(notify->hwndFrom, static_cast<int>(draw->dwItemSpec), &item);
        SetBkMode(draw->hdc, TRANSPARENT);
        SetTextColor(draw->hdc, app->dark ? darkInk : ink);
        RECT label = draw->rc;
        label.left += 8;
        DrawTextW(draw->hdc, text, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
        return CDRF_SKIPDEFAULT;
      }
    }
    if (app && notify && (notify->idFrom == listId || notify->idFrom == cartId) && notify->code == NM_CUSTOMDRAW) {
      auto *draw = reinterpret_cast<NMLVCUSTOMDRAW *>(lparam);
      if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
        return CDRF_NOTIFYITEMDRAW;
      if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        draw->clrText = app->dark ? darkInk : ink;
        draw->clrTextBk = app->dark ? darkInput : RGB(255, 255, 255);
        return CDRF_NEWFONT;
      }
    }
    break;
  }
  case WM_ERASEBKGND: {
    RECT rect{};
    GetClientRect(window, &rect);
    FillRect(reinterpret_cast<HDC>(wparam), &rect, app ? app->pageBrush : reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));
    return 1;
  }
  case WM_DESTROY:
    if (app) {
      DeleteObject(app->font);
      DeleteObject(app->pageBrush);
      DeleteObject(app->inputBrush);
      DeleteObject(app->headerBrush);
      delete app;
      SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    }
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(window, message, wparam, lparam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
  SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  enableDarkModeSupport();
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
  InitCommonControlsEx(&controls);
  WNDCLASSW cls{};
  cls.lpfnWndProc = proc;
  cls.hInstance = instance;
  cls.lpszClassName = L"PhonewayShopManagement";
  cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
  cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  if (!RegisterClassW(&cls))
    return 1;
  HWND window = CreateWindowExW(0, cls.lpszClassName, L"Phoneway Shop Management", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(1320, GetDpiForSystem(), 96), MulDiv(920, GetDpiForSystem(), 96),
                                nullptr, nullptr, instance, nullptr);
  if (!window)
    return 1;
  ShowWindow(window, show);
  fitWindow(window);
  UpdateWindow(window);
  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    if (!IsDialogMessageW(window, &message)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  return static_cast<int>(message.wParam);
}
