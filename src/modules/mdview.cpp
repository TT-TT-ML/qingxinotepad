#include "mdview.h"

#include "core/globals.h"
#include "codeeditor.h"
#include "theme.h"
#include "resource.h"

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace
{
const int kPad = 18;

bool g_visible = false;
HWND g_hwnd = nullptr;

/* ---------------- 颜色 ---------------- */

COLORREF ColBg()      { return IsDarkMode() ? RGB(30, 30, 30) : RGB(255, 255, 255); }
COLORREF ColText()    { return IsDarkMode() ? RGB(212, 212, 212) : RGB(36, 41, 47); }
COLORREF ColMuted()   { return IsDarkMode() ? RGB(150, 150, 150) : RGB(87, 96, 106); }
COLORREF ColHead()    { return IsDarkMode() ? RGB(156, 220, 254) : RGB(9, 60, 120); }
COLORREF ColLink()    { return IsDarkMode() ? RGB(88, 166, 255) : RGB(9, 105, 218); }
COLORREF ColCodeFg()  { return IsDarkMode() ? RGB(206, 145, 120) : RGB(163, 21, 21); }
COLORREF ColCodeBg()  { return IsDarkMode() ? RGB(43, 43, 43) : RGB(246, 248, 250); }
COLORREF ColQuote()   { return IsDarkMode() ? RGB(160, 160, 160) : RGB(87, 96, 106); }
COLORREF ColQuoteBar(){ return IsDarkMode() ? RGB(90, 90, 90) : RGB(208, 215, 222); }
COLORREF ColRule()    { return IsDarkMode() ? RGB(70, 70, 70) : RGB(216, 222, 228); }
COLORREF ColTableBG() { return IsDarkMode() ? RGB(38, 38, 38) : RGB(246, 248, 250); }

/* ---------------- 字体 ---------------- */

enum
{
    SBold = 1,
    SItalic = 2,
    SMono = 4
};

std::map<int, HFONT> g_fonts;

int DpiScale(HWND hwnd, int px)
{
    static int dpi = 0;
    if (dpi == 0)
    {
        HDC dc = hwnd ? GetDC(hwnd) : GetDC(nullptr);
        dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(hwnd, dc);
        if (dpi <= 0)
            dpi = 96;
    }
    return MulDiv(px, dpi, 96);
}

HFONT GetFont(HWND hwnd, int px, int style)
{
    px = DpiScale(hwnd, px);
    const int key = px * 8 + style;
    auto it = g_fonts.find(key);
    if (it != g_fonts.end())
        return it->second;

    const bool mono = (style & SMono) != 0;
    LOGFONTW lf = {};
    lf.lfHeight = -px;
    lf.lfWeight = (style & SBold) ? FW_BOLD : FW_NORMAL;
    lf.lfItalic = (style & SItalic) ? TRUE : FALSE;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = mono ? (DEFAULT_PITCH | FF_MODERN) : (DEFAULT_PITCH | FF_DONTCARE);
    const wchar_t *face = mono ? L"Consolas" : L"Microsoft YaHei UI";
    wcsncpy_s(lf.lfFaceName, face, _TRUNCATE);

    HFONT f = CreateFontIndirectW(&lf);
    if (!f)
        f = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    g_fonts[key] = f;
    return f;
}

void DestroyFonts()
{
    for (auto &kv : g_fonts)
        if (kv.second)
            DeleteObject(kv.second);
    g_fonts.clear();
}

/* ---------------- 数据模型 ---------------- */

struct MdSeg
{
    std::wstring text;
    int px = 16;
    int style = 0;
    COLORREF color = 0;
    std::wstring url;
};

struct MdLine
{
    std::vector<MdSeg> segs;
    int indent = 0;        // 像素缩进
    int spaceBefore = 0;   // 段前空白
    bool code = false;     // 代码块行（整行底色）
    bool quote = false;
    int quoteLevel = 0;
    bool rule = false;     // 分隔线
    bool tableHead = false;
};

struct RowSeg
{
    std::wstring text;
    int x = 0;
    int w = 0;
    int px = 16;
    int style = 0;
    COLORREF color = 0;
    std::wstring url;
};

struct MdRow
{
    int y = 0;
    int h = 0;
    int x = 0;
    bool code = false;
    bool quote = false;
    int quoteLevel = 0;
    bool rule = false;
    bool tableHead = false;
    std::vector<RowSeg> segs;
};

struct MdDoc
{
    std::vector<MdRow> rows;
    int height = 0;
};

struct MdState
{
    int yOff = 0;
    int contentH = 0;
    int buildW = 0;
    std::wstring lastText;
    bool dirty = true;
    MdDoc doc;
};

MdState *State(HWND hwnd)
{
    return reinterpret_cast<MdState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

/* ---------------- 行内解析 ---------------- */

bool StartsWith(const std::wstring &s, const wchar_t *p)
{
    const size_t n = wcslen(p);
    return s.size() >= n && s.compare(0, n, p) == 0;
}

void PushText(std::vector<MdSeg> &out, const std::wstring &text, int px, int style, COLORREF color,
              const std::wstring &url)
{
    if (text.empty())
        return;
    if (!out.empty() && out.back().url == url && out.back().px == px && out.back().style == style &&
        out.back().color == color)
        out.back().text += text;
    else
    {
        MdSeg s;
        s.text = text;
        s.px = px;
        s.style = style;
        s.color = color;
        s.url = url;
        out.push_back(s);
    }
}

void ParseInline(const std::wstring &raw, int px, int style, std::vector<MdSeg> &out)
{
    size_t i = 0;
    const size_t n = raw.size();
    while (i < n)
    {
        const wchar_t c = raw[i];
        if (c == L'\\' && i + 1 < n)
        {
            PushText(out, std::wstring(1, raw[i + 1]), px, style, ColText(), L"");
            i += 2;
            continue;
        }
        if (c == L'`')
        {
            const size_t e = raw.find(L'`', i + 1);
            if (e != std::wstring::npos)
            {
                PushText(out, raw.substr(i + 1, e - i - 1), px, style | SMono, ColCodeFg(), L"");
                i = e + 1;
                continue;
            }
        }
        if (c == L'!' && i + 1 < n && raw[i + 1] == L'[')
        {
            const size_t e = raw.find(L']', i + 2);
            if (e != std::wstring::npos && e + 1 < n && raw[e + 1] == L'(')
            {
                const size_t ce = raw.find(L')', e + 2);
                if (ce != std::wstring::npos)
                {
                    const std::wstring alt = raw.substr(i + 2, e - i - 2);
                    PushText(out, L"[图片" + (alt.empty() ? std::wstring() : L"：" + alt) + L"]", px,
                             style | SItalic, ColMuted(), L"");
                    i = ce + 1;
                    continue;
                }
            }
        }
        if (c == L'[')
        {
            const size_t e = raw.find(L']', i + 1);
            if (e != std::wstring::npos && e + 1 < n && raw[e + 1] == L'(')
            {
                const size_t ce = raw.find(L')', e + 2);
                if (ce != std::wstring::npos)
                {
                    const std::wstring label = raw.substr(i + 1, e - i - 1);
                    const std::wstring url = raw.substr(e + 2, ce - e - 2);
                    PushText(out, label, px, style, ColLink(), url);
                    i = ce + 1;
                    continue;
                }
            }
        }
        if ((c == L'*' && i + 1 < n && raw[i + 1] == L'*') ||
            (c == L'_' && i + 1 < n && raw[i + 1] == L'_'))
        {
            const wchar_t mark = c;
            const size_t e = raw.find(std::wstring(2, mark), i + 2);
            if (e != std::wstring::npos)
            {
                std::vector<MdSeg> inner;
                ParseInline(raw.substr(i + 2, e - i - 2), px, style | SBold, inner);
                for (MdSeg &s : inner)
                {
                    s.style |= SBold;
                    if (s.color == ColText())
                        s.color = ColText();
                    out.push_back(s);
                }
                i = e + 2;
                continue;
            }
        }
        if (c == L'~' && i + 1 < n && raw[i + 1] == L'~')
        {
            const size_t e = raw.find(L"~~", i + 2);
            if (e != std::wstring::npos)
            {
                PushText(out, raw.substr(i + 2, e - i - 2), px, style, ColMuted(), L"");
                i = e + 2;
                continue;
            }
        }
        if (c == L'*' || c == L'_')
        {
            const size_t e = raw.find(c, i + 1);
            if (e != std::wstring::npos && e > i + 1)
            {
                PushText(out, raw.substr(i + 1, e - i - 1), px, style | SItalic, ColText(), L"");
                i = e + 1;
                continue;
            }
        }
        // 普通字符，攒到下一个特殊符号
        size_t e = i + 1;
        while (e < n)
        {
            const wchar_t d = raw[e];
            if (d == L'`' || d == L'*' || d == L'_' || d == L'~' || d == L'[' || d == L'\\')
                break;
            if (d == L'!' && e + 1 < n && raw[e + 1] == L'[')
                break;
            ++e;
        }
        PushText(out, raw.substr(i, e - i), px, style, ColText(), L"");
        i = e;
    }
}

/* ---------------- 文档解析 ---------------- */

bool IsRuleLine(const std::wstring &t)
{
    int cnt = 0;
    for (wchar_t c : t)
    {
        if (c == L' ' || c == L'\t')
            continue;
        if (c == L'-' || c == L'*' || c == L'_')
            ++cnt;
        else
            return false;
    }
    return cnt >= 3;
}

bool IsTableSeparator(const std::wstring &t)
{
    if (t.find(L'|') == std::wstring::npos)
        return false;
    for (wchar_t c : t)
    {
        if (c != L'|' && c != L'-' && c != L':' && c != L' ' && c != L'\t')
            return false;
    }
    return t.find(L'-') != std::wstring::npos;
}

std::vector<std::wstring> SplitCells(const std::wstring &t)
{
    std::vector<std::wstring> cells;
    std::wstring cur;
    for (size_t i = 0; i < t.size(); ++i)
    {
        if (t[i] == L'|')
        {
            cells.push_back(cur);
            cur.clear();
        }
        else
            cur += t[i];
    }
    cells.push_back(cur);
    // 去掉首尾的空单元（表格行的外框竖线）
    if (!cells.empty() && cells.front().find_first_not_of(L" \t") == std::wstring::npos)
        cells.erase(cells.begin());
    if (!cells.empty() && cells.back().find_first_not_of(L" \t") == std::wstring::npos)
        cells.pop_back();
    for (std::wstring &s : cells)
    {
        const size_t a = s.find_first_not_of(L" \t");
        const size_t b = s.find_last_not_of(L" \t");
        s = (a == std::wstring::npos) ? std::wstring() : s.substr(a, b - a + 1);
    }
    return cells;
}

std::vector<std::wstring> SplitLines(const std::wstring &text)
{
    std::vector<std::wstring> out;
    std::wstring cur;
    for (wchar_t c : text)
    {
        if (c == L'\n')
        {
            out.push_back(cur);
            cur.clear();
        }
        else if (c != L'\r')
            cur += c;
    }
    out.push_back(cur);
    return out;
}

void AddLine(std::vector<MdLine> &lines, const MdLine &l)
{
    lines.push_back(l);
}

int HeadingPx(int level)
{
    switch (level)
    {
    case 1: return 32;
    case 2: return 27;
    case 3: return 23;
    case 4: return 20;
    case 5: return 18;
    default: return 17;
    }
}

std::vector<MdLine> ParseDoc(const std::wstring &text)
{
    std::vector<MdLine> lines;
    const std::vector<std::wstring> raw = SplitLines(text);
    bool inCode = false;
    size_t i = 0;

    while (i < raw.size())
    {
        const std::wstring &src = raw[i];
        const size_t first = src.find_first_not_of(L" \t");

        if (StartsWith(src, L"```") || StartsWith(src, L"~~~"))
        {
            inCode = !inCode;
            ++i;
            continue;
        }

        if (inCode)
        {
            MdLine l;
            l.code = true;
            PushText(l.segs, src, 14, SMono, IsDarkMode() ? RGB(212, 212, 212) : RGB(36, 41, 47), L"");
            AddLine(lines, l);
            ++i;
            continue;
        }

        if (first == std::wstring::npos)
        {
            MdLine l;
            l.spaceBefore = 8;
            AddLine(lines, l);
            ++i;
            continue;
        }

        // 标题
        if (src[first] == L'#')
        {
            int level = 0;
            size_t p = first;
            while (p < src.size() && src[p] == L'#' && level < 6)
            {
                ++level;
                ++p;
            }
            if (p < src.size() && (src[p] == L' ' || src[p] == L'\t'))
            {
                while (p < src.size() && (src[p] == L' ' || src[p] == L'\t'))
                    ++p;
                MdLine l;
                l.spaceBefore = level <= 2 ? 14 : 10;
                ParseInline(src.substr(p), HeadingPx(level), SBold, l.segs);
                for (MdSeg &s : l.segs)
                    if (s.color == ColText())
                        s.color = ColHead();
                AddLine(lines, l);
                ++i;
                continue;
            }
        }

        // 分隔线
        if (IsRuleLine(src.substr(first)))
        {
            MdLine l;
            l.rule = true;
            l.spaceBefore = 8;
            AddLine(lines, l);
            ++i;
            continue;
        }

        // 表格
        if (src.find(L'|') != std::wstring::npos && i + 1 < raw.size() &&
            IsTableSeparator(raw[i + 1]))
        {
            size_t r = i;
            bool head = true;
            while (r < raw.size() && raw[r].find(L'|') != std::wstring::npos)
            {
                if (IsTableSeparator(raw[r]))
                {
                    head = false;
                    ++r;
                    continue;
                }
                MdLine l;
                l.indent = 0;
                l.spaceBefore = head ? 8 : 2;
                l.tableHead = head;
                const std::vector<std::wstring> cells = SplitCells(raw[r]);
                for (size_t c = 0; c < cells.size(); ++c)
                {
                    if (c)
                        PushText(l.segs, L"  │  ", 15, 0, ColRule(), L"");
                    ParseInline(cells[c], 15, head ? SBold : 0, l.segs);
                }
                AddLine(lines, l);
                ++r;
            }
            i = r;
            continue;
        }

        // 引用
        size_t q = first;
        int qLevel = 0;
        while (q < src.size() && src[q] == L'>')
        {
            ++qLevel;
            ++q;
            if (q < src.size() && src[q] == L' ')
                ++q;
        }
        if (qLevel > 0)
        {
            MdLine l;
            l.quote = true;
            l.quoteLevel = qLevel;
            l.indent = 10 + (qLevel - 1) * 12;
            ParseInline(src.substr(q), 16, 0, l.segs);
            for (MdSeg &s : l.segs)
                if (s.color == ColText())
                    s.color = ColQuote();
            AddLine(lines, l);
            ++i;
            continue;
        }

        // 列表
        {
            int indentSpaces = 0;
            size_t p = first;
            while (p + 1 < src.size() && src[p] == L' ' && indentSpaces < 24)
            {
                ++indentSpaces;
                ++p;
            }
            int markerLen = 0;
            std::wstring marker;
            if (p + 1 < src.size() &&
                (src[p] == L'-' || src[p] == L'*' || src[p] == L'+') && src[p + 1] == L' ')
            {
                marker = L"•";
                markerLen = 2;
            }
            else
            {
                size_t d = p;
                while (d < src.size() && src[d] >= L'0' && src[d] <= L'9')
                    ++d;
                if (d > p && d < src.size() && (src[d] == L'.' || src[d] == L')') &&
                    d + 1 < src.size() && src[d + 1] == L' ')
                {
                    marker = src.substr(p, d - p) + L".";
                    markerLen = static_cast<int>(d - p) + 2;
                }
            }
            if (!marker.empty())
            {
                MdLine l;
                l.indent = 6 + indentSpaces * 12;
                l.spaceBefore = 2;
                PushText(l.segs, marker + L"  ", 16, 0, ColMuted(), L"");
                size_t bodyStart = p + static_cast<size_t>(markerLen);
                if (bodyStart > src.size())
                    bodyStart = src.size();
                ParseInline(src.substr(bodyStart), 16, 0, l.segs);
                AddLine(lines, l);
                ++i;
                continue;
            }
        }

        // 普通段落
        MdLine l;
        l.spaceBefore = 4;
        ParseInline(src.substr(first), 16, 0, l.segs);
        AddLine(lines, l);
        ++i;
    }
    return lines;
}

/* ---------------- 排版 ---------------- */

int MeasureRun(HDC dc, HFONT font, const std::wstring &s)
{
    if (s.empty())
        return 0;
    HGDIOBJ old = SelectObject(dc, font);
    SIZE sz = {};
    GetTextExtentPoint32W(dc, s.c_str(), static_cast<int>(s.size()), &sz);
    SelectObject(dc, old);
    return sz.cx;
}

MdDoc BuildDoc(HWND hwnd, const std::wstring &text, int width)
{
    MdDoc doc;
    const int pad = DpiScale(hwnd, kPad);
    const int contentW = (std::max)(120, width - pad * 2);
    const std::vector<MdLine> lines = ParseDoc(text);

    HDC dc = GetDC(hwnd);
    int y = pad;
    MdRow row;
    bool open = false;

    auto flush = [&]()
    {
        if (!open)
            return;
        if (row.h <= 0)
            row.h = DpiScale(hwnd, 20);
        doc.rows.push_back(row);
        y += row.h + DpiScale(hwnd, 2);
        open = false;
        row = MdRow();
    };

    auto begin = [&](bool code, bool quote, int qLevel, bool rule, bool head)
    {
        flush();
        row = MdRow();
        row.y = y;
        row.code = code;
        row.quote = quote;
        row.quoteLevel = qLevel;
        row.rule = rule;
        row.tableHead = head;
        open = true;
    };

    auto grow = [&](int px)
    {
        const int h = DpiScale(hwnd, px + 8);
        if (h > row.h)
            row.h = h;
    };

    for (const MdLine &line : lines)
    {
        y += DpiScale(hwnd, line.spaceBefore);

        if (line.rule)
        {
            begin(false, false, 0, true, false);
            row.h = DpiScale(hwnd, 8);
            flush();
            continue;
        }
        if (line.segs.empty())
        {
            begin(line.code, line.quote, line.quoteLevel, false, false);
            row.h = DpiScale(hwnd, line.code ? 20 : 10);
            flush();
            continue;
        }

        begin(line.code, line.quote, line.quoteLevel, false, line.tableHead);
        const int indent = pad + DpiScale(hwnd, line.indent);
        int x = indent;

        for (const MdSeg &seg : line.segs)
        {
            HFONT font = GetFont(hwnd, seg.px, seg.style);
            grow(seg.px);

            std::wstring rest = seg.text;
            while (!rest.empty())
            {
                if (pad + contentW - x <= 6)
                {
                    begin(line.code, line.quote, line.quoteLevel, false, line.tableHead);
                    x = indent;
                    grow(seg.px);
                }

                HGDIOBJ old = SelectObject(dc, font);
                int fit = static_cast<int>(rest.size());
                SIZE sz = {};
                GetTextExtentPoint32W(dc, rest.c_str(), fit, &sz);
                while (fit > 1 && sz.cx > (pad + contentW - x))
                {
                    fit = fit * 3 / 4;
                    GetTextExtentPoint32W(dc, rest.c_str(), fit, &sz);
                }
                SelectObject(dc, old);

                RowSeg rs;
                rs.text = rest.substr(0, static_cast<size_t>(fit));
                rs.x = x;
                rs.w = sz.cx;
                rs.px = seg.px;
                rs.style = seg.style;
                rs.color = seg.color;
                rs.url = seg.url;
                row.segs.push_back(rs);

                x += sz.cx;
                rest.erase(0, static_cast<size_t>(fit));

                if (!rest.empty())
                {
                    begin(line.code, line.quote, line.quoteLevel, false, line.tableHead);
                    x = indent;
                    grow(seg.px);
                }
            }
        }
        flush();
    }

    doc.height = y + pad;
    ReleaseDC(hwnd, dc);
    return doc;
}

/* ---------------- 绘制 ---------------- */

void SetScrollMetrics(HWND hwnd, MdState *st, int clientH)
{
    SCROLLINFO si = {};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = (std::max)(0, st->contentH - 1);
    si.nPage = static_cast<UINT>((std::max)(1, clientH));
    si.nPos = st->yOff;
    SetScrollInfo(hwnd, SB_VERT, &si, TRUE);
}

void Rebuild(HWND hwnd, MdState *st)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int w = rc.right - rc.left;
    if (w <= 0)
        return;

    std::wstring text;
    if (g_hwndEditor)
        text = CE_GetText(g_hwndEditor);

    if (text.size() > 4u * 1024u * 1024u)
        text = L"> 文件太大（超过 4 MB），Markdown 预览已跳过。";
    if (text.empty())
        text = L"*（没有内容可预览）*";

    st->doc = BuildDoc(hwnd, text, w);
    st->contentH = st->doc.height;
    st->buildW = w;
    st->lastText = text;
    st->dirty = false;

    RECT cr;
    GetClientRect(hwnd, &cr);
    const int clientH = cr.bottom - cr.top;
    const int maxOff = (std::max)(0, st->contentH - clientH);
    if (st->yOff > maxOff)
        st->yOff = maxOff;
    if (st->yOff < 0)
        st->yOff = 0;
    SetScrollMetrics(hwnd, st, clientH);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void ScrollTo(HWND hwnd, MdState *st, int pos)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int clientH = rc.bottom - rc.top;
    const int maxOff = (std::max)(0, st->contentH - clientH);
    pos = (std::max)(0, (std::min)(pos, maxOff));
    if (pos == st->yOff)
        return;
    st->yOff = pos;
    SetScrollMetrics(hwnd, st, clientH);
    InvalidateRect(hwnd, nullptr, FALSE);
}

bool HitLink(MdState *st, int mx, int my, std::wstring *url)
{
    const int yPage = my + st->yOff;
    for (const MdRow &row : st->doc.rows)
    {
        if (yPage < row.y || yPage >= row.y + row.h)
            continue;
        for (const RowSeg &seg : row.segs)
        {
            if (seg.url.empty())
                continue;
            if (mx >= seg.x && mx < seg.x + seg.w)
            {
                *url = seg.url;
                return true;
            }
        }
    }
    return false;
}

void Paint(HWND hwnd, MdState *st)
{
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    HBRUSH bg = CreateSolidBrush(ColBg());
    FillRect(mem, &rc, bg);
    DeleteObject(bg);
    SetBkMode(mem, TRANSPARENT);

    const int top = st->yOff;
    const int bottom = st->yOff + rc.bottom;

    for (const MdRow &row : st->doc.rows)
    {
        if (row.y + row.h < top)
            continue;
        if (row.y > bottom)
            break;
        const int y = row.y - top;

        if (row.rule)
        {
            HBRUSH rb = CreateSolidBrush(ColRule());
            RECT rr = {DpiScale(hwnd, kPad), y + DpiScale(hwnd, 3), rc.right - DpiScale(hwnd, kPad),
                       y + DpiScale(hwnd, 4)};
            FillRect(mem, &rr, rb);
            DeleteObject(rb);
            continue;
        }

        if (row.code)
        {
            HBRUSH cb = CreateSolidBrush(ColCodeBg());
            RECT cr = {DpiScale(hwnd, kPad - 8), y, rc.right - DpiScale(hwnd, kPad - 8), y + row.h};
            FillRect(mem, &cr, cb);
            DeleteObject(cb);
        }
        if (row.tableHead)
        {
            HBRUSH tb = CreateSolidBrush(ColTableBG());
            RECT tr = {DpiScale(hwnd, kPad - 6), y, rc.right - DpiScale(hwnd, kPad - 6), y + row.h};
            FillRect(mem, &tr, tb);
            DeleteObject(tb);
        }
        if (row.quote)
        {
            HBRUSH qb = CreateSolidBrush(ColQuoteBar());
            const int bx = DpiScale(hwnd, kPad) + DpiScale(hwnd, (row.quoteLevel - 1) * 12);
            RECT qr = {bx, y, bx + DpiScale(hwnd, 3), y + row.h};
            FillRect(mem, &qr, qb);
            DeleteObject(qb);
        }

        for (const RowSeg &seg : row.segs)
        {
            HFONT font = GetFont(hwnd, seg.px, seg.style);
            HGDIOBJ old = SelectObject(mem, font);
            SetTextColor(mem, seg.color);
            TextOutW(mem, seg.x, y + DpiScale(hwnd, 2), seg.text.c_str(),
                     static_cast<int>(seg.text.size()));
            if (!seg.url.empty())
            {
                HPEN pen = CreatePen(PS_SOLID, 1, seg.color);
                HGDIOBJ oldPen = SelectObject(mem, pen);
                MoveToEx(mem, seg.x, y + row.h - DpiScale(hwnd, 3), nullptr);
                LineTo(mem, seg.x + seg.w, y + row.h - DpiScale(hwnd, 3));
                SelectObject(mem, oldPen);
                DeleteObject(pen);
            }
            SelectObject(mem, old);
        }
    }

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

/* ---------------- 窗口过程 ---------------- */

LRESULT CALLBACK MdProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MdState *st = State(hwnd);

    switch (msg)
    {
    case WM_CREATE:
    {
        MdState *s = new MdState();
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
        SetTimer(hwnd, 1, 350, nullptr);
        return 0;
    }
    case WM_SIZE:
        if (st)
        {
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (rc.right > 0 && rc.right != st->buildW)
                st->dirty = true;
            if (st->dirty)
                Rebuild(hwnd, st);
            else
                SetScrollMetrics(hwnd, st, rc.bottom);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_TIMER:
        if (wp == 1 && st)
        {
            KillTimer(hwnd, 1);
            if (st->dirty)
                Rebuild(hwnd, st);
        }
        return 0;
    case WM_PAINT:
        if (st)
        {
            RECT wr;
            GetClientRect(hwnd, &wr);
            if (wr.right > 0 && wr.right != st->buildW)
                st->dirty = true;
            if (st->dirty)
                Rebuild(hwnd, st);
            Paint(hwnd, st);
        }
        else
        {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_VSCROLL:
        if (st)
        {
            SCROLLINFO si = {};
            si.cbSize = sizeof(si);
            si.fMask = SIF_ALL;
            GetScrollInfo(hwnd, SB_VERT, &si);
            int pos = st->yOff;
            switch (LOWORD(wp))
            {
            case SB_LINEUP: pos -= DpiScale(hwnd, 24); break;
            case SB_LINEDOWN: pos += DpiScale(hwnd, 24); break;
            case SB_PAGEUP: pos -= static_cast<int>(si.nPage); break;
            case SB_PAGEDOWN: pos += static_cast<int>(si.nPage); break;
            case SB_THUMBTRACK:
            case SB_THUMBPOSITION: pos = si.nTrackPos; break;
            case SB_TOP: pos = 0; break;
            case SB_BOTTOM: pos = si.nMax; break;
            default: break;
            }
            ScrollTo(hwnd, st, pos);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (st)
        {
            const int delta = GET_WHEEL_DELTA_WPARAM(wp);
            ScrollTo(hwnd, st, st->yOff - delta * DpiScale(hwnd, 24) / WHEEL_DELTA);
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (st)
        {
            POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            std::wstring url;
            if (HitLink(st, pt.x, pt.y, &url) && !url.empty())
            {
                if (url.find(L"http://") == 0 || url.find(L"https://") == 0 ||
                    url.find(L"mailto:") == 0)
                    ShellExecuteW(hwnd, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && st)
        {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            std::wstring url;
            if (HitLink(st, pt.x, pt.y, &url))
            {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
        }
        break;
    case WM_CONTEXTMENU:
        // 右键复制全文预览：方便把排好的内容带去别处
        if (st)
        {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, 1, L"刷新预览");
            AppendMenuW(menu, MF_STRING, 2, L"关闭预览");
            POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            if (pt.x == -1 && pt.y == -1)
            {
                RECT rc;
                GetClientRect(hwnd, &rc);
                pt.x = rc.right / 2;
                pt.y = rc.bottom / 2;
                ClientToScreen(hwnd, &pt);
            }
            const UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd,
                                            nullptr);
            DestroyMenu(menu);
            if (cmd == 1)
                MdPreviewRefreshNow();
            else if (cmd == 2)
                MdPreviewToggle(g_hwndMain);
        }
        return 0;
    case WM_DESTROY:
        if (st)
        {
            delete st;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void EnsureClass()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = MdProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"QingxiMdPreview";
    RegisterClassExW(&wc);
}

void CreatePreview(HWND main)
{
    EnsureClass();
    g_hwnd = CreateWindowExW(0, L"QingxiMdPreview", L"",
                             WS_CHILD | WS_VSCROLL, 0, 0, 0, 0, main,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_MDPREVIEW)),
                             GetModuleHandleW(nullptr), nullptr);
}

void CheckMenu(HWND main, bool on)
{
    HMENU root = GetMenu(main);
    if (!root)
        return;
    CheckMenuItem(root, IDM_VIEW_MDPREVIEW, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
}

} // namespace

/* ---------------- 对外接口 ---------------- */

bool MdPreviewVisible()
{
    return g_visible && g_hwnd != nullptr;
}

HWND MdPreviewHwnd()
{
    return g_hwnd;
}

void MdPreviewToggle(HWND mainWnd)
{
    if (!mainWnd)
        mainWnd = g_hwndMain;
    g_visible = !g_visible;
    if (g_visible)
    {
        if (!g_hwnd)
            CreatePreview(mainWnd);
        ShowWindow(g_hwnd, SW_SHOW);
        MdState *st = State(g_hwnd);
        if (st)
            st->dirty = true;
    }
    else if (g_hwnd)
        ShowWindow(g_hwnd, SW_HIDE);

    CheckMenu(mainWnd, g_visible);
    if (g_hwnd)
        InvalidateRect(g_hwnd, nullptr, FALSE);
}

void MdPreviewLayout(int x, int y, int w, int h)
{
    if (!g_hwnd)
        return;
    MoveWindow(g_hwnd, x, y, (std::max)(0, w), (std::max)(0, h), TRUE);
}

void MdPreviewNotifyChange()
{
    if (!g_visible || !g_hwnd)
        return;
    MdState *st = State(g_hwnd);
    if (!st)
        return;
    st->dirty = true;
    SetTimer(g_hwnd, 1, 350, nullptr);
}

void MdPreviewRefreshNow()
{
    if (!g_visible || !g_hwnd)
        return;
    MdState *st = State(g_hwnd);
    if (!st)
        return;
    Rebuild(g_hwnd, st);
}

void MdPreviewThemeChanged()
{
    DestroyFonts();
    if (!g_visible || !g_hwnd)
        return;
    MdState *st = State(g_hwnd);
    if (!st)
        return;
    st->dirty = true;
    InvalidateRect(g_hwnd, nullptr, FALSE);
}
