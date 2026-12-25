#pragma once
#include <algorithm>
#include <cwchar>
#include <string>
#include <windows.h>

namespace phoneway_ui {
inline DWORD styledButton(const wchar_t *type, DWORD style) {
  if (wcscmp(type, L"BUTTON") == 0 && (style & BS_TYPEMASK) == BS_PUSHBUTTON)
    return style | BS_OWNERDRAW;
  return style;
}
inline COLORREF blend(COLORREF first, COLORREF second, unsigned percent) {
  const auto channel = [percent](unsigned a, unsigned b) {
    return (a * (100 - percent) + b * percent) / 100;
  };
  return RGB(channel(GetRValue(first), GetRValue(second)),
             channel(GetGValue(first), GetGValue(second)),
             channel(GetBValue(first), GetBValue(second)));
}
inline void drawButton(const DRAWITEMSTRUCT &item, COLORREF accent, bool dark,
                       bool primary, bool focusRing = true) {
  const bool disabled = (item.itemState & ODS_DISABLED) != 0,
             pressed = (item.itemState & ODS_SELECTED) != 0;
  const COLORREF base = dark ? RGB(19, 41, 58) : RGB(255, 255, 255);
  COLORREF fill =
      primary ? accent : (dark ? RGB(38, 57, 74) : RGB(244, 248, 252));
  COLORREF border =
      primary ? accent : (dark ? RGB(76, 103, 125) : RGB(186, 204, 219));
  COLORREF ink = primary || dark ? RGB(248, 250, 252) : RGB(26, 44, 62);
  if (disabled) {
    fill = blend(fill, base, 60);
    border = blend(border, base, 65);
    ink = blend(ink, base, 44);
  }
  if (pressed && !disabled) {
    fill = blend(fill, RGB(0, 0, 0), 18);
  }
  HBRUSH background = CreateSolidBrush(base);
  FillRect(item.hDC, &item.rcItem, background);
  DeleteObject(background);
  RECT rect = item.rcItem;
  InflateRect(&rect, -1, -1);
  HBRUSH brush = CreateSolidBrush(fill);
  HPEN pen = CreatePen(PS_SOLID, 1, border);
  auto oldBrush = SelectObject(item.hDC, brush);
  auto oldPen = SelectObject(item.hDC, pen);
  const int radius = std::max(
      6, MulDiv(8, static_cast<int>(GetDpiForWindow(item.hwndItem)), 96));
  RoundRect(item.hDC, rect.left, rect.top, rect.right, rect.bottom, radius,
            radius);
  SelectObject(item.hDC, oldBrush);
  SelectObject(item.hDC, oldPen);
  DeleteObject(brush);
  DeleteObject(pen);
  int length = GetWindowTextLengthW(item.hwndItem);
  std::wstring label(static_cast<size_t>(length) + 1, L'\0');
  GetWindowTextW(item.hwndItem, label.data(), length + 1);
  auto font =
      reinterpret_cast<HFONT>(SendMessageW(item.hwndItem, WM_GETFONT, 0, 0));
  HGDIOBJ oldFont = font ? SelectObject(item.hDC, font) : nullptr;
  SetBkMode(item.hDC, TRANSPARENT);
  SetTextColor(item.hDC, ink);
  InflateRect(&rect, -4, -2);
  DrawTextW(item.hDC, label.c_str(), length, &rect,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                DT_NOPREFIX);
  if (oldFont)
    SelectObject(item.hDC, oldFont);
  if (focusRing && (item.itemState & ODS_FOCUS)) {
    RECT focus = item.rcItem;
    InflateRect(&focus, -4, -4);
    DrawFocusRect(item.hDC, &focus);
  }
}
} // namespace phoneway_ui
