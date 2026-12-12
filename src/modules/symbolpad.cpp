#include "symbolpad.h"
#include "core/globals.h"
#include "core/storage.h"
#include "netlib.h"
#include "resource.h"
#include "textfit.h"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <cwctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>

namespace
{

const wchar_t *kPadClass = L"QingxiSymbolPad";
const wchar_t *kGridClass = L"QingxiSymbolGrid";

const int kCols = 10;
const int kRows = 5;
const int kCell = 30;
const int kGridW = kCols * kCell;
const int kGridH = kRows * kCell;

const int kIdSearch = 1001;
const int kIdStatus = 1002;

const UINT kMsgInsert = WM_APP + 0x51;
const UINT kMsgHover = WM_APP + 0x52;
const UINT kMsgFetchDone = WM_APP + 0x53;

// 官方总表：程序首次启动时后台拉一次，解析后压成紧凑表缓存在数据目录
const wchar_t *kTableUrl = L"https://www.unicode.org/Public/UCD/latest/ucd/UnicodeData.txt";

struct Entry
{
    unsigned int cp;
    std::wstring name;
};

std::vector<Entry> g_entries;
std::vector<int> g_view;

HWND g_pad = nullptr;
HWND g_grid = nullptr;
HWND g_search = nullptr;
HWND g_status = nullptr;
HWND g_tip = nullptr;
bool g_classReady = false;

int g_rowOff = 0;
int g_hover = -1;

HFONT g_fSym = nullptr;
HFONT g_fEmoji = nullptr;
HFONT g_fCjk = nullptr;
HFONT g_fHex = nullptr;
std::unordered_map<unsigned int, HFONT> g_fontPick;

void MakeFonts()
{
    if (g_fSym)
        return;
    auto mk = [](int px, const wchar_t *face)
    {
        return CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face);
    };
    g_fSym = mk(16, L"Segoe UI Symbol");
    g_fEmoji = mk(16, L"Segoe UI Emoji");
    g_fCjk = mk(16, L"Microsoft YaHei UI");
    g_fHex = mk(9, L"Microsoft YaHei UI");
}

void DropFonts()
{
    for (HFONT f : {g_fSym, g_fEmoji, g_fCjk, g_fHex})
        if (f)
            DeleteObject(f);
    g_fSym = g_fEmoji = g_fCjk = g_fHex = nullptr;
    g_fontPick.clear();
}

volatile LONG g_fetching = 0;
bool g_loading = false;
std::wstring g_loadError;

std::wstring CachePath()
{
    const std::wstring root = StorageDataRoot();
    if (root.empty())
        return std::wstring();
    CreateDirectoryW(root.c_str(), nullptr);
    return root + L"\\unicode_symbols.txt";
}

bool SkipCategory(const std::string &cat)
{
    return cat == "Cc" || cat == "Cs" || cat == "Co" || cat == "Cn" || cat == "Mn" || cat == "Me" ||
           cat == "Cf" || cat == "Zl" || cat == "Zp";
}

// 官方 UnicodeData.txt（UTF-8）→ 紧凑表 "HEX4<TAB>NAME"：
// 去掉 <...> 命名的控制字符/区间标记，去掉不可见类别
bool CompactFromOfficial(const std::string &raw, std::string &out)
{
    out.clear();
    size_t pos = 0;
    while (pos < raw.size())
    {
        size_t nl = raw.find('\n', pos);
        if (nl == std::string::npos)
            nl = raw.size();
        std::string line = raw.substr(pos, nl - pos);
        pos = nl + 1;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        const size_t f1 = line.find(';');
        if (f1 == std::string::npos)
            continue;
        const size_t f2 = line.find(';', f1 + 1);
        if (f2 == std::string::npos)
            continue;
        const size_t f3 = line.find(';', f2 + 1);
        const std::string name = line.substr(f1 + 1, f2 - f1 - 1);
        const std::string cat =
            line.substr(f2 + 1, (f3 == std::string::npos ? line.size() : f3) - f2 - 1);
        if (name.empty() || name[0] == '<')
            continue;
        if (SkipCategory(cat))
            continue;
        const unsigned long cp = std::strtoul(line.c_str(), nullptr, 16);
        if (cp == 0 || cp > 0x10FFFFu)
            continue;
        char hex[16] = {};
        std::snprintf(hex, sizeof(hex), "%04lX", cp);
        out += hex;
        out += '\t';
        out += name;
        out += '\n';
    }
    return !out.empty();
}

bool ParseCompact(const std::string &bytes)
{
    if (bytes.empty())
        return false;
    const int wlen = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (wlen <= 0)
        return false;
    std::wstring text(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), &text[0], wlen);

    size_t pos = 0;
    while (pos < text.size())
    {
        size_t nl = text.find(L'\n', pos);
        if (nl == std::wstring::npos)
            nl = text.size();
        const size_t tab = text.find(L'\t', pos);
        if (tab != std::wstring::npos && tab < nl && tab > pos)
        {
            Entry e = {};
            e.cp = static_cast<unsigned int>(wcstoul(text.substr(pos, tab - pos).c_str(), nullptr, 16));
            e.name = text.substr(tab + 1, nl - tab - 1);
            while (!e.name.empty() && (e.name.back() == L'\r' || e.name.back() == L' '))
                e.name.pop_back();
            if (e.cp && !e.name.empty())
                g_entries.push_back(e);
        }
        pos = nl + 1;
    }
    return !g_entries.empty();
}

bool LoadFromCache()
{
    if (!g_entries.empty())
        return true;
    const std::wstring path = CachePath();
    if (path.empty())
        return false;
    std::string bytes;
    if (NetReadLocalFile(path, bytes) != 0)
        return false;
    return ParseCompact(bytes);
}

DWORD WINAPI FetchThread(LPVOID param)
{
    HWND notify = static_cast<HWND>(param);
    bool ok = false;
    std::string raw;
    std::wstring err;
    if (NetGetString(kTableUrl, raw, err, 60000) && !raw.empty())
    {
        std::string compact;
        if (CompactFromOfficial(raw, compact))
        {
            const std::wstring path = CachePath();
            if (!path.empty())
            {
                HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                       FILE_ATTRIBUTE_NORMAL, nullptr);
                if (h != INVALID_HANDLE_VALUE)
                {
                    DWORD wrote = 0;
                    ok = WriteFile(h, compact.data(), static_cast<DWORD>(compact.size()), &wrote, nullptr) &&
                         wrote == compact.size();
                    CloseHandle(h);
                    if (!ok)
                        DeleteFileW(path.c_str());
                }
            }
        }
    }
    InterlockedExchange(&g_fetching, 0);
    if (notify && IsWindow(notify))
        PostMessageW(notify, kMsgFetchDone, ok ? 1 : 0, 0);
    return 0;
}

void StartFetch(HWND notify)
{
    if (InterlockedCompareExchange(&g_fetching, 1, 0) != 0)
        return;
    HANDLE th = CreateThread(nullptr, 0, FetchThread, notify, 0, nullptr);
    if (th)
        CloseHandle(th);
    else
        InterlockedExchange(&g_fetching, 0);
}

void PutCharAt(unsigned int cp, wchar_t *buf);
void ScrollInfo();
void UpdateStatus();

HFONT FontFor(unsigned int cp)
{
    auto it = g_fontPick.find(cp);
    if (it != g_fontPick.end())
        return it->second;

    wchar_t buf[3] = {};
    PutCharAt(cp, buf);
    const int len = buf[1] ? 2 : 1;

    HFONT pick = g_fEmoji;
    HDC dc = GetDC(nullptr);
    if (dc)
    {
        HFONT cand[3] = {g_fSym, g_fCjk, g_fEmoji};
        for (HFONT f : cand)
        {
            HGDIOBJ old = SelectObject(dc, f);
            WORD gi[2] = {0xFFFF, 0xFFFF};
            const DWORD r = GetGlyphIndicesW(dc, buf, len, gi, GGI_MARK_NONEXISTING_GLYPHS);
            SelectObject(dc, old);
            bool ok = r != GDI_ERROR;
            for (int i = 0; i < len && ok; ++i)
                if (gi[i] == 0xFFFF)
                    ok = false;
            if (ok)
            {
                pick = f;
                break;
            }
        }
        ReleaseDC(nullptr, dc);
    }
    g_fontPick[cp] = pick;
    return pick;
}

// 真正画一遍看有没有像素落笔：GDI 拿不到彩色 emoji 的字形索引，
// 但有些能用单色回退画出来，只有实画才分得清
bool Renderable(unsigned int cp)
{
    static std::unordered_map<unsigned int, bool> cache;
    auto it = cache.find(cp);
    if (it != cache.end())
        return it->second;

    bool ok = false;
    HFONT font = FontFor(cp);
    HDC screen = GetDC(nullptr);
    if (screen && font)
    {
        const int bw = 34;
        const int bh = 22;
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = bw;
        bi.bmiHeader.biHeight = -bh;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void *bits = nullptr;
        HDC mem = CreateCompatibleDC(screen);
        HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (mem && dib && bits)
        {
            HGDIOBJ oldBmp = SelectObject(mem, dib);
            HGDIOBJ oldFont = SelectObject(mem, font);
            RECT all = {0, 0, bw, bh};
            HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
            FillRect(mem, &all, white);
            DeleteObject(white);
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, RGB(0, 0, 0));
            wchar_t buf[3] = {};
            PutCharAt(cp, buf);
            DrawTextW(mem, buf, -1, &all, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            const unsigned char *p = static_cast<const unsigned char *>(bits);
            const size_t total = static_cast<size_t>(bw) * static_cast<size_t>(bh) * 4;
            for (size_t i = 0; i + 2 < total; i += 4)
            {
                if (p[i] < 250 || p[i + 1] < 250 || p[i + 2] < 250)
                {
                    ok = true;
                    break;
                }
            }
            SelectObject(mem, oldFont);
            SelectObject(mem, oldBmp);
        }
        if (dib)
            DeleteObject(dib);
        if (mem)
            DeleteDC(mem);
        ReleaseDC(nullptr, screen);
    }
    cache[cp] = ok;
    return ok;
}

void PutCharAt(unsigned int cp, wchar_t *buf)
{
    buf[0] = 0;
    buf[1] = 0;
    buf[2] = 0;
    if (cp <= 0xFFFF)
        buf[0] = static_cast<wchar_t>(cp);
    else
    {
        const unsigned int v = cp - 0x10000;
        buf[0] = static_cast<wchar_t>(0xD800 + (v >> 10));
        buf[1] = static_cast<wchar_t>(0xDC00 + (v & 0x3FF));
    }
}

int HitTest(int x, int y)
{
    if (x < 0 || y < 0 || x >= kGridW || y >= kGridH)
        return -1;
    const int col = x / kCell;
    const int row = y / kCell;
    const int idx = (g_rowOff + row) * kCols + col;
    if (idx < 0 || idx >= static_cast<int>(g_view.size()))
        return -1;
    return idx;
}

std::wstring Describe(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(g_view.size()))
        return std::wstring();
    const Entry &e = g_entries[static_cast<size_t>(g_view[static_cast<size_t>(idx)])];
    wchar_t hex[16] = {};
    swprintf_s(hex, L"U+%04X", e.cp);
    return std::wstring(hex) + L"   " + e.name;
}

void ScrollInfo()
{
    if (!g_grid)
        return;
    const int total = static_cast<int>(g_view.size());
    const int totalRows = (total + kCols - 1) / kCols;
    int maxOff = totalRows - kRows;
    if (maxOff < 0)
        maxOff = 0;
    if (g_rowOff > maxOff)
        g_rowOff = maxOff;
    if (g_rowOff < 0)
        g_rowOff = 0;
    SCROLLINFO si = {};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = totalRows > 0 ? totalRows - 1 : 0;
    si.nPage = static_cast<UINT>(kRows);
    si.nPos = g_rowOff;
    SetScrollInfo(g_grid, SB_VERT, &si, TRUE);
}

void UpdateStatus()
{
    if (!g_status)
        return;
    std::wstring text = Describe(g_hover);
    if (text.empty())
    {
        if (g_entries.empty())
            text = g_loading ? L"正在从 unicode.org 拉取符号表…" : g_loadError;
        else
        {
            wchar_t buf[128] = {};
            swprintf_s(buf, L"共 %d 个符号，匹配 %d 个", static_cast<int>(g_entries.size()),
                       static_cast<int>(g_view.size()));
            text = buf;
        }
    }
    SetWindowTextW(g_status, text.c_str());
}

void ApplyFilter(const std::wstring &raw)
{
    std::wstring q;
    for (wchar_t ch : raw)
        if (!iswspace(ch))
            q.push_back(static_cast<wchar_t>(towupper(ch)));

    std::wstring hex = q;
    if (hex.rfind(L"U+", 0) == 0)
        hex = hex.substr(2);
    else if (hex.rfind(L"0X", 0) == 0)
        hex = hex.substr(2);
    bool hexOnly = !hex.empty();
    if (hexOnly)
        for (wchar_t ch : hex)
            if (!iswxdigit(ch))
            {
                hexOnly = false;
                break;
            }

    g_view.clear();
    g_view.reserve(g_entries.size());
    for (size_t i = 0; i < g_entries.size(); ++i)
    {
        const Entry &e = g_entries[i];
        bool hit = q.empty();
        if (!hit && e.name.find(q) != std::wstring::npos)
            hit = true;
        if (!hit && hexOnly)
        {
            wchar_t buf[16] = {};
            swprintf_s(buf, L"%04X", e.cp);
            if (wcsstr(buf, hex.c_str()) != nullptr)
                hit = true;
        }
        if (hit)
            g_view.push_back(static_cast<int>(i));
    }

    g_rowOff = 0;
    g_hover = -1;
    ScrollInfo();
    if (g_grid)
        InvalidateRect(g_grid, nullptr, TRUE);
    UpdateStatus();
}

void PaintGrid(HWND hwnd)
{
    PAINTSTRUCT ps = {};
    HDC dcScreen = BeginPaint(hwnd, &ps);
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    HDC dc = CreateCompatibleDC(dcScreen);
    HBITMAP bmp = CreateCompatibleBitmap(dcScreen, (std::max)(1L, rc.right), (std::max)(1L, rc.bottom));
    HGDIOBJ oldBmp = SelectObject(dc, bmp);

    HBRUSH bg = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);

    if (g_entries.empty())
    {
        // 表还没到手：中间写一行状态，别给一片空白
        HGDIOBJ oldF = SelectObject(dc, g_fHex);
        SetTextColor(dc, RGB(120, 126, 136));
        const wchar_t *msg = g_loading ? L"正在从 unicode.org 拉取 Unicode 符号表，请稍候…"
                                       : (g_loadError.empty() ? L"符号表为空" : g_loadError.c_str());
        RECT mr = rc;
        mr.top = 20;
        DrawTextW(dc, msg, -1, &mr, DT_CENTER | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, oldF);
        BitBlt(dcScreen, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, oldBmp);
        DeleteObject(bmp);
        DeleteDC(dc);
        EndPaint(hwnd, &ps);
        return;
    }

    HPEN pen = CreatePen(PS_SOLID, 1, RGB(226, 230, 236));
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    HGDIOBJ oldFont = SelectObject(dc, g_fHex);

    const int total = static_cast<int>(g_view.size());
    for (int r = 0; r < kRows; ++r)
    {
        for (int c = 0; c < kCols; ++c)
        {
            const int idx = (g_rowOff + r) * kCols + c;
            if (idx >= total)
                continue;
            const int x = c * kCell;
            const int y = r * kCell;
            if (idx == g_hover)
            {
                RECT fill = {x, y, x + kCell, y + kCell};
                HBRUSH hb = CreateSolidBrush(RGB(228, 238, 254));
                FillRect(dc, &fill, hb);
                DeleteObject(hb);
            }
            Rectangle(dc, x, y, x + kCell, y + kCell);

            const Entry &e = g_entries[static_cast<size_t>(g_view[static_cast<size_t>(idx)])];
            wchar_t ch[3] = {};
            PutCharAt(e.cp, ch);

            HFONT gf = FontFor(e.cp);
            if (gf && Renderable(e.cp))
            {
                SelectObject(dc, gf);
                SetTextColor(dc, RGB(32, 34, 38));
                RECT gr = {x, y + 1, x + kCell, y + 20};
                DrawTextW(dc, ch, -1, &gr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            else
            {
                // 本机字体没有这个字形：画个灰色问号，不假装有
                SelectObject(dc, g_fHex);
                SetTextColor(dc, RGB(200, 204, 212));
                RECT gr = {x, y + 3, x + kCell, y + 19};
                DrawTextW(dc, L"?", -1, &gr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }

            SelectObject(dc, g_fHex);
            SetTextColor(dc, RGB(152, 158, 168));
            wchar_t hex[16] = {};
            swprintf_s(hex, L"%04X", e.cp);
            RECT hr = {x, y + 17, x + kCell, y + 28};
            DrawTextW(dc, hex, -1, &hr, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }

    SelectObject(dc, oldFont);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
    BitBlt(dcScreen, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(hwnd, &ps);
}

void TipText(int idx)
{
    if (!g_tip || !g_grid)
        return;
    const std::wstring t = Describe(idx);
    TOOLINFOW ti = {};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_IDISHWND;
    ti.hwnd = g_grid;
    ti.uId = reinterpret_cast<UINT_PTR>(g_grid);
    ti.lpszText = const_cast<LPWSTR>(t.c_str());
    SendMessageW(g_tip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
}

LRESULT CALLBACK GridProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_PAINT:
        PaintGrid(hwnd);
        return 0;
    case WM_MOUSEMOVE:
    {
        const int idx = HitTest(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        if (idx != g_hover)
        {
            g_hover = idx;
            InvalidateRect(hwnd, nullptr, FALSE);
            SendMessageW(GetParent(hwnd), kMsgHover, static_cast<WPARAM>(idx), 0);
            TipText(idx);
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
    {
        const int idx = HitTest(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        if (idx >= 0)
        {
            const Entry &e = g_entries[static_cast<size_t>(g_view[static_cast<size_t>(idx)])];
            SendMessageW(GetParent(hwnd), kMsgInsert, static_cast<WPARAM>(e.cp), 0);
        }
        SetFocus(hwnd);
        return 0;
    }
    case WM_MOUSEWHEEL:
    {
        const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        g_rowOff -= (delta / WHEEL_DELTA) * 2;
        ScrollInfo();
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    case WM_VSCROLL:
    {
        const int total = static_cast<int>(g_view.size());
        const int totalRows = (total + kCols - 1) / kCols;
        int maxOff = totalRows - kRows;
        if (maxOff < 0)
            maxOff = 0;
        switch (LOWORD(wParam))
        {
        case SB_LINEUP:
            g_rowOff -= 1;
            break;
        case SB_LINEDOWN:
            g_rowOff += 1;
            break;
        case SB_PAGEUP:
            g_rowOff -= kRows;
            break;
        case SB_PAGEDOWN:
            g_rowOff += kRows;
            break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
        {
            SCROLLINFO si = {};
            si.cbSize = sizeof(si);
            si.fMask = SIF_TRACKPOS;
            GetScrollInfo(hwnd, SB_VERT, &si);
            g_rowOff = si.nTrackPos;
            break;
        }
        default:
            return 0;
        }
        if (g_rowOff > maxOff)
            g_rowOff = maxOff;
        if (g_rowOff < 0)
            g_rowOff = 0;
        ScrollInfo();
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    case WM_KEYDOWN:
    {
        const int total = static_cast<int>(g_view.size());
        const int totalRows = (total + kCols - 1) / kCols;
        int maxOff = totalRows - kRows;
        if (maxOff < 0)
            maxOff = 0;
        int idx = g_hover;
        if (idx < 0)
            idx = g_rowOff * kCols;
        if (wParam == VK_ESCAPE)
        {
            SendMessageW(GetParent(hwnd), WM_CLOSE, 0, 0);
            return 0;
        }
        if (wParam == VK_RETURN && idx >= 0 && idx < total)
        {
            const Entry &e = g_entries[static_cast<size_t>(g_view[static_cast<size_t>(idx)])];
            SendMessageW(GetParent(hwnd), kMsgInsert, static_cast<WPARAM>(e.cp), 0);
            return 0;
        }
        int row = idx / kCols;
        int col = idx % kCols;
        switch (wParam)
        {
        case VK_LEFT:
            idx -= 1;
            break;
        case VK_RIGHT:
            idx += 1;
            break;
        case VK_UP:
            idx -= kCols;
            break;
        case VK_DOWN:
            idx += kCols;
            break;
        case VK_PRIOR:
            idx -= kCols * kRows;
            break;
        case VK_NEXT:
            idx += kCols * kRows;
            break;
        default:
            return 0;
        }
        if (idx < 0)
            idx = 0;
        if (idx >= total)
            idx = total - 1;
        if (idx < 0)
            return 0;
        row = idx / kCols;
        col = idx % kCols;
        (void)col;
        if (row < g_rowOff)
            g_rowOff = row;
        if (row >= g_rowOff + kRows)
            g_rowOff = row - kRows + 1;
        if (g_rowOff > maxOff)
            g_rowOff = maxOff;
        if (g_rowOff < 0)
            g_rowOff = 0;
        g_hover = idx;
        ScrollInfo();
        InvalidateRect(hwnd, nullptr, TRUE);
        SendMessageW(GetParent(hwnd), kMsgHover, static_cast<WPARAM>(idx), 0);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void InsertSymbol(unsigned int cp)
{
    wchar_t buf[3] = {};
    PutCharAt(cp, buf);
    if (g_hwndEditor)
        SendMessageW(g_hwndEditor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(buf));
}

void Layout(HWND hwnd)
{
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    const int pad = 10;
    const int editH = 26;
    MoveWindow(g_search, pad, pad, rc.right - pad * 2, editH, TRUE);
    const int gridY = pad + editH + 8;
    MoveWindow(g_grid, pad, gridY, kGridW + GetSystemMetrics(SM_CXVSCROLL), kGridH, TRUE);
    const int statusY = gridY + kGridH + 6;
    MoveWindow(g_status, pad, statusY, rc.right - pad * 2, 20, TRUE);
}

LRESULT CALLBACK PadProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        MakeFonts();
        if (!LoadFromCache())
        {
            g_loading = true;
            g_loadError.clear();
            StartFetch(hwnd);
        }
        HFONT ui = UiFont();
        g_search = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                   WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 10, 10, 300, 26, hwnd,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSearch)), nullptr, nullptr);
        SendMessageW(g_search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"编号 2192 / U+2192   名称 ARROW"));
        g_grid = CreateWindowExW(0, kGridClass, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL, 10, 44,
                                 kGridW + GetSystemMetrics(SM_CXVSCROLL), kGridH, hwnd, nullptr, nullptr, nullptr);
        g_status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                                   10, 200, 300, 20, hwnd,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdStatus)), nullptr, nullptr);

        for (HWND h : {g_search, g_status})
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(ui), TRUE);

        g_tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
                                CW_USEDEFAULT, CW_USEDEFAULT, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (g_tip)
        {
            TOOLINFOW ti = {};
            ti.cbSize = sizeof(ti);
            ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
            ti.hwnd = g_grid;
            ti.uId = reinterpret_cast<UINT_PTR>(g_grid);
            ti.lpszText = const_cast<LPWSTR>(L"");
            SendMessageW(g_tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
            SendMessageW(g_tip, TTM_SETDELAYTIME, TTDT_INITIAL, MAKELPARAM(300, 0));
        }

        ApplyFilter(std::wstring());
        Layout(hwnd);
        SetFocus(g_search);
        return 0;
    }
    case WM_SIZE:
        Layout(hwnd);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wParam) == kIdSearch && HIWORD(wParam) == EN_CHANGE)
        {
            wchar_t buf[128] = {};
            GetWindowTextW(g_search, buf, 128);
            ApplyFilter(buf);
            return 0;
        }
        break;
    case kMsgInsert:
        InsertSymbol(static_cast<unsigned int>(wParam));
        return 0;
    case kMsgHover:
        g_hover = static_cast<int>(wParam);
        UpdateStatus();
        return 0;
    case kMsgFetchDone:
    {
        g_loading = false;
        if (wParam)
        {
            g_loadError.clear();
            LoadFromCache();
            wchar_t buf[128] = {};
            GetWindowTextW(g_search, buf, 128);
            ApplyFilter(buf);
        }
        else
        {
            g_loadError = L"符号表获取失败：首次使用需要联网访问 unicode.org";
            UpdateStatus();
        }
        if (g_grid)
            InvalidateRect(g_grid, nullptr, TRUE);
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_pad = nullptr;
        g_grid = nullptr;
        g_search = nullptr;
        g_status = nullptr;
        g_tip = nullptr;
        g_hover = -1;
        DropFonts();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void EnsureClasses()
{
    if (g_classReady)
        return;
    g_classReady = true;
    HINSTANCE inst = GetModuleHandleW(nullptr);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = GridProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kGridClass;
    RegisterClassExW(&wc);

    wc.lpfnWndProc = PadProc;
    wc.lpszClassName = kPadClass;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    RegisterClassExW(&wc);
}

} // namespace

bool IsSymbolPadOpen()
{
    return g_pad != nullptr;
}

// 程序启动时调一次：缓存有就不动，没有就后台拉官方总表
void SymbolPadWarmup()
{
    const std::wstring path = CachePath();
    if (path.empty())
        return;
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
        return;
    StartFetch(nullptr);
}

void CloseSymbolPad()
{
    if (g_pad)
        DestroyWindow(g_pad);
    g_pad = nullptr;
}

void ShowSymbolPad(HWND owner)
{
    EnsureClasses();
    if (g_pad)
    {
        SetForegroundWindow(g_pad);
        SetFocus(g_search);
        return;
    }

    MakeFonts();

    HFONT ui = UiFont();
    wchar_t sample[128] = {};
    swprintf_s(sample, L"共 %d 个符号，匹配 %d 个", 40000, 40000);
    int statusW = FitLabelWidth(ui, sample, 8);
    const int gridW = kGridW + GetSystemMetrics(SM_CXVSCROLL);
    int contentW = gridW;
    if (statusW > contentW)
        contentW = statusW;

    RECT ro = {0, 0, 0, 0};
    if (owner)
        GetWindowRect(owner, &ro);
    const int w = contentW + 20 + 16;
    const int h = 10 + 26 + 8 + kGridH + 6 + 20 + 12 + 39;
    int x = ro.left + ((ro.right - ro.left) - w) / 2;
    int y = ro.top + ((ro.bottom - ro.top) - h) / 2;
    const int sw = GetSystemMetrics(SM_CXSCREEN);
    const int sh = GetSystemMetrics(SM_CYSCREEN);
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    if (x + w > sw)
        x = sw - w;
    if (y + h > sh)
        y = sh - h;

    g_pad = CreateWindowExW(WS_EX_TOOLWINDOW, kPadClass, L"符号键盘 (Ctrl+U)",
                            WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x, y, w, h, owner,
                            nullptr, GetModuleHandleW(nullptr), nullptr);
}