// 数学公式插件：输入 LaTeX 子集，实时渲染，可插入编辑器
#include "qnp_api.h"

#include <windows.h>
#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

/* ---------------- 字体 ---------------- */

namespace
{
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
} // namespace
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


/* ---------------- 窗口 ---------------- */

namespace
{
HWND g_win = nullptr;
HWND g_edit = nullptr;
HWND g_prev = nullptr;
HWND g_status = nullptr;
int g_menuIdx = -1;
MathPtr g_doc;
HFONT g_editFont = nullptr;

const int kIdEdit = 401;
const int kIdInsert = 402;
const int kIdCopy = 403;
const int kIdSample = 404;

COLORREF BgCol()
{
    return (qnp.Dark && qnp.Dark()) ? RGB(32, 32, 32) : RGB(250, 250, 250);
}

COLORREF TextCol()
{
    return (qnp.Dark && qnp.Dark()) ? RGB(226, 226, 226) : RGB(30, 34, 40);
}

std::wstring GetEditText(HWND e)
{
    const int n = GetWindowTextLengthW(e);
    std::wstring s(static_cast<size_t>(n) + 1, L'\0');
    GetWindowTextW(e, s.data(), n + 1);
    s.resize(static_cast<size_t>(n));
    return s;
}

std::wstring Tidy(std::wstring s)
{
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\n' || s.front() == L'\r' || s.front() == L'\t'))
        s.erase(s.begin());
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\n' || s.back() == L'\r' || s.back() == L'\t'))
        s.pop_back();
    if (s.size() > 4 && s.compare(0, 2, L"$$") == 0 && s.compare(s.size() - 2, 2, L"$$") == 0)
        s = s.substr(2, s.size() - 4);
    else if (s.size() > 2 && s.front() == L'$' && s.back() == L'$')
        s = s.substr(1, s.size() - 2);
    else if (s.size() > 4 && s.compare(0, 2, L"\\(") == 0 && s.compare(s.size() - 2, 2, L"\\)") == 0)
        s = s.substr(2, s.size() - 4);
    return s;
}

LRESULT CALLBACK PrevProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)wp;
    (void)lp;
    if (msg == WM_ERASEBKGND)
        return 1;
    if (msg == WM_PAINT)
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        HBRUSH bg = CreateSolidBrush(BgCol());
        FillRect(dc, &rc, bg);
        DeleteObject(bg);
        SetBkMode(dc, TRANSPARENT);
        if (g_doc)
        {
            const int px = DpiScale(hwnd, 30);
            const MathBox b = MathMeasure(g_doc, hwnd, dc, px);
            int x = (rc.right - b.w) / 2;
            if (x < 10)
                x = 10;
            int y = (rc.bottom - (b.a + b.d)) / 2 + b.a;
            if (y - b.a < 8)
                y = 8 + b.a;
            MathDraw(g_doc, hwnd, dc, x, y, px, TextCol(), 0);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void Refresh()
{
    if (!g_edit)
        return;
    const std::wstring src = Tidy(GetEditText(g_edit));
    g_doc = MathParse(src);
    if (g_status)
        SetWindowTextW(g_status, src.empty() ? L"输入 LaTeX 公式，例如 \\frac{a}{b}" : L"");
    if (g_prev)
        InvalidateRect(g_prev, nullptr, FALSE);
}

void Layout(HWND hwnd)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int m = 8;
    const int bar = 44;
    const int body = rc.bottom - bar - m * 2;
    const int editH = (std::max)(80, body / 3);
    MoveWindow(g_edit, m, m, rc.right - m * 2, editH, TRUE);
    MoveWindow(g_prev, m, m + editH + 6, rc.right - m * 2, (std::max)(60, body - editH - 6), TRUE);
    const int by = rc.bottom - bar + 4;
    int bx = rc.right - m;
    const int bw = 116;
    MoveWindow(GetDlgItem(hwnd, kIdInsert), bx - bw, by, bw, 28, TRUE);
    bx -= bw + 8;
    MoveWindow(GetDlgItem(hwnd, kIdCopy), bx - 76, by, 76, 28, TRUE);
    bx -= 76 + 8;
    MoveWindow(GetDlgItem(hwnd, kIdSample), bx - 76, by, 76, 28, TRUE);
    bx -= 76 + 8;
    MoveWindow(g_status, m, by + 6, bx - m, 18, TRUE);
}

void CopyToClipboard(const std::wstring &s)
{
    if (!OpenClipboard(g_win))
        return;
    EmptyClipboard();
    const size_t bytes = (s.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem)
    {
        void *p = GlobalLock(mem);
        if (p)
        {
            memcpy(p, s.c_str(), bytes);
            GlobalUnlock(mem);
            SetClipboardData(CF_UNICODETEXT, mem);
        }
    }
    CloseClipboard();
}

LRESULT CALLBACK FormProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        HINSTANCE inst = GetModuleHandleW(nullptr);
        g_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                                 0, 0, 0, 0, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEdit)), inst, nullptr);
        g_prev = CreateWindowExW(WS_EX_CLIENTEDGE, L"QnpMathRender", L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd,
                                 nullptr, inst, nullptr);
        g_status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0, hwnd,
                                   nullptr, inst, nullptr);
        CreateWindowExW(0, L"BUTTON", L"插入到编辑器", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd,
                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdInsert)), inst, nullptr);
        CreateWindowExW(0, L"BUTTON", L"复制", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd,
                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdCopy)), inst, nullptr);
        CreateWindowExW(0, L"BUTTON", L"示例", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd,
                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSample)), inst, nullptr);
        HFONT f = CreateFontW(-DpiScale(hwnd, 16), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, L"Consolas");
        for (HWND c : {g_edit, g_status})
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
        g_editFont = f;
        Layout(hwnd);
        SetWindowTextW(g_edit, L"\\frac{-b \\pm \\sqrt{b^2-4ac}}{2a}");
        SetFocus(g_edit);
        Refresh();
        return 0;
    }
    case WM_SIZE:
        Layout(hwnd);
        return 0;
    case WM_SHOWWINDOW:
        if (wp)
            Layout(hwnd);
        return 0;
    case WM_WINDOWPOSCHANGED:
        Layout(hwnd);
        break;
    case WM_COMMAND:
    {
        const int id = LOWORD(wp);
        if (id == kIdEdit && HIWORD(wp) == EN_CHANGE)
        {
            Refresh();
            return 0;
        }
        if (id == kIdInsert && HIWORD(wp) == BN_CLICKED)
        {
            const std::wstring s = GetEditText(g_edit);
            if (!Tidy(s).empty() && qnp.Insert)
            {
                qnp.Insert(s.c_str());
                SetWindowTextW(g_status, L"已插入到编辑器");
            }
            return 0;
        }
        if (id == kIdCopy && HIWORD(wp) == BN_CLICKED)
        {
            CopyToClipboard(GetEditText(g_edit));
            SetWindowTextW(g_status, L"已复制");
            return 0;
        }
        if (id == kIdSample && HIWORD(wp) == BN_CLICKED)
        {
            SetWindowTextW(g_edit, L"\\frac{-b \\pm \\sqrt{b^2-4ac}}{2a}");
            Refresh();
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (g_editFont)
        {
            DeleteObject(g_editFont);
            g_editFont = nullptr;
        }
        g_win = g_edit = g_prev = g_status = nullptr;
        g_doc.reset();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void EnsureClasses()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    HINSTANCE inst = GetModuleHandleW(nullptr);

    WNDCLASSEXW pv = {};
    pv.cbSize = sizeof(pv);
    pv.lpfnWndProc = PrevProc;
    pv.hInstance = inst;
    pv.hbrBackground = nullptr;
    pv.lpszClassName = L"QnpMathRender";
    RegisterClassExW(&pv);

    WNDCLASSEXW f = {};
    f.cbSize = sizeof(f);
    f.lpfnWndProc = FormProc;
    f.hInstance = inst;
    f.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    f.lpszClassName = L"QnpMathForm";
    RegisterClassExW(&f);
}

void ShowFormulaWindow()
{
    if (g_win && IsWindow(g_win))
    {
        ShowWindow(g_win, SW_SHOW);
        SetForegroundWindow(g_win);
        return;
    }
    EnsureClasses();
    g_win = CreateWindowExW(0, L"QnpMathForm", L"数学公式渲染", WS_OVERLAPPEDWINDOW, 120, 120, 680, 540, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (g_win)
    {
        ShowWindow(g_win, SW_SHOW);
        SendMessageW(g_win, WM_SIZE, 0, 0);
    }
}

void OnMenu(void *) { ShowFormulaWindow(); }

void OnTheme(const wchar_t *, void *)
{
    DestroyFonts();
    if (g_win && IsWindow(g_win))
    {
        Refresh();
        InvalidateRect(g_win, nullptr, TRUE);
    }
}
} // namespace

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;
    g_menuIdx = qnp.Menu(L"数学公式渲染…", OnMenu, nullptr);
    if (qnp.Hook)
        qnp.Hook(4, OnTheme, nullptr);
    return 1;
}