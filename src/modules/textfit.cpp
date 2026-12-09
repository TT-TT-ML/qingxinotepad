#include "textfit.h"
#include <algorithm>

namespace
{

int DpiY()
{
    HDC dc = GetDC(nullptr);
    if (!dc)
        return 96;
    const int dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(nullptr, dc);
    return dpi > 0 ? dpi : 96;
}

} // namespace

HFONT UiFont()
{
    static HFONT cached = nullptr;
    static int cachedDpi = 0;
    const int dpi = DpiY();
    if (cached && cachedDpi == dpi)
        return cached;
    if (cached)
        DeleteObject(cached);
    cachedDpi = dpi;
    cached = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                         DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    if (!cached)
        cached = reinterpret_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    return cached;
}

int TextWidth(HFONT font, const wchar_t *text)
{
    if (!text || !*text)
        return 0;
    HDC dc = GetDC(nullptr);
    if (!dc)
        return 0;
    HGDIOBJ old = nullptr;
    if (font)
        old = SelectObject(dc, font);
    SIZE sz = {};
    GetTextExtentPoint32W(dc, text, static_cast<int>(wcslen(text)), &sz);
    if (old)
        SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    return sz.cx;
}

int TextWidth(HFONT font, const std::wstring &text)
{
    return TextWidth(font, text.c_str());
}

int FitButtonWidth(HFONT font, const std::wstring &text, int extra, int minWidth)
{
    int w = TextWidth(font, text) + extra;
    return w < minWidth ? minWidth : w;
}

int FitLabelWidth(HFONT font, const std::wstring &text, int extra)
{
    return TextWidth(font, text) + extra;
}

void ApplyUiFontToChildren(HWND parent, HFONT font)
{
    if (!parent || !font)
        return;
    EnumChildWindows(parent,
                     [](HWND h, LPARAM lp) -> BOOL
                     {
                         SendMessageW(h, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
                         return TRUE;
                     },
                     reinterpret_cast<LPARAM>(font));
}

HWND CreateFitButton(HWND parent, HFONT font, int x, int y, int height, int id, DWORD style,
                     const std::wstring &text, int extra, int minWidth)
{
    const int w = FitButtonWidth(font, text, extra, minWidth);
    HWND h = CreateWindowExW(0, L"BUTTON", text.c_str(), WS_CHILD | WS_VISIBLE | style, x, y, w,
                             height, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             nullptr, nullptr);
    if (h && font)
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return h;
}