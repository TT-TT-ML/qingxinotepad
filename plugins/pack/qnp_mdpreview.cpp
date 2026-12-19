#include "qnp_api.h"

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{
const int kPad = 18;

bool g_visible = false;
HWND g_hwnd = nullptr;

inline int QnpDark() { return (qnp.Dark && qnp.Dark()) ? 1 : 0; }
inline HWND QnpMain() { return qnp.Main ? qnp.Main() : nullptr; }

void MdPreviewToggle(HWND);
void MdPreviewRefreshNow();
void MdPreviewNotifyChange();

/* ---------------- 颜色 ---------------- */

COLORREF ColBg()      { return QnpDark() ? RGB(30, 30, 30) : RGB(255, 255, 255); }
COLORREF ColText()    { return QnpDark() ? RGB(212, 212, 212) : RGB(36, 41, 47); }
COLORREF ColMuted()   { return QnpDark() ? RGB(150, 150, 150) : RGB(87, 96, 106); }
COLORREF ColHead()    { return QnpDark() ? RGB(156, 220, 254) : RGB(9, 60, 120); }
COLORREF ColLink()    { return QnpDark() ? RGB(88, 166, 255) : RGB(9, 105, 218); }
COLORREF ColCodeFg()  { return QnpDark() ? RGB(206, 145, 120) : RGB(163, 21, 21); }
COLORREF ColCodeBg()  { return QnpDark() ? RGB(43, 43, 43) : RGB(246, 248, 250); }
COLORREF ColQuote()   { return QnpDark() ? RGB(160, 160, 160) : RGB(87, 96, 106); }
COLORREF ColQuoteBar(){ return QnpDark() ? RGB(90, 90, 90) : RGB(208, 215, 222); }
COLORREF ColRule()    { return QnpDark() ? RGB(70, 70, 70) : RGB(216, 222, 228); }
COLORREF ColTableBG() { return QnpDark() ? RGB(38, 38, 38) : RGB(246, 248, 250); }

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

struct MathNode;

struct MdSeg
{
    std::wstring text;
    int px = 16;
    int style = 0;
    COLORREF color = 0;
    std::wstring url;
    std::wstring math;   // 非空表示这是一段 $...$ 公式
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
    std::wstring mathBlock; // 非空表示 $$...$$ 独占一段
    int mathPx = 18;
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
    std::shared_ptr<MathNode> mnode;
    int mpx = 0;
    int md = 0;   // 公式在基线以下的高度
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

/* ---------------- 数学公式（轻量 LaTeX 子集） ---------------- */

struct MathNode
{
    int kind = 0;   // 0=符号 1=横排 2=分式 3=上下标 4=根号
    std::wstring text;
    int style = 0;
    int pad = 0;    // 符号左右额外间距
    std::vector<std::shared_ptr<MathNode>> kids;
};

using MathPtr = std::shared_ptr<MathNode>;

struct MathBox
{
    int w = 0;
    int a = 0;  // 基线上方高度
    int d = 0;  // 基线下方高度
};

MathPtr MakeSym(const std::wstring &t, int style, int pad)
{
    MathPtr n = std::make_shared<MathNode>();
    n->kind = 0;
    n->text = t;
    n->style = style;
    n->pad = pad;
    return n;
}

MathPtr MakeKind(int kind)
{
    MathPtr n = std::make_shared<MathNode>();
    n->kind = kind;
    return n;
}

const wchar_t *MathCommand(const std::wstring &cmd)
{
    struct Ent
    {
        const wchar_t *name;
        const wchar_t *sym;
    };
    static const Ent kMap[] = {
        {L"alpha", L"α"}, {L"beta", L"β"}, {L"gamma", L"γ"}, {L"delta", L"δ"},
        {L"epsilon", L"ε"}, {L"varepsilon", L"ε"}, {L"zeta", L"ζ"}, {L"eta", L"η"},
        {L"theta", L"θ"}, {L"iota", L"ι"}, {L"kappa", L"κ"}, {L"lambda", L"λ"},
        {L"mu", L"μ"}, {L"nu", L"ν"}, {L"xi", L"ξ"}, {L"pi", L"π"}, {L"rho", L"ρ"},
        {L"sigma", L"σ"}, {L"tau", L"τ"}, {L"upsilon", L"υ"}, {L"phi", L"φ"},
        {L"varphi", L"φ"}, {L"chi", L"χ"}, {L"psi", L"ψ"}, {L"omega", L"ω"},
        {L"Gamma", L"Γ"}, {L"Delta", L"Δ"}, {L"Theta", L"Θ"}, {L"Lambda", L"Λ"},
        {L"Xi", L"Ξ"}, {L"Pi", L"Π"}, {L"Sigma", L"Σ"}, {L"Phi", L"Φ"},
        {L"Psi", L"Ψ"}, {L"Omega", L"Ω"},
        {L"infty", L"∞"}, {L"times", L"×"}, {L"cdot", L"·"}, {L"div", L"÷"},
        {L"pm", L"±"}, {L"mp", L"∓"}, {L"le", L"≤"}, {L"leq", L"≤"},
        {L"ge", L"≥"}, {L"geq", L"≥"}, {L"ne", L"≠"}, {L"neq", L"≠"},
        {L"approx", L"≈"}, {L"equiv", L"≡"}, {L"propto", L"∝"},
        {L"to", L"→"}, {L"rightarrow", L"→"}, {L"leftarrow", L"←"},
        {L"Rightarrow", L"⇒"}, {L"Leftarrow", L"⇐"}, {L"leftrightarrow", L"↔"},
        {L"sum", L"∑"}, {L"prod", L"∏"}, {L"int", L"∫"}, {L"oint", L"∮"},
        {L"partial", L"∂"}, {L"nabla", L"∇"}, {L"forall", L"∀"}, {L"exists", L"∃"},
        {L"in", L"∈"}, {L"notin", L"∉"}, {L"subset", L"⊂"}, {L"supset", L"⊃"},
        {L"cup", L"∪"}, {L"cap", L"∩"}, {L"emptyset", L"∅"}, {L"angle", L"∠"},
        {L"degree", L"°"}, {L"prime", L"′"}, {L"ldots", L"…"}, {L"cdots", L"⋯"},
        {L"mid", L"|"}, {L"vert", L"|"}, {L"Vert", L"‖"}, {L"perp", L"⊥"},
        {L"parallel", L"∥"}, {L"sim", L"∼"}, {L"cong", L"≅"},
        {L"sin", L"sin"}, {L"cos", L"cos"}, {L"tan", L"tan"}, {L"cot", L"cot"},
        {L"log", L"log"}, {L"ln", L"ln"}, {L"exp", L"exp"}, {L"lim", L"lim"},
        {L"max", L"max"}, {L"min", L"min"}, {L"det", L"det"},
    };
    for (const Ent &e : kMap)
        if (cmd == e.name)
            return e.sym;
    return nullptr;
}

MathPtr MathParseSeq(const std::wstring &s, size_t &i, bool stopBrace);

void MathSkipSpaces(const std::wstring &s, size_t &i)
{
    while (i < s.size() && (s[i] == L' ' || s[i] == L'\t' || s[i] == L'\n' || s[i] == L'\r'))
        ++i;
}

MathPtr MathParseAtom(const std::wstring &s, size_t &i)
{
    MathSkipSpaces(s, i);
    if (i >= s.size())
        return MakeSym(L"", 0, 0);
    const wchar_t c = s[i];

    if (c == L'{')
    {
        ++i;
        MathPtr row = MathParseSeq(s, i, true);
        if (i < s.size() && s[i] == L'}')
            ++i;
        return row;
    }
    if (c == L'\\')
    {
        ++i;
        std::wstring cmd;
        while (i < s.size() && ((s[i] >= L'a' && s[i] <= L'z') || (s[i] >= L'A' && s[i] <= L'Z')))
        {
            cmd += s[i];
            ++i;
        }
        if (cmd.empty())
        {
            // 转义的单个字符，如 \{ \}
            if (i < s.size())
            {
                const wchar_t ch = s[i];
                ++i;
                return MakeSym(std::wstring(1, ch), 0, 0);
            }
            return MakeSym(L"", 0, 0);
        }
        if (cmd == L"frac")
        {
            MathPtr a = MathParseAtom(s, i);
            MathPtr b = MathParseAtom(s, i);
            MathPtr n = MakeKind(2);
            n->kids.push_back(a ? a : MakeSym(L"", 0, 0));
            n->kids.push_back(b ? b : MakeSym(L"", 0, 0));
            return n;
        }
        if (cmd == L"sqrt")
        {
            if (i < s.size() && s[i] == L'[')
            {
                const size_t e = s.find(L']', i + 1);
                i = (e == std::wstring::npos) ? s.size() : e + 1;
            }
            MathPtr a = MathParseAtom(s, i);
            MathPtr n = MakeKind(4);
            n->kids.push_back(a ? a : MakeSym(L"", 0, 0));
            return n;
        }
        if (cmd == L"text" || cmd == L"mathrm" || cmd == L"mathbf" || cmd == L"mathit")
        {
            MathSkipSpaces(s, i);
            std::wstring body;
            if (i < s.size() && s[i] == L'{')
            {
                int depth = 0;
                ++i;
                while (i < s.size())
                {
                    if (s[i] == L'{')
                        ++depth;
                    else if (s[i] == L'}')
                    {
                        if (depth == 0)
                        {
                            ++i;
                            break;
                        }
                        --depth;
                    }
                    body += s[i];
                    ++i;
                }
            }
            int st = 0;
            if (cmd == L"mathbf")
                st = SBold;
            else if (cmd == L"mathit")
                st = SItalic;
            return MakeSym(body, st, 0);
        }
        if (cmd == L"left" || cmd == L"right")
        {
            MathSkipSpaces(s, i);
            if (i < s.size())
                ++i;   // 丢掉紧随其后的括号字符
            return MakeSym(L"", 0, 0);
        }
        if (cmd == L"," || cmd == L";" || cmd == L":" || cmd == L"quad" || cmd == L"qquad")
            return MakeSym(L" ", 0, (cmd == L"qquad") ? 10 : 4);
        const wchar_t *sym = MathCommand(cmd);
        const bool word = (cmd == L"sin" || cmd == L"cos" || cmd == L"tan" || cmd == L"cot" ||
                           cmd == L"log" || cmd == L"ln" || cmd == L"exp" || cmd == L"lim" ||
                           cmd == L"max" || cmd == L"min" || cmd == L"det");
        if (sym)
            return MakeSym(sym, word ? 0 : SItalic, word ? 2 : 0);
        return MakeSym(cmd, 0, 0);
    }
    if (c == L'^' || c == L'_')
    {
        // 没有底数的上下标，跳过标记本身
        ++i;
        return MathParseAtom(s, i);
    }

    ++i;
    if (c >= L'0' && c <= L'9')
    {
        std::wstring num(1, c);
        while (i < s.size() && s[i] >= L'0' && s[i] <= L'9')
        {
            num += s[i];
            ++i;
        }
        return MakeSym(num, 0, 0);
    }
    if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z'))
        return MakeSym(std::wstring(1, c), SItalic, 0);
    if (c == L'+' || c == L'-' || c == L'=' || c == L'<' || c == L'>' || c == L'±')
        return MakeSym(std::wstring(1, c), 0, 4);
    return MakeSym(std::wstring(1, c), 0, 0);
}

MathPtr MathParseSeq(const std::wstring &s, size_t &i, bool stopBrace)
{
    MathPtr row = MakeKind(1);
    while (true)
    {
        MathSkipSpaces(s, i);
        if (i >= s.size())
            break;
        if (stopBrace && s[i] == L'}')
            break;

        MathPtr base = MathParseAtom(s, i);
        MathPtr sup, sub;
        while (i < s.size() && (s[i] == L'^' || s[i] == L'_'))
        {
            const wchar_t k = s[i];
            ++i;
            MathPtr arg = MathParseAtom(s, i);
            if (k == L'^')
                sup = arg;
            else
                sub = arg;
            MathSkipSpaces(s, i);
        }
        if (sup || sub)
        {
            MathPtr n = MakeKind(3);
            n->kids.push_back(base ? base : MakeSym(L"", 0, 0));
            n->kids.push_back(sup);
            n->kids.push_back(sub);
            row->kids.push_back(n);
        }
        else if (base)
            row->kids.push_back(base);
    }
    return row;
}

void MathFontMetrics(HWND hwnd, HDC dc, int px, int style, int *a, int *d)
{
    HFONT f = GetFont(hwnd, px, style);
    HGDIOBJ old = SelectObject(dc, f);
    TEXTMETRICW tm = {};
    GetTextMetricsW(dc, &tm);
    *a = static_cast<int>(tm.tmAscent);
    *d = static_cast<int>(tm.tmDescent);
    SelectObject(dc, old);
}

int MathTextWidth(HWND hwnd, HDC dc, int px, int style, const std::wstring &t)
{
    if (t.empty())
        return 0;
    HFONT f = GetFont(hwnd, px, style);
    HGDIOBJ old = SelectObject(dc, f);
    SIZE sz = {};
    GetTextExtentPoint32W(dc, t.c_str(), static_cast<int>(t.size()), &sz);
    SelectObject(dc, old);
    return sz.cx;
}

MathBox MathMeasure(const MathPtr &n, HWND hwnd, HDC dc, int px)
{
    MathBox b;
    if (!n || px < 6)
        return b;
    switch (n->kind)
    {
    case 0:
    {
        int a = 0, d = 0;
        MathFontMetrics(hwnd, dc, px, n->style, &a, &d);
        b.w = MathTextWidth(hwnd, dc, px, n->style, n->text) + n->pad * 2;
        b.a = a;
        b.d = d;
        break;
    }
    case 1:
    {
        for (const MathPtr &k : n->kids)
        {
            const MathBox kb = MathMeasure(k, hwnd, dc, px);
            b.w += kb.w;
            b.a = (std::max)(b.a, kb.a);
            b.d = (std::max)(b.d, kb.d);
        }
        break;
    }
    case 2:
    {
        const int sub = (std::max)(6, px * 3 / 4);
        const MathBox num = MathMeasure(n->kids[0], hwnd, dc, sub);
        const MathBox den = MathMeasure(n->kids[1], hwnd, dc, sub);
        b.w = (std::max)(num.w, den.w) + 6;
        b.a = px / 4 + 6 + num.a;
        b.d = (std::max)(0, den.a + 6 - px / 4) + den.d;
        break;
    }
    case 3:
    {
        const MathBox base = MathMeasure(n->kids[0], hwnd, dc, px);
        const int sp = (std::max)(7, px * 2 / 3);
        MathBox sup, sub;
        if (n->kids.size() > 1 && n->kids[1])
            sup = MathMeasure(n->kids[1], hwnd, dc, sp);
        if (n->kids.size() > 2 && n->kids[2])
            sub = MathMeasure(n->kids[2], hwnd, dc, sp);
        b.w = base.w + (std::max)(sup.w, sub.w) + 1;
        b.a = (std::max)(base.a, px / 2 + sup.a);
        b.d = (std::max)(base.d, px / 5 + sub.d);
        break;
    }
    case 4:
    {
        const MathBox in = MathMeasure(n->kids[0], hwnd, dc, px);
        b.w = MathTextWidth(hwnd, dc, px, 0, L"√") + in.w + 4;
        b.a = in.a + 5;
        b.d = in.d;
        break;
    }
    default:
        break;
    }
    return b;
}

void MathDraw(const MathPtr &n, HWND hwnd, HDC dc, int x, int yBase, int px, COLORREF color, int baseStyle);

void MathDrawChildren(const std::vector<std::shared_ptr<MathNode>> &kids, HWND hwnd, HDC dc, int x, int yBase,
                      int px, COLORREF color, int baseStyle, int from)
{
    for (size_t k = static_cast<size_t>(from); k < kids.size(); ++k)
    {
        const MathPtr &c = kids[k];
        if (!c)
            continue;
        const MathBox cb = MathMeasure(c, hwnd, dc, px);
        MathDraw(c, hwnd, dc, x, yBase, px, color, baseStyle);
        x += cb.w;
    }
}

void MathDraw(const MathPtr &n, HWND hwnd, HDC dc, int x, int yBase, int px, COLORREF color, int baseStyle)
{
    if (!n || px < 6)
        return;
    switch (n->kind)
    {
    case 0:
    {
        if (n->text.empty())
            break;
        HFONT f = GetFont(hwnd, px, n->style);
        HGDIOBJ old = SelectObject(dc, f);
        int a = 0, d = 0;
        MathFontMetrics(hwnd, dc, px, n->style, &a, &d);
        (void)d;
        SetTextColor(dc, color);
        TextOutW(dc, x + n->pad, yBase - a, n->text.c_str(), static_cast<int>(n->text.size()));
        SelectObject(dc, old);
        break;
    }
    case 1:
        MathDrawChildren(n->kids, hwnd, dc, x, yBase, px, color, baseStyle, 0);
        break;
    case 2:
    {
        const int sub = (std::max)(6, px * 3 / 4);
        const MathBox num = MathMeasure(n->kids[0], hwnd, dc, sub);
        const MathBox den = MathMeasure(n->kids[1], hwnd, dc, sub);
        const MathBox all = MathMeasure(n, hwnd, dc, px);
        const int yBar = yBase - px / 4;
        MathDraw(n->kids[0], hwnd, dc, x + (all.w - num.w) / 2, yBar - 5, sub, color, baseStyle);
        MathDraw(n->kids[1], hwnd, dc, x + (all.w - den.w) / 2, yBar + 5 + den.a, sub, color,
                 baseStyle);
        HPEN pen = CreatePen(PS_SOLID, 1, color);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        MoveToEx(dc, x, yBar, nullptr);
        LineTo(dc, x + all.w, yBar);
        SelectObject(dc, oldPen);
        DeleteObject(pen);
        break;
    }
    case 3:
    {
        const MathBox base = MathMeasure(n->kids[0], hwnd, dc, px);
        const int sp = (std::max)(7, px * 2 / 3);
        MathDraw(n->kids[0], hwnd, dc, x, yBase, px, color, baseStyle);
        if (n->kids.size() > 1 && n->kids[1])
            MathDraw(n->kids[1], hwnd, dc, x + base.w + 1, yBase - px / 2, sp, color, baseStyle);
        if (n->kids.size() > 2 && n->kids[2])
            MathDraw(n->kids[2], hwnd, dc, x + base.w + 1, yBase + px / 5, sp, color, baseStyle);
        break;
    }
    case 4:
    {
        const MathBox in = MathMeasure(n->kids[0], hwnd, dc, px);
        const int rw = MathTextWidth(hwnd, dc, px, 0, L"√");
        HFONT f = GetFont(hwnd, px, 0);
        HGDIOBJ old = SelectObject(dc, f);
        int a = 0, d = 0;
        MathFontMetrics(hwnd, dc, px, 0, &a, &d);
        (void)d;
        SetTextColor(dc, color);
        TextOutW(dc, x, yBase - a, L"√", 1);
        SelectObject(dc, old);
        MathDraw(n->kids[0], hwnd, dc, x + rw + 2, yBase, px, color, baseStyle);
        HPEN pen = CreatePen(PS_SOLID, 1, color);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        const int yLine = yBase - in.a - 3;
        MoveToEx(dc, x + rw - 1, yLine - 2, nullptr);
        LineTo(dc, x + rw + in.w + 2, yLine - 2);
        SelectObject(dc, oldPen);
        DeleteObject(pen);
        break;
    }
    default:
        break;
    }
}

MathPtr MathParse(const std::wstring &src)
{
    size_t i = 0;
    MathPtr row = MathParseSeq(src, i, false);
    return row;
}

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
    if (!out.empty() && out.back().math.empty() && out.back().url == url && out.back().px == px &&
        out.back().style == style && out.back().color == color)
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
        if (c == L'$')
        {
            const bool display = (i + 1 < n && raw[i + 1] == L'$');
            const size_t body = i + (display ? 2 : 1);
            const size_t e = raw.find(display ? L"$$" : L"$", body);
            if (e != std::wstring::npos && e > body)
            {
                MdSeg s;
                s.math = raw.substr(body, e - body);
                s.px = px;
                s.style = style;
                s.color = ColText();
                out.push_back(s);
                i = e + (display ? 2 : 1);
                continue;
            }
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
            if (d == L'`' || d == L'*' || d == L'_' || d == L'~' || d == L'[' || d == L'\\' ||
                d == L'$')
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
            PushText(l.segs, src, 14, SMono, QnpDark() ? RGB(212, 212, 212) : RGB(36, 41, 47), L"");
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

        // 独占一段的公式 $$...$$
        if (StartsWith(src.substr(first), L"$$"))
        {
            std::wstring body;
            size_t closeLine = std::wstring::npos;
            const size_t e = src.find(L"$$", first + 2);
            bool found = (e != std::wstring::npos);
            if (found)
                body = src.substr(first + 2, e - first - 2);
            else
            {
                std::wstring buf = src.substr(first + 2);
                for (size_t k = i + 1; k < raw.size(); ++k)
                {
                    const size_t c2 = raw[k].find(L"$$");
                    if (c2 != std::wstring::npos)
                    {
                        if (!buf.empty())
                            buf += L" ";
                        buf += raw[k].substr(0, c2);
                        body = buf;
                        closeLine = k;
                        found = true;
                        break;
                    }
                    if (!buf.empty())
                        buf += L" ";
                    buf += raw[k];
                }
            }
            if (found)
            {
                MdLine l;
                l.mathBlock = body;
                l.mathPx = 18;
                l.spaceBefore = 10;
                AddLine(lines, l);
                i = (closeLine == std::wstring::npos) ? i + 1 : closeLine + 1;
                continue;
            }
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
        if (!line.mathBlock.empty())
        {
            begin(false, false, 0, false, false);
            MathPtr n = MathParse(line.mathBlock);
            int px = line.mathPx;
            MathBox mb = MathMeasure(n, hwnd, dc, px);
            // 公式比可用宽度还宽时逐步缩小，避免被右边裁掉
            while (px > 10 && mb.w > contentW - pad * 2)
            {
                px = px * 4 / 5;
                mb = MathMeasure(n, hwnd, dc, px);
            }
            RowSeg rs;
            rs.mnode = n;
            rs.mpx = px;
            rs.w = mb.w;
            rs.md = mb.d;
            rs.color = ColText();
            rs.x = pad + (std::max)(0, (contentW - mb.w) / 2);
            row.segs.push_back(rs);
            row.h = mb.a + mb.d + DpiScale(hwnd, 10);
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
            if (!seg.math.empty())
            {
                MathPtr n = MathParse(seg.math);
                const MathBox mb = MathMeasure(n, hwnd, dc, seg.px);
                if (x + mb.w > pad + contentW && x > indent)
                {
                    begin(line.code, line.quote, line.quoteLevel, false, line.tableHead);
                    x = indent;
                }
                RowSeg rs;
                rs.mnode = n;
                rs.mpx = seg.px;
                rs.w = mb.w;
                rs.md = mb.d;
                rs.color = seg.color;
                rs.x = x;
                row.segs.push_back(rs);
                x += mb.w;
                const int mh = mb.a + mb.d;
                if (mh + DpiScale(hwnd, 2) > row.h)
                    row.h = mh + DpiScale(hwnd, 4);
                continue;
            }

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

    std::wstring text = QnpAllText();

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
            if (seg.mnode)
            {
                const int baseY = y + row.h - seg.md - DpiScale(hwnd, 3);
                MathDraw(seg.mnode, hwnd, mem, seg.x, baseY, seg.mpx, seg.color, 0);
                continue;
            }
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
    case WM_SHOWWINDOW:
        if (wp && st)
        {
            st->dirty = true;
            SetTimer(hwnd, 1, 350, nullptr);
        }
        return 0;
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
                MdPreviewToggle(nullptr);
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
    wc.lpszClassName = L"QnpMdPreview";
    RegisterClassExW(&wc);
}

int g_menuIdx = -1;
const wchar_t *kPanelId = L"qnp.mdpreview";

bool PanelOn()
{
    return g_hwnd && qnp.PanelVis && qnp.PanelVis(kPanelId) != 0;
}

void CreatePreview()
{
    EnsureClass();
    const HWND main = QnpMain();
    if (!main)
        return;
    g_hwnd = CreateWindowExW(0, L"QnpMdPreview", L"", WS_CHILD | WS_VSCROLL, 0, 0, 0, 0, main, nullptr,
                             GetModuleHandleW(nullptr), nullptr);
    if (!g_hwnd)
        return;
    if (!qnp.RegPanel || !qnp.RegPanel(kPanelId, g_hwnd, 45))
    {
        DestroyWindow(g_hwnd);
        g_hwnd = nullptr;
    }
}

void MdPreviewToggle(HWND)
{
    if (!g_hwnd)
        CreatePreview();
    if (!g_hwnd)
        return;
    const bool vis = (qnp.TogglePanel && qnp.TogglePanel(kPanelId) != 0);
    if (qnp.SetCheck && g_menuIdx >= 0)
        qnp.SetCheck(g_menuIdx, vis ? 1 : 0);
    MdState *st = State(g_hwnd);
    if (st)
    {
        st->dirty = true;
        InvalidateRect(g_hwnd, nullptr, FALSE);
    }
}

void MdPreviewRefreshNow()
{
    if (!PanelOn())
        return;
    MdState *st = State(g_hwnd);
    if (st)
        Rebuild(g_hwnd, st);
}

void MdPreviewNotifyChange()
{
    if (!PanelOn())
        return;
    MdState *st = State(g_hwnd);
    if (!st)
        return;
    st->dirty = true;
    SetTimer(g_hwnd, 1, 350, nullptr);
}

} // namespace

static void MenuCb(void *) { MdPreviewToggle(nullptr); }
static void EvtChange(const wchar_t *, void *) { MdPreviewNotifyChange(); }
static void EvtTab(const wchar_t *, void *) { MdPreviewRefreshNow(); }
static void EvtTheme(const wchar_t *, void *)
{
    DestroyFonts();
    if (!g_hwnd)
        return;
    MdState *st = State(g_hwnd);
    if (st)
    {
        st->dirty = true;
        InvalidateRect(g_hwnd, nullptr, FALSE);
    }
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;
    g_menuIdx = qnp.Menu(L"Markdown 预览", MenuCb, nullptr);
    if (qnp.Hook)
    {
        qnp.Hook(2, EvtChange, nullptr);
        qnp.Hook(3, EvtTab, nullptr);
        qnp.Hook(4, EvtTheme, nullptr);
    }
    if (qnp.SetCheck && g_menuIdx >= 0)
        qnp.SetCheck(g_menuIdx, 0);
    return 1;
}