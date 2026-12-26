
#include "codeeditor.h"
#include "core/types.h"
#include "core/clip.h"
#include "core/globals.h"
#include "theme.h"
#include "background.h"
#include "core/storage.h"
#include "syntax.h"
#include "presets.h"
#include "symbols.h"
#include "plugin.h"
#include "resource.h"
#include <richedit.h>
#include <windowsx.h>
#include <imm.h>
#include <cwctype>
#include <wchar.h>
#include <string.h>
#include <algorithm>
#include <set>
#include <map>
#include <string_view>
#include <vector>

/* ------------------------------------------------------------------ */
/*  Internal state                                                     */
/* ------------------------------------------------------------------ */

struct UndoAction
{
    size_t start;
    size_t end;
    std::wstring removed;
    std::wstring inserted;
};

// A completion candidate: the text committed on accept plus the type prefix
// shown in the popup (F=library function, K=keyword, uF=user function,
// uV=user variable, uS=user struct, uC=user class, uE=enum, uT=alias,
// uD=macro, uM=module, C=builtin type, L=literal).
struct CompItem
{
    std::wstring name;
    std::wstring tag;
};

struct EditorState
{
    std::wstring text;
    size_t caret = 0;
    size_t anchor = 0;
    bool hasSel = false;

    int topRow = 0;
    int leftChar = 0; // horizontal scroll offset, in display columns
    bool wrap = false;

    HFONT font = nullptr;
    int charW = 8;
    int lineH = 16;
    int ascent = 12;
    int gutterW = 30;
    int lastLineCount = 1;

    bool focus = false;
    bool caretVisible = true;
    bool suppressSpace = false;

    // 上下移动时想保持的显示列（Scintilla 的 xOffset / VSCode 的 goal column）。
    // -1 表示没有记住，按当前光标列算。这样连续上下穿过短行不会“粘”在行尾。
    int desiredCol = -1;
    // 连击判定：第三次按下选中整行。
    DWORD lastDblTick = 0;
    POINT lastDblPt = {0, 0};

    std::vector<UndoAction> undo;
    std::vector<UndoAction> redo;

    const LanguageDef *lang = nullptr;
    std::vector<unsigned char> lineState;

    // Cached line-start offsets. Recomputing them by scanning from offset 0
    // on every LineStart() call makes whole-document passes quadratic, which
    // froze the UI for several megabytes of text.
    std::vector<size_t> lineStarts;
    bool lineIdxDirty = true;

    // 最长行的显示列数缓存。以前每次按键都在 UpdateScrollbars 里全量扫一遍
    // 所有行，文件一大就明显卡顿；现在只在“最长的行被改动”时才标脏重算。
    int maxLineLen = 0;
    bool maxLineLenDirty = true;

    // Soft-wrap layout table.  Word wrap breaks at spaces, so a wrapped row
    // no longer starts at a multiple of the row capacity — the row origins
    // have to be recorded explicitly and shared by painting and hit testing.
    std::vector<int> wrapRows;     // visual rows per logical line
    std::vector<int> wrapPrefix;   // first visual row of each line (+1 sentinel)
    int wrapFC = 0;                // row capacity these tables were built for
    bool wrapDirty = true;

    bool dragging = false;

    // 拖动选中的文字改位置：按下时落点还在选区里就是"可能拖动"，
    // 移动超过阈值才真的进入拖动，抬起时把文字挪到插入点。
    bool dragSelect = false;  // 按在选区上，等待判定
    bool dragMove = false;    // 已经进入拖动
    POINT dragFrom = {0, 0};
    size_t dragClickAt = 0;   // 按下位置（没拖动时当普通点击用）
    size_t dropPos = 0;       // 当前悬停的插入点
    bool dropShown = false;

    // code completion
    HWND popup = nullptr;
    std::vector<CompItem> candidates;
    bool candidatesDirty = true;
    size_t lastBuildLen = 0;
    std::vector<CompItem> matches;
    int compSel = 0;
    int compTop = 0;   // first visible row index in the scrollable 3-row popup
    size_t compWordStart = 0;
    bool compActive = false;

    // whole-document symbols + diagnostics
    std::vector<UserSym> userSyms;
    std::vector<int> diagLines;      // 0-based lines to paint red
    std::vector<std::wstring> diagMsgs;
    std::vector<std::wstring> lastPoppedDiags;
    bool diagPopupArmed = false;
    // 语义扫描（整篇符号 + 诊断）是全文级的开销，打字时改成延迟到停手后再跑。
    bool semDirty = false;

    // current file path, used to resolve local #include "..." headers
    std::wstring filePath;

    // 多光标：Alt+单击加出来的插入点（额外光标），以及「查看空白」开关。
    std::vector<size_t> extraCursors;
    bool showWs = false;

    // Off-screen back buffer: the whole client area is composed into this
    // bitmap and blitted once, so scrolling never shows a half-painted frame.
    HDC backDC = nullptr;
    HBITMAP backBmp = nullptr;
    HBITMAP backOld = nullptr;
    int backW = 0;
    int backH = 0;
};

static const wchar_t *kCompletionClass = L"LegacyCodeCompletion";

static EditorState *GetState(HWND hwnd)
{
    return reinterpret_cast<EditorState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

/* ------------------------------------------------------------------ */
/*  Color helpers                                                      */
/* ------------------------------------------------------------------ */

static COLORREF ColBg()        { return IsDarkMode() ? RGB(30, 30, 30) : GetSysColor(COLOR_WINDOW); }
static COLORREF ColGutter()    { return IsDarkMode() ? RGB(37, 37, 38) : RGB(242, 242, 242); }
static COLORREF ColGutterText(){ return IsDarkMode() ? RGB(133, 133, 133) : RGB(110, 110, 110); }
static COLORREF ColGutterCur() { return IsDarkMode() ? RGB(255, 255, 255) : RGB(20, 20, 20); }
static COLORREF ColSelBg()     { return IsDarkMode() ? RGB(38, 79, 120) : RGB(173, 214, 255); }
static COLORREF ColCaret()     { return IsDarkMode() ? RGB(255, 255, 255) : RGB(0, 0, 0); }
static COLORREF ColErrBg()     { return IsDarkMode() ? RGB(96, 42, 42) : RGB(255, 224, 224); }
/* 选中文字的同文高亮（浅蓝）与括号配对高亮（浅红） */
static COLORREF ColMatchSelBg() { return IsDarkMode() ? RGB(42, 74, 110) : RGB(205, 228, 255); }
static COLORREF ColMatchBrBg()  { return IsDarkMode() ? RGB(112, 46, 46) : RGB(255, 202, 202); }

static bool IsBrOpen(wchar_t c)  { return c == L'(' || c == L'[' || c == L'{'; }
static bool IsBrClose(wchar_t c) { return c == L')' || c == L']' || c == L'}'; }

static wchar_t BrPartner(wchar_t c)
{
    switch (c)
    {
    case L'(': return L')';
    case L')': return L'(';
    case L'[': return L']';
    case L']': return L'[';
    case L'{': return L'}';
    case L'}': return L'{';
    default:   return 0;
    }
}

// 光标左/右紧邻一个括号时，找出与它配对的那个（同类型、按嵌套深度配对）。
static bool BracketPairAtCaret(const EditorState *st, size_t &pa, size_t &pb)
{
    if (!st || st->text.size() > 4u * 1024u * 1024u)
        return false;
    size_t pos = st->text.size();
    if (st->caret < st->text.size() &&
        (IsBrOpen(st->text[st->caret]) || IsBrClose(st->text[st->caret])))
        pos = st->caret;
    else if (st->caret > 0 &&
             (IsBrOpen(st->text[st->caret - 1]) || IsBrClose(st->text[st->caret - 1])))
        pos = st->caret - 1;
    else
        return false;

    const wchar_t c = st->text[pos];
    const wchar_t m = BrPartner(c);
    if (!m)
        return false;
    const size_t n = st->text.size();
    int depth = 0;
    if (IsBrOpen(c))
    {
        for (size_t i = pos; i < n; ++i)
        {
            if (st->text[i] == c)
                ++depth;
            else if (st->text[i] == m && --depth == 0)
            {
                pa = pos;
                pb = i;
                return true;
            }
        }
    }
    else
    {
        for (size_t i = pos + 1; i-- > 0;)
        {
            if (st->text[i] == c)
                ++depth;
            else if (st->text[i] == m && --depth == 0)
            {
                pa = pos;
                pb = i;
                return true;
            }
        }
    }
    return false;
}

static COLORREF ColTok(TokType t)
{
    if (IsDarkMode())
    {
        switch (t)
        {
        case TokType::Keyword:      return RGB(86, 156, 214);
        case TokType::Type:         return RGB(78, 201, 176);
        case TokType::Literal:      return RGB(220, 220, 170);
        case TokType::String:       return RGB(206, 145, 120);
        case TokType::Comment:      return RGB(106, 153, 85);
        case TokType::Number:       return RGB(181, 206, 168);
        case TokType::Preprocessor: return RGB(197, 134, 192);
        default:                    return RGB(212, 212, 212);
        }
    }
    switch (t)
    {
    case TokType::Keyword:      return RGB(0, 0, 255);
    case TokType::Type:         return RGB(0, 119, 170);
    case TokType::Literal:      return RGB(121, 94, 38);
    case TokType::String:       return RGB(163, 21, 21);
    case TokType::Comment:      return RGB(0, 128, 0);
    case TokType::Number:       return RGB(9, 134, 88);
    case TokType::Preprocessor: return RGB(128, 0, 0);
    default:                    return RGB(0, 0, 0);
    }
}

/* ------------------------------------------------------------------ */
/*  Text model helpers (text is normalized to '\n' line endings)       */
/* ------------------------------------------------------------------ */

static void BuildLineIndex(EditorState *st)
{
    st->lineStarts.clear();
    st->lineStarts.push_back(0);
    const std::wstring &t = st->text;
    for (size_t i = 0; i < t.size(); ++i)
        if (t[i] == L'\n')
            st->lineStarts.push_back(i + 1);
    st->lineIdxDirty = false;
    st->wrapDirty = true;
}

static void InvalidateLineIndex(EditorState *st)
{
    st->lineIdxDirty = true;
}

/*  增量维护行首索引。
    以前每次编辑只是把索引标脏，下一次 LineCount()/LineOfOffset() 就会把
    整篇文本重新扫一遍求行首；再叠加折行表、行状态、语义扫描，一次按键
    就是好几趟全文遍历，文件一大立刻卡。这里按编辑区间直接算出受影响
    的行，只在结构真的变化时才值得整表重建。

    必须在 st->text 尚未修改、但 repl 已知时调用（内部用旧坐标计算）。
    返回：受影响的第一行行号（新坐标下与旧坐标相同，因为编辑点之前不变），
          以及被替换掉的旧行数。                                          */
struct LineSpliceInfo
{
    int firstLine = 0;   // 第一处受影响的行号
    size_t oldLines = 1; // 该行号开始被替换掉的旧行数
    size_t newLines = 1; // 替换进去的新行数
};

static LineSpliceInfo SpliceLineIndex(EditorState *st, size_t start, size_t end, const std::wstring &repl)
{
    LineSpliceInfo info;
    if (st->lineIdxDirty)
        BuildLineIndex(st); // 索引本来就失效，直接留脏，交给下一次重建
    std::vector<size_t> &v = st->lineStarts;
    if (v.empty())
    {
        v.push_back(0);
    }
    // 编辑点所在行
    size_t i0 = static_cast<size_t>(std::upper_bound(v.begin(), v.end(), start) - v.begin()) - 1;
    size_t i1 = static_cast<size_t>(std::upper_bound(v.begin(), v.end(), end) - v.begin()) - 1;
    if (i1 < i0)
        i1 = i0;
    if (i1 + 1 >= v.size())
        i1 = v.size() - 1;
    // repl 里新产生的行首（新坐标：start 之前的内容没动）
    std::vector<size_t> ins;
    for (size_t k = 0; k < repl.size(); ++k)
        if (repl[k] == L'\n')
            ins.push_back(start + k + 1);
    const ptrdiff_t delta = static_cast<ptrdiff_t>(repl.size()) - static_cast<ptrdiff_t>(end - start);
    for (size_t k = i1 + 1; k < v.size(); ++k)
        v[k] = static_cast<size_t>(static_cast<ptrdiff_t>(v[k]) + delta);
    v.erase(v.begin() + static_cast<ptrdiff_t>(i0 + 1), v.begin() + static_cast<ptrdiff_t>(i1 + 1));
    v.insert(v.begin() + static_cast<ptrdiff_t>(i0 + 1), ins.begin(), ins.end());
    info.firstLine = static_cast<int>(i0);
    info.oldLines = i1 - i0 + 1;
    info.newLines = ins.size() + 1;
    return info;
}

static int LineCount(const EditorState *st)
{
    EditorState *s = const_cast<EditorState *>(st);
    if (s->lineIdxDirty)
        BuildLineIndex(s);
    return static_cast<int>(s->lineStarts.size());
}

static size_t LineStart(const EditorState *st, int line)
{
    EditorState *s = const_cast<EditorState *>(st);
    if (s->lineIdxDirty)
        BuildLineIndex(s);
    if (line <= 0)
        return 0;
    if (static_cast<size_t>(line) >= s->lineStarts.size())
        return s->text.size();
    return s->lineStarts[line];
}

static size_t LineContentLen(const EditorState *st, int line)
{
    size_t s = LineStart(st, line);
    size_t e = st->text.find(L'\n', s);
    if (e == std::wstring::npos)
        e = st->text.size();
    size_t len = e - s;
    if (len > 0 && st->text[e - 1] == L'\r')
        --len;
    return len;
}

static std::wstring LineContent(const EditorState *st, int line)
{
    return st->text.substr(LineStart(st, line), LineContentLen(st, line));
}

/*  不分配内存的行视图：整篇扫描（折行布局、语义刷新、最长行统计）时逐行
    std::wstring 会产生一行一次堆分配，几千行就是几千次 malloc，是卡顿的
    主要来源之一。这里直接指回 st->text 内部的缓冲区。                    */
static std::wstring_view LineSpan(const EditorState *st, int line)
{
    const size_t s = LineStart(st, line);
    size_t len = LineContentLen(st, line);
    return std::wstring_view(st->text.data() + s, len);
}

// 文档用的行尾（看第一个换行是不是 CRLF），插入新行时保持和全文一致。
static const wchar_t *DocEol(const EditorState *st)
{
    const size_t nl = st->text.find(L'\n');
    if (nl != std::wstring::npos && nl > 0 && st->text[nl - 1] == L'\r')
        return L"\r\n";
    return L"\n";
}

static int LineOfOffset(const EditorState *st, size_t pos)
{
    EditorState *s = const_cast<EditorState *>(st);
    if (s->lineIdxDirty)
        BuildLineIndex(s);
    if (pos > st->text.size())
        pos = st->text.size();
    auto it = std::upper_bound(s->lineStarts.begin(), s->lineStarts.end(), pos);
    int line = static_cast<int>(it - s->lineStarts.begin()) - 1;
    return line < 0 ? 0 : line;
}

static size_t LineCol(const EditorState *st, size_t pos)
{
    return pos - LineStart(st, LineOfOffset(st, pos));
}

/* ------------------------------------------------------------------ */
/*  Wide-character (CJK) display columns                               */
/*  A CJK / full-width char occupies 2 display columns; a surrogate    */
/*  pair is one char occupying 2 columns.                              */
/* ------------------------------------------------------------------ */

static bool IsSurHigh(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
static bool IsSurLow(wchar_t c)  { return c >= 0xDC00 && c <= 0xDFFF; }

/*  零宽字符：组合符(Mn/Me)、双向控制符、变体选择符、零宽连接符。      */
/*  阿拉伯文/印地文/希伯来文的附加符号都属于这一类，占 0 列，光标和    */
/*  选区才不会因为“多算一列”而整体偏移。                              */
static bool IsZeroWidth(wchar_t c)
{
    if (c == 0x200B || c == 0x200C || c == 0x200D || c == 0x200E || c == 0x200F ||
        c == 0x061C || c == 0xFEFF ||
        (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x2069) ||
        (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0xFFF9 && c <= 0xFFFB))
        return true;
    return (c >= 0x0300 && c <= 0x036F) || (c >= 0x0483 && c <= 0x0489) ||
           (c >= 0x0591 && c <= 0x05BD) || c == 0x05BF ||
           (c >= 0x05C1 && c <= 0x05C2) || (c >= 0x05C4 && c <= 0x05C5) || c == 0x05C7 ||
           (c >= 0x0610 && c <= 0x061A) || (c >= 0x064B && c <= 0x065F) || c == 0x0670 ||
           (c >= 0x06D6 && c <= 0x06DC) || (c >= 0x06DF && c <= 0x06E4) ||
           (c >= 0x06E7 && c <= 0x06E8) || (c >= 0x06EA && c <= 0x06ED) ||
           c == 0x0711 || (c >= 0x0730 && c <= 0x074A) || (c >= 0x07A6 && c <= 0x07B0) ||
           (c >= 0x0816 && c <= 0x082D) || (c >= 0x0859 && c <= 0x085B) ||
           (c >= 0x08D3 && c <= 0x0903) || (c >= 0x093A && c <= 0x093C) ||
           (c >= 0x0941 && c <= 0x0948) || c == 0x094D ||
           (c >= 0x0951 && c <= 0x0957) || (c >= 0x0962 && c <= 0x0963) ||
           (c >= 0x0E31 && c <= 0x0E3A) || (c >= 0x0E47 && c <= 0x0E4E) ||
           (c >= 0x0F71 && c <= 0x0F84) || (c >= 0x0F86 && c <= 0x0F87) ||
           (c >= 0x1AB0 && c <= 0x1AFF) || (c >= 0x1DC0 && c <= 0x1DFF) ||
           (c >= 0x20D0 && c <= 0x20F0) || (c >= 0xFE20 && c <= 0xFE2F);
}

/*  单词字符：字母/数字（含中文、阿拉伯文、西里尔文等），以及粘在      */
/*  基字符上的组合符和代理对。其余（空格、标点、符号）都算分隔符。      */
// 中日韩文字（汉字、假名、韩文、全角形式）习惯上“一字即一词”，
// 折行时可以在任意两个字之间断开，不需要把整段当作一个词挪到下一行。
static bool IsCjkBreakable(wchar_t c)
{
    return (c >= 0x1100 && c <= 0x11FF) || // 韩文字母
           (c >= 0x2E80 && c <= 0x9FFF) || // CJK 部首/符号/假名/汉字
           (c >= 0xAC00 && c <= 0xD7A3) || // 韩文音节
           (c >= 0xF900 && c <= 0xFAFF) || // CJK 兼容汉字
           (c >= 0xFE30 && c <= 0xFE4F) || // CJK 兼容形式
           (c >= 0xFF00 && c <= 0xFF60) || // 全角形式
           (c >= 0xFFE0 && c <= 0xFFE6);
}

static bool IsWordCodeUnit(wchar_t c)
{
    if (c >= 0xD800 && c <= 0xDFFF)
        return true; // 代理对：emoji 等补充平面字符
    if (c < 0x80)
    {
        bool alpha = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                     (c >= L'0' && c <= L'9');
        if (alpha)
            return true;
    }
    if (IsZeroWidth(c))
        return true; // 组合符跟着基字符走，不当作分隔点
    static signed char cache[0x10000] = {0}; // 0 未知，1 字母/数字，-1 其它
    unsigned short u = static_cast<unsigned short>(c);
    if (cache[u] == 0)
    {
        WORD t = 0;
        GetStringTypeW(CT_CTYPE1, &c, 1, &t);
        cache[u] = ((t & (C1_ALPHA | C1_DIGIT)) != 0) ? 1 : -1;
    }
    return cache[u] == 1;
}

// 前进一个字素簇（代理对 + 跟随的组合符整体算一个）
static size_t NextGrapheme(std::wstring_view s, size_t i, size_t len)
{
    if (i >= len)
        return len;
    size_t p = i + 1;
    if (IsSurHigh(s[i]) && p < len && IsSurLow(s[p]))
        ++p;
    while (p < len && IsZeroWidth(s[p]))
        ++p;
    return p;
}

// 后退一个字素簇（代理对 + 组合符整体算一个）
static size_t PrevGrapheme(std::wstring_view s, size_t i)
{
    if (i == 0)
        return 0;
    if (i > s.size())
        i = s.size();
    size_t p = i - 1;
    while (p > 0 && IsZeroWidth(s[p]))
        --p;
    if (p > 0 && IsSurLow(s[p]) && IsSurHigh(s[p - 1]))
        --p;
    return p;
}

static int CharCols(wchar_t c, wchar_t next)
{
    if (c >= 0x1100 && (c <= 0x115F || (c >= 0x2E80 && c <= 0xA4CF) ||
                        (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF) ||
                        (c >= 0xFE30 && c <= 0xFE4F) || (c >= 0xFF00 && c <= 0xFF60) ||
                        (c >= 0xFFE0 && c <= 0xFFE6)))
        return 2;
    if (IsSurHigh(c) && IsSurLow(next))
        return 2; // astral plane char (surrogate pair) = one 2-col char
    if (IsZeroWidth(c))
        return 0; // 组合符 / 双向控制符不占列
    return 1;
}

// Display columns occupied by s[0..n).
static int DispWidth(std::wstring_view s, size_t n)
{
    int w = 0;
    for (size_t i = 0; i < n; ++i)
    {
        wchar_t c = s[i];
        wchar_t nx = (i + 1 < s.size()) ? s[i + 1] : 0;
        int cols = CharCols(c, nx);
        w += cols;
        if (cols == 2 && IsSurHigh(c) && IsSurLow(nx))
            ++i; // consume the low surrogate as part of this char
    }
    return w;
}

// Index of the first char whose display column is >= dc.
static size_t IndexForDisp(std::wstring_view s, int dc)
{
    if (dc <= 0)
        return 0;
    int w = 0;
    for (size_t i = 0; i < s.size(); ++i)
    {
        wchar_t c = s[i];
        wchar_t nx = (i + 1 < s.size()) ? s[i + 1] : 0;
        int cols = CharCols(c, nx);
        if (w + cols > dc)
            return i;
        w += cols;
        if (cols == 2 && IsSurHigh(c) && IsSurLow(nx))
            ++i;
    }
    return s.size();
}

static int LineDispLen(const EditorState *st, int line)
{
    std::wstring_view content = LineSpan(st, line);
    return DispWidth(content, content.size());
}

// Display column of a caret offset.
static int DispColAtOffset(const EditorState *st, size_t pos)
{
    int line = LineOfOffset(st, pos);
    size_t col = LineCol(st, pos);
    std::wstring content = LineContent(st, line);
    return DispWidth(content, (std::min)(col, content.size()));
}

// 最长行的显示列数。命中缓存时 O(1)；只有“原来最长的行被改短”或整篇换文本
// 时才需要重扫一遍，打字过程中几乎不会触发。
static int MaxLineLen(const EditorState *st)
{
    EditorState *s = const_cast<EditorState *>(st);
    if (!s->maxLineLenDirty)
        return s->maxLineLen;
    int n = LineCount(st);
    int mx = 0;
    for (int i = 0; i < n; ++i)
        mx = (std::max)(mx, LineDispLen(st, i));
    s->maxLineLen = mx;
    s->maxLineLenDirty = false;
    return mx;
}

/* ------------------------------------------------------------------ */
/*  Layout helpers                                                     */
/* ------------------------------------------------------------------ */

static int ClientWidth(HWND hwnd)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    return rc.right - rc.left;
}

static int ClientHeight(HWND hwnd)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    return rc.bottom - rc.top;
}

static int TextWidth(HWND hwnd, const EditorState *st)
{
    return (std::max)(1, ClientWidth(hwnd) - st->gutterW);
}

static int FitChars(HWND hwnd, const EditorState *st)
{
    if (!st->wrap)
        return INT_MAX;
    int fc = TextWidth(hwnd, st) / (std::max)(1, st->charW);
    return (std::max)(1, fc);
}

static int VisibleRows(HWND hwnd, const EditorState *st)
{
    return (std::max)(1, ClientHeight(hwnd) / (std::max)(1, st->lineH));
}

/*  折行：一行放不下就折到下一视觉行，断行优先落在“词”的边界上。
    · 空格、制表符、标点、符号都算分隔符（不论什么语言）。
    · 一个连续的字母/数字串（含中文、阿拉伯文等）算一个词；这个词在
      行尾放不下就整体挪到下一行，分隔符留在上一行行尾。
    · 中日韩文字（汉字、假名、韩文、全角形式）按“一字即一词”处理：
      行尾放不下时直接在当前字前断开，不再整段挪行。
    · 连续串超过 15 个字符就不算“词”了，允许在其中硬断，避免超长
      URL / 压缩后的代码 / 无空格长串把光标逼到屏幕外。               */
static const int kMaxWordChars = 15;

static int WrapNextRow(std::wstring_view s, size_t start, size_t len, int fc)
{
    if (start >= len)
        return static_cast<int>(len);
    int col = 0;
    size_t i = start;
    while (i < len)
    {
        size_t g = NextGrapheme(s, i, len);
        int cols = 0;
        for (size_t k = i; k < g; ++k)
            cols += CharCols(s[k], (k + 1 < s.size()) ? s[k + 1] : 0);
        if (col + cols > fc)
            break;
        col += cols;
        i = g;
    }
    if (i >= len)
        return static_cast<int>(len);
    if (i <= start)
        return static_cast<int>(NextGrapheme(s, start, len)); // 一行放不下一个字符
    if (IsCjkBreakable(s[i]))
        return static_cast<int>(NextGrapheme(s, i, len)); // 中日韩一字一词：直接在这个字前断开
    if (!IsWordCodeUnit(s[i]))
        return static_cast<int>(NextGrapheme(s, i, len)); // 分隔符留在上一行行尾，下一行不以空格/标点开头
    // 断点落在一个词中间：把整个词挪到下一行（词太长就按原断点硬断）
    size_t ts = i;
    while (ts > start && IsWordCodeUnit(s[ts - 1]) && !IsCjkBreakable(s[ts - 1]))
        --ts;
    size_t te = ts;
    int wordLen = 0;
    while (te < len && IsWordCodeUnit(s[te]) && !IsCjkBreakable(s[te]))
    {
        te = NextGrapheme(s, te, len);
        ++wordLen;
    }
    if (ts > start && wordLen <= kMaxWordChars)
        return static_cast<int>(ts);
    return static_cast<int>(i);
}

// 每行的视觉行起始字符索引，末尾哨兵为字符串长度。
static void WrapRowStarts(std::wstring_view s, int fc, std::vector<int> &out)
{
    out.clear();
    out.push_back(0);
    size_t p = 0;
    while (p < s.size())
    {
        p = static_cast<size_t>(WrapNextRow(s, p, s.size(), fc));
        out.push_back(static_cast<int>(p));
    }
    if (out.size() < 2)
        out.push_back(static_cast<int>(s.size()));
}

static int WrapRowCount(std::wstring_view s, int fc)
{
    int rows = 0;
    size_t p = 0;
    do
    {
        p = static_cast<size_t>(WrapNextRow(s, p, s.size(), fc));
        ++rows;
    } while (p < s.size());
    return (std::max)(1, rows);
}

// 重建折行表：文本变化(lineIdxDirty) 或 行容量变化(fc) 时重算。
static void EnsureWrap(HWND hwnd, EditorState *st)
{
    if (!st->wrap)
    {
        st->wrapRows.clear();
        st->wrapPrefix.clear();
        st->wrapFC = 0;
        st->wrapDirty = false;
        return;
    }
    int fc = FitChars(hwnd, st);
    int n = LineCount(st);
    if (!st->wrapDirty && st->wrapFC == fc &&
        static_cast<int>(st->wrapPrefix.size()) == n + 1)
        return;
    st->wrapRows.assign((std::max)(1, n), 1);
    st->wrapPrefix.assign(n + 1, 0);
    int acc = 0;
    for (int i = 0; i < n; ++i)
    {
        // 用不分配的视图逐行算，避免一行一次堆分配
        int rows = WrapRowCount(LineSpan(st, i), fc);
        st->wrapRows[i] = rows;
        st->wrapPrefix[i] = acc;
        acc += rows;
    }
    st->wrapPrefix[n] = acc;
    st->wrapFC = fc;
    st->wrapDirty = false;
}

// 折行表的增量修补：只重算被编辑覆盖到的那几行，然后从该行起把前缀和
// 重新累加一遍（纯整数加法，十万行也就零点几毫秒）。结构变化或表本身
// 已经过期时退回整篇重建。
static void PatchWrapRows(EditorState *st, const LineSpliceInfo &sp, int fc)
{
    const int n = LineCount(st);
    if (!st->wrap)
    {
        st->wrapRows.clear();
        st->wrapPrefix.clear();
        st->wrapFC = 0;
        st->wrapDirty = false;
        return;
    }
    if (sp.oldLines != sp.newLines || st->wrapDirty || st->wrapFC != fc ||
        static_cast<int>(st->wrapRows.size()) != n ||
        static_cast<int>(st->wrapPrefix.size()) != n + 1)
    {
        st->wrapDirty = true;
        return;
    }
    int from = sp.firstLine;
    if (from < 0)
        from = 0;
    if (from >= n)
        return;
    int to = from + static_cast<int>(sp.newLines);
    if (to > n)
        to = n;
    for (int i = from; i < to; ++i)
        st->wrapRows[i] = WrapRowCount(LineSpan(st, i), fc);
    for (int i = from; i < n; ++i)
        st->wrapPrefix[i + 1] = st->wrapPrefix[i] + st->wrapRows[i];
    st->wrapFC = fc;
    st->wrapDirty = false;
}

static int LineRows(HWND hwnd, const EditorState *st, int line)
{
    if (!st->wrap)
        return 1;
    EditorState *s = const_cast<EditorState *>(st);
    EnsureWrap(hwnd, s);
    if (line >= 0 && line < static_cast<int>(s->wrapRows.size()))
        return s->wrapRows[line];
    return 1;
}

static int TotalRows(HWND hwnd, const EditorState *st)
{
    if (!st->wrap)
        return LineCount(st);
    EditorState *s = const_cast<EditorState *>(st);
    EnsureWrap(hwnd, s);
    if (s->wrapPrefix.empty())
        return LineCount(st);
    return s->wrapPrefix.back();
}

// 逻辑行 -> 它的第一个视觉行（升序表里就是前缀和）
static int RowOfLine(HWND hwnd, const EditorState *st, int line)
{
    if (!st->wrap)
        return line;
    EditorState *s = const_cast<EditorState *>(st);
    EnsureWrap(hwnd, s);
    if (s->wrapPrefix.empty())
        return line;
    const int n = static_cast<int>(s->wrapPrefix.size()) - 1;
    if (line < 0)
        return 0;
    if (line > n)
        line = n;
    return s->wrapPrefix[static_cast<size_t>(line)];
}

// 视觉行 -> 逻辑行
static int LineOfRow(HWND hwnd, const EditorState *st, int visRow)
{
    if (!st->wrap)
        return visRow;
    EditorState *s = const_cast<EditorState *>(st);
    EnsureWrap(hwnd, s);
    int n = LineCount(st);
    if (s->wrapPrefix.size() < static_cast<size_t>(n + 1) || n == 0)
        return 0;
    int lo = 0, hi = n - 1, line = 0;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if (s->wrapPrefix[mid] <= visRow)
        {
            line = mid;
            lo = mid + 1;
        }
        else
        {
            hi = mid - 1;
        }
    }
    return line;
}

// Visual row of a (logical line, display column) pair.
static int RowOfLineCol(HWND hwnd, const EditorState *st, int line, int dispCol)
{
    if (!st->wrap)
        return line;
    EditorState *s = const_cast<EditorState *>(st);
    EnsureWrap(hwnd, s);
    if (line < 0)
        line = 0;
    if (line >= static_cast<int>(s->wrapRows.size()))
        return s->wrapPrefix.empty() ? line : s->wrapPrefix.back() - 1;
    int base = s->wrapPrefix[line];
    std::wstring content = LineContent(st, line);
    std::vector<int> starts;
    WrapRowStarts(content, FitChars(hwnd, st), starts);
    int within = 0;
    for (int k = 1; k + 1 < static_cast<int>(starts.size()); ++k)
    {
        if (DispWidth(content, starts[k]) <= dispCol)
            within = k;
        else
            break;
    }
    return base + within;
}

static int RowOfOffset(HWND hwnd, const EditorState *st, size_t pos)
{
    return RowOfLineCol(hwnd, st, LineOfOffset(st, pos), DispColAtOffset(st, pos));
}

// Returns (logical line, base display column of that visual row).
static std::pair<int, int> LineColOfRow(HWND hwnd, const EditorState *st, int visRow)
{
    if (!st->wrap)
        return {visRow, 0};
    int line = LineOfRow(hwnd, st, (std::max)(0, visRow));
    int n = LineCount(st);
    if (line >= n)
        line = (std::max)(0, n - 1);
    EditorState *s = const_cast<EditorState *>(st);
    EnsureWrap(hwnd, s);
    std::wstring content = LineContent(st, line);
    std::vector<int> starts;
    WrapRowStarts(content, FitChars(hwnd, st), starts);
    int within = (std::max)(0, visRow) - s->wrapPrefix[line];
    int last = static_cast<int>(starts.size()) - 2;
    if (within > last)
        within = last;
    if (within < 0)
        within = 0;
    return {line, DispWidth(content, starts[within])};
}

// Hit test: pixel row / display column (relative to the visual row start,
// leftChar excluded) -> absolute char offset.
static size_t OffsetAt(HWND hwnd, const EditorState *st, int visRow, int dispCol)
{
    if (visRow < 0)
        visRow = 0;
    if (!st->wrap)
    {
        int line = visRow;
        if (line >= LineCount(st))
            line = LineCount(st) - 1;
        std::wstring content = LineContent(st, line);
        return LineStart(st, line) + IndexForDisp(content, dispCol + st->leftChar);
    }
    int line = LineOfRow(hwnd, st, visRow);
    int n = LineCount(st);
    if (line >= n)
        line = (std::max)(0, n - 1);
    EditorState *s = const_cast<EditorState *>(st);
    EnsureWrap(hwnd, s);
    std::wstring content = LineContent(st, line);
    std::vector<int> starts;
    WrapRowStarts(content, FitChars(hwnd, st), starts);
    int within = visRow - s->wrapPrefix[line];
    int last = static_cast<int>(starts.size()) - 2;
    if (within > last)
        within = last;
    if (within < 0)
        within = 0;
    int baseDc = DispWidth(content, starts[within]);
    int rowEnd = starts[within + 1];
    size_t idx = IndexForDisp(content, baseDc + dispCol);
    if (idx > static_cast<size_t>(rowEnd))
        idx = static_cast<size_t>(rowEnd);
    return LineStart(st, line) + idx;
}

// 鼠标点击落点对应的插入位置：按鼠标落在所点字符的哪一侧决定。
//   靠左半边 → 插到该字符之前；靠右半边（含正中）→ 插到该字符之后。
// 点在行号槽里停在行首；点在行尾空白或超出该行末尾时停在行尾。
// 全角字符（占 2 列）按它真实的 2 倍像素宽度算一半，不会偏。
static size_t ClickCaretOffset(HWND hwnd, EditorState *st, int x, int y)
{
    const int charW = (std::max)(1, st->charW);
    int row = st->topRow + y / (std::max)(1, st->lineH);
    int disp = (x - st->gutterW) / charW;
    if (disp < 0)
        disp = 0;
    size_t pos = OffsetAt(hwnd, st, row, disp);

    // 行号槽：停行首，不做左右判定
    if (x < st->gutterW)
        return pos;
    // 已是行尾（含文本末尾）：不往前挪
    if (pos >= st->text.size() || st->text[pos] == L'\n')
        return pos;

    const wchar_t c = st->text[pos];
    const wchar_t nx = (pos + 1 < st->text.size()) ? st->text[pos + 1] : 0;
    const int cols = CharCols(c, nx);
    if (cols <= 0) // 零宽字符（组合符）：直接走到它后面
        return NextGrapheme(st->text, pos, st->text.size());

    // 该字符左边缘在窗口里的 x
    int startPx = st->gutterW;
    int atRowEnd = 0;
    if (!st->wrap)
    {
        int line = row;
        if (line >= LineCount(st))
            line = LineCount(st) - 1;
        if (line < 0)
            line = 0;
        std::wstring content = LineContent(st, line);
        size_t idx = pos - LineStart(st, line);
        if (idx > content.size())
            idx = content.size();
        startPx = st->gutterW + (DispWidth(content, idx) - st->leftChar) * charW;
    }
    else
    {
        int line = LineOfRow(hwnd, st, row);
        int n = LineCount(st);
        if (line >= n)
            line = (std::max)(0, n - 1);
        EditorState *s = const_cast<EditorState *>(st);
        EnsureWrap(hwnd, s);
        std::wstring content = LineContent(st, line);
        std::vector<int> starts;
        WrapRowStarts(content, FitChars(hwnd, st), starts);
        int within = row - s->wrapPrefix[line];
        int last = static_cast<int>(starts.size()) - 2;
        if (within > last)
            within = last;
        if (within < 0)
            within = 0;
        const int baseDc = DispWidth(content, starts[within]);
        const int rowEnd = starts[within + 1];
        size_t idx = pos - LineStart(st, line);
        if (idx > content.size())
            idx = content.size();
        // 已夹到视觉行末尾：说明点在换行后的空白区，停在行尾
        if (idx >= static_cast<size_t>(rowEnd))
            atRowEnd = 1;
        startPx = st->gutterW + (DispWidth(content, idx) - baseDc) * charW;
    }
    if (atRowEnd)
        return pos;

    const int wPx = cols * charW;
    if (x < startPx + wPx / 2)
        return pos;                                            // 左半边 → 字符前
    return NextGrapheme(st->text, pos, st->text.size());       // 右半边 → 字符后
}

static void RecomputeGutter(EditorState *st)
{
    int n = LineCount(st);
    st->lastLineCount = n;
    int digits = 1;
    int v = n;
    while (v >= 10)
    {
        v /= 10;
        ++digits;
    }
    // Extra column on the left for the ┌ │ └ bracket of soft-wrapped lines.
    st->gutterW = digits * st->charW + 16 + (st->wrap ? (std::max)(8, st->charW) : 0);
}

static void RecomputeMetrics(HWND hwnd, EditorState *st)
{
    HDC dc = GetDC(hwnd);
    HFONT use = st->font ? st->font : static_cast<HFONT>(GetStockObject(ANSI_FIXED_FONT));
    HFONT old = reinterpret_cast<HFONT>(SelectObject(dc, use));
    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    st->lineH = tm.tmHeight + tm.tmExternalLeading;
    st->ascent = tm.tmAscent;
    SIZE sz;
    GetTextExtentPoint32W(dc, L"W", 1, &sz);
    st->charW = (std::max)(1, static_cast<int>(sz.cx));
    SelectObject(dc, old);
    ReleaseDC(hwnd, dc);
    RecomputeGutter(st);
}

static void RecomputeLineStates(EditorState *st, int fromLine, int lastAffected = -1)
{
    if (fromLine < 0)
        fromLine = 0;
    int n = LineCount(st);
    // 行数没变时，一旦某一行的结束状态和原来存的一致，就说明它后面所有
    // 行都不会再变，可以立刻停手（以前每次按键都把编辑点之后的所有行重
    // 新分词一遍，长文件里这就是主要卡顿来源）。
    // 注意：只有 lastAffected 之后的行才能停手。编辑可能横跨几行（替换里
    // 带换行、或删掉换行），这些行的内容都变了，即使结束状态碰巧和旧值
    // 相同也必须重算，否则后面几行会留着过期的状态。
    bool allowEarlyExit = (lastAffected >= 0);
    if (static_cast<int>(st->lineState.size()) != n + 1)
    {
        st->lineState.assign(n + 1, 0);
        fromLine = 0;
        allowEarlyExit = false; // 状态表刚重置，必须从头算
    }
    std::vector<LineToken> tok;
    for (int i = fromLine; i < n; ++i)
    {
        unsigned char in = st->lineState[i];
        unsigned char out;
        std::wstring content = LineContent(st, i);
        TokenizeLine(st->lang, content, in, out, tok);
        if (allowEarlyExit && i > lastAffected &&
            i + 1 < static_cast<int>(st->lineState.size()) && out == st->lineState[i + 1])
            break;
        st->lineState[i + 1] = out;
    }
    if (LineCount(st) != st->lastLineCount)
        RecomputeGutter(st);
}

static void UpdateScrollbars(HWND hwnd, EditorState *st)
{
    int rows = TotalRows(hwnd, st);
    int vis = VisibleRows(hwnd, st);
    int maxRow = (std::max)(0, rows - vis);
    if (st->topRow > maxRow)
        st->topRow = maxRow;
    if (st->topRow < 0)
        st->topRow = 0;

    SCROLLINFO sv = {};
    sv.cbSize = sizeof(sv);
    sv.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    sv.nMin = 0;
    sv.nMax = (std::max)(0, rows - 1);
    sv.nPage = static_cast<UINT>(vis);
    sv.nPos = st->topRow;
    SetScrollInfo(hwnd, SB_VERT, &sv, TRUE);

    SCROLLINFO sh = {};
    sh.cbSize = sizeof(sh);
    sh.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    sh.nMin = 0;
    if (st->wrap)
    {
        sh.nMax = 0;
        sh.nPage = 1;
        sh.nPos = 0;
    }
    else
    {
        int maxLen = MaxLineLen(st);
        int fc = FitChars(hwnd, st);
        if (st->leftChar > (std::max)(0, maxLen - fc))
            st->leftChar = (std::max)(0, maxLen - fc);
        if (st->leftChar < 0)
            st->leftChar = 0;
        sh.nMax = maxLen;
        sh.nPage = static_cast<UINT>((std::max)(1, fc));
        sh.nPos = st->leftChar;
    }
    SetScrollInfo(hwnd, SB_HORZ, &sh, TRUE);
}

static void ScrollViewRows(HWND hwnd, EditorState *st, int deltaRows)
{
    if (!st || deltaRows == 0)
        return;
    st->topRow += deltaRows;
    UpdateScrollbars(hwnd, st); // 内部会把 topRow 夹回 [0, rows-vis]
    InvalidateRect(hwnd, nullptr, FALSE);
}

static void EnsureCaretVisible(HWND hwnd, EditorState *st)
{
    int vis = VisibleRows(hwnd, st);
    int row = RowOfOffset(hwnd, st, st->caret);
    int col = DispColAtOffset(st, st->caret);
    if (row < st->topRow)
        st->topRow = row;
    else if (row >= st->topRow + vis)
        st->topRow = row - vis + 1;
    if (!st->wrap)
    {
        int fc = FitChars(hwnd, st);
        if (col < st->leftChar)
            st->leftChar = col;
        else if (col >= st->leftChar + fc)
            st->leftChar = col - fc + 1;
    }
    UpdateScrollbars(hwnd, st);
}

static void InvalidateCaret(HWND hwnd, const EditorState *st)
{
    int vis = VisibleRows(hwnd, st);
    int row = RowOfOffset(hwnd, st, st->caret);
    if (row < st->topRow || row >= st->topRow + vis)
        return;
    int col = DispColAtOffset(st, st->caret);
    int baseDc = 0;
    if (st->wrap)
        baseDc = LineColOfRow(hwnd, st, row).second;
    int x = st->gutterW + (col - st->leftChar - baseDc) * st->charW;
    int y = (row - st->topRow) * st->lineH;
    RECT r = {x, y, x + 3, y + st->lineH};
    InvalidateRect(hwnd, &r, FALSE);
}

/* ------------------------------------------------------------------ */
/*  Notifications to the parent (main window)                          */
/* ------------------------------------------------------------------ */

static void NotifyChange(HWND hwnd)
{
    SendMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(IDC_EDITOR, EN_CHANGE), reinterpret_cast<LPARAM>(hwnd));
}

static void NotifySelChange(HWND hwnd)
{
    SendMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(IDC_EDITOR, EN_SELCHANGE), reinterpret_cast<LPARAM>(hwnd));
}

/* ------------------------------------------------------------------ */
/*  Editing primitives                                                 */
/* ------------------------------------------------------------------ */

static bool IsTypingChars(const std::wstring &s)
{
    for (wchar_t c : s)
        if (c < 32 || c == 127)
            return false;
    return true;
}

static void HideCompletion(HWND hwnd, EditorState *st)
{
    KillTimer(hwnd, 4);   // 取消还没落地的补全防抖
    if (st->popup)
    {
        DestroyWindow(st->popup);
        st->popup = nullptr;
    }
    st->compActive = false;
}

// Re-scan the whole document: refresh user symbols (used by completion) and
// call diagnostics (red lines + debounced popup for unknown functions /
// missing includes).
static void RefreshSemantic(HWND hwnd, EditorState *st)
{
    st->semDirty = false;
    st->diagLines.clear();
    st->diagMsgs.clear();
    st->userSyms.clear();
    // 超大文件不做全文语义扫描：那是输入卡顿的主因，几 MB 以上直接跳过，
    // 补全退化为静态候选表，语法高亮仍按可视行处理不受影响。
    if (st->text.size() > 4u * 1024u * 1024u)
    {
        st->candidatesDirty = true;
        return;
    }
    const LanguageDef *L = st->lang;
    if (L && L->id)
    {
        std::vector<Diag> diags;
        ScanSemantic(st->text, L->id, st->userSyms, diags, st->filePath);
        // 代码检查被关掉时：符号表照收（补全要用），但不再记问题行 / 提示。
        for (const Diag &d : diags)
        {
            if (!g_state.codeCheck)
                break;
            st->diagLines.push_back(d.line);
            std::wstring msg;
            if (d.kind == DiagKind::MissingInclude)
                msg = L"you need #include <" + d.header + L">  (调用 " + d.name + L")";
            else
                msg = L"unknown function: " + d.name;
            st->diagMsgs.push_back(msg);
        }
    }
    // Arm a debounced popup when a NEW set of errors appears (not on every keystroke).
    if (!st->diagMsgs.empty() && st->diagMsgs != st->lastPoppedDiags && !st->diagPopupArmed)
    {
        st->diagPopupArmed = true;
        SetTimer(hwnd, 2, 1200, nullptr);
    }
    else if (st->diagMsgs.empty())
    {
        st->diagPopupArmed = false;
    }
}

/* ------------------------------------------------------------------ */
/*  Bookmarks（书签，按文件路径存；F2 系列快捷键）                      */
/* ------------------------------------------------------------------ */

static std::map<std::wstring, std::vector<int>> g_bmk; // 1-based? no: 0-based line

static std::wstring BmkKey(const std::wstring &path)
{
    unsigned __int64 h = 1469598103934665603ULL;
    for (wchar_t c : path)
    {
        h ^= static_cast<unsigned __int64>(c);
        h *= 1099511628211ULL;
    }
    wchar_t buf[40] = {};
    swprintf(buf, 40, L"Bmk_%016llX", h);
    return buf;
}

static std::vector<int> &BmkOf(const std::wstring &path)
{
    auto it = g_bmk.find(path);
    if (it != g_bmk.end())
        return it->second;

    std::vector<int> v;
    std::wstring saved;
    if (StorageGetString(L"Software\\LegacyNotepad", BmkKey(path).c_str(), &saved) && !saved.empty())
    {
        size_t pos = 0;
        while (pos < saved.size())
        {
            size_t comma = saved.find(L',', pos);
            if (comma == std::wstring::npos)
                comma = saved.size();
            const std::wstring num = saved.substr(pos, comma - pos);
            if (!num.empty())
                v.push_back(_wtoi(num.c_str()));
            pos = comma + 1;
        }
    }
    return g_bmk[path] = v;
}

static void BmkSave(const std::wstring &path)
{
    const std::vector<int> &v = BmkOf(path);
    std::wstring s;
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (i)
            s += L",";
        s += std::to_wstring(v[i]);
    }
    StorageSetString(L"Software\\LegacyNotepad", BmkKey(path).c_str(), s);
}

/* ------------------------------------------------------------------ */

// 光标立刻显示，并把 500ms 的闪烁周期重新起算。打字时如果正好落在“灭”
// 的那一段里，看起来就像字打出来了、光标却没了，这是手感上最刺眼的缺陷之一。
static void ResetCaretBlink(HWND hwnd, EditorState *st)
{
    if (!st || !st->focus)
        return;
    st->caretVisible = true;
    SetTimer(hwnd, 1, 500, nullptr);
}

// 文本结构变过（撤销/重做/整篇替换）之后，折行表和最长行缓存都要重算，
// 否则行数没变时 EnsureWrap 会认为表还是最新的，续行起点全部错位。
static void InvalidateWrapTable(EditorState *st)
{
    st->wrapDirty = true;
    st->maxLineLenDirty = true;
}

static void DoInsert(HWND hwnd, EditorState *st, size_t start, size_t end, const std::wstring &repl)
{
    if (start > end)
        std::swap(start, end);
    if (start > st->text.size())
        start = st->text.size();
    if (end > st->text.size())
        end = st->text.size();

    if (!st->undo.empty())
    {
        UndoAction &last = st->undo.back();
        // 连续输入的字符合并成一笔撤销。若上一笔是「用首字符替换掉了选区」，
        // 也要继续并进去，这样整段输入只按一次 Ctrl+Z 就回到被替换前的原样。
        if (!last.inserted.empty() && last.start + last.inserted.size() == start &&
            IsTypingChars(repl) && IsTypingChars(last.inserted))
        {
            last.inserted += repl;
            st->redo.clear();
        }
        else
        {
            st->undo.push_back({start, end, st->text.substr(start, end - start), repl});
            st->redo.clear();
        }
    }
    else
    {
        st->undo.push_back({start, end, st->text.substr(start, end - start), repl});
        st->redo.clear();
    }

    // 编辑前先取“被改的那一行有多宽”，用来判断最长行缓存是否要标脏
    const int editedLineOldLen = st->wrap ? 0 : LineDispLen(st, LineOfOffset(st, start));
    const int fcBefore = st->wrap ? FitChars(hwnd, st) : 0;
    const bool wrapWasClean = st->wrap && !st->wrapDirty && st->wrapFC == fcBefore &&
                              static_cast<int>(st->wrapRows.size()) == LineCount(st);
    const int rowsBefore = TotalRows(hwnd, st); // 先把折行表弄干净，算得才准
    const int topBefore = st->topRow;

    LineSpliceInfo splice = SpliceLineIndex(st, start, end, repl);
    st->text.replace(start, end - start, repl);
    st->caret = start + repl.size();
    st->anchor = st->caret;
    st->hasSel = false;
    st->desiredCol = -1;
    // 撤销栈封顶：不封顶时长时间大段编辑会把整篇文本的历代副本都留着，
    // 内存一路涨到几百 MB（Scintilla 同样是有限长度）。
    if (st->undo.size() > 8192)
        st->undo.erase(st->undo.begin(), st->undo.begin() + 2048);

    // 最长行缓存：新行更长就立刻更新；只有“原来最长的行被改短”才需要重扫
    if (!st->wrap)
    {
        const int newLen = LineDispLen(st, splice.firstLine);
        if (newLen > st->maxLineLen)
            st->maxLineLen = newLen;
        if (editedLineOldLen >= st->maxLineLen && newLen < st->maxLineLen)
            st->maxLineLenDirty = true;
    }

    // 折行表：结构没变就只重算受影响的那几行（以前每次按键都整篇重排）
    PatchWrapRows(st, splice, fcBefore);
    (void)wrapWasClean;

    // Keep the completion candidate set fresh so identifiers typed in this
    // session appear as suggestions immediately (Dev-C++-style live completion).
    st->candidatesDirty = true;

    int changedLine = LineOfOffset(st, start);
    // 受影响的行一直算到替换文本的最后一行，之后才允许提前停手
    const int lastAffected = changedLine + static_cast<int>(splice.newLines) - 1;
    RecomputeLineStates(st, changedLine, lastAffected);
    // 语义扫描（全文符号 + 诊断）推迟到停手后再做：每次按键都扫一遍整篇
    // 文档是输入卡顿的头号原因。
    st->semDirty = true;
    SetTimer(hwnd, 3, 260, nullptr);
    ResetCaretBlink(hwnd, st);
    NotifyChange(hwnd);

    // 只失效被改到的那几行：整窗失效会让每次按键都重排整屏文字（一屏
    // 三十行就是三十次排版 + 上千次字形输出）。结构变化（行数/折行数变了）
    // 或者视图跟着滚动了，才退回整窗重画。
    const int rowsAfter = TotalRows(hwnd, st);
    const int lh = (std::max)(1, st->lineH);
    bool full = (rowsAfter != rowsBefore) || (st->topRow != topBefore);
    int rowA = RowOfLine(hwnd, st, changedLine);
    int rowB = rowsAfter;
    if (!full)
    {
        rowB = RowOfLine(hwnd, st, changedLine + static_cast<int>(splice.newLines));
        if (rowB <= rowA)
            rowB = rowA + 1;
        if (rowB > rowsAfter)
            rowB = rowsAfter;
    }
    if (full)
    {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    else
    {
        const int vis = VisibleRows(hwnd, st);
        int a = rowA;
        int b = rowB;
        if (a < st->topRow)
            a = st->topRow; // 改动完全在可视区上方：行数没变，屏幕不用动
        if (b > st->topRow + vis)
            b = st->topRow + vis;
        if (b > a)
        {
            RECT part = {0, (a - st->topRow) * lh, ClientWidth(hwnd),
                         (b - st->topRow) * lh};
            InvalidateRect(hwnd, &part, FALSE);
        }
    }
}

static void DeleteSelection(HWND hwnd, EditorState *st)
{
    if (!st->hasSel)
        return;
    size_t a = (std::min)(st->anchor, st->caret);
    size_t b = (std::max)(st->anchor, st->caret);
    DoInsert(hwnd, st, a, b, L"");
}

static size_t WordLeft(const EditorState *st, size_t pos)
{
    while (pos > 0 && !IsIdentifierChar(st->text[pos - 1]))
        --pos;
    while (pos > 0 && IsIdentifierChar(st->text[pos - 1]))
        --pos;
    return pos;
}

static size_t WordRight(const EditorState *st, size_t pos)
{
    size_t n = st->text.size();
    while (pos < n && !IsIdentifierChar(st->text[pos]))
        ++pos;
    while (pos < n && IsIdentifierChar(st->text[pos]))
        ++pos;
    return pos;
}

static void MoveCaretTo(HWND hwnd, EditorState *st, size_t pos, bool extend)
{
    if (pos > st->text.size())
        pos = st->text.size();
    st->caret = pos;
    st->desiredCol = -1;
    if (extend)
        st->hasSel = (st->anchor != st->caret);
    else
    {
        st->anchor = pos;
        st->hasSel = false;
    }
    HideCompletion(hwnd, st);
    EnsureCaretVisible(hwnd, st);
    ResetCaretBlink(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

/* ------------------------------------------------------------------ */
/*  Symbol auto pairing (enforced bracket completion)                  */
/* ------------------------------------------------------------------ */

static wchar_t MatchingCloser(wchar_t open)
{
    switch (open)
    {
    case L'(': return L')';
    case L'[': return L']';
    case L'{': return L'}';
    case L'<': return L'>';
    case L'"': return L'"';   // 单双引号当括号处理：括号的两侧是同一种引号
    case L'\'': return L'\'';
    default:    return 0;
    }
}

// Pairing is offered in every source language; plain text and Markdown keep
// the raw typing behaviour of a notepad.
static bool PairEnabled(const EditorState *st)
{
    if (!st->lang || !st->lang->id)
        return false;
    const std::wstring id = st->lang->id;
    return id != L"text" && id != L"md";
}

// A partner is auto-inserted only when what follows the caret cannot belong to
// an identifier, is not the closing character itself and is not an opening
// quote, and never right after a backslash (escaped literal character).
static bool CanAutoPair(const EditorState *st, wchar_t closeC)
{
    if (st->hasSel)
        return true; // wrap the selection in the new pair
    if (st->caret > 0 && st->text[st->caret - 1] == L'\\')
        return false;
    if (st->caret >= st->text.size())
        return true;
    const wchar_t next = st->text[st->caret];
    if (next == closeC || IsIdentifierChar(next))
        return false;
    if (next == L'"' || next == L'\'')
        return false;
    return true;
}

static bool IsQuoteChar(wchar_t c)
{
    return c == L'"' || c == L'\'';
}

// 引号补全：后面已经是同一种引号就跳过去，否则成对插入。
static bool CanAutoPairQuote(const EditorState *st, wchar_t q)
{
    if (st->hasSel)
        return true;
    if (st->caret > 0 && st->text[st->caret - 1] == L'\\')
        return false;
    if (st->caret >= st->text.size())
        return true;
    return st->text[st->caret] != q;
}

// 结构体 / 类 / 枚举 / 联合体的花括号：右侧大括号后面要补一个分号，
// 其余花括号（函数体、if/for 块、裸语句块）保持原样不加分号。
// 大括号另起一行（Allman 风格）时，把上一行甚至继承列表一并纳入判断。
static void TrimRight(std::wstring &s)
{
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'\r'))
        s.pop_back();
}

static bool HasTypeKeyword(const std::wstring &text)
{
    static const wchar_t *const kTypes[] = { L"struct", L"class", L"enum", L"union", nullptr };
    size_t i = 0;
    while (i < text.size())
    {
        if (!IsIdentifierChar(text[i]))
        {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < text.size() && IsIdentifierChar(text[j]))
            ++j;
        const std::wstring w = text.substr(i, j - i);
        for (int k = 0; kTypes[k] != nullptr; ++k)
        {
            if (w == kTypes[k])
                return true;
        }
        i = j;
    }
    return false;
}

static bool StructBraceContext(const EditorState *st)
{
    const int line = LineOfOffset(st, st->caret);
    std::vector<std::wstring> segs;
    std::wstring cur = st->text.substr(LineStart(st, line), LineCol(st, st->caret));
    TrimRight(cur);
    segs.push_back(cur);

    // 当前行只有缩进（"{" 独占一行）时向上收集：继承列表以 , / : 结尾、
    // 遇到 ) 或 ; 结尾的行说明是函数体或语句块，就此打住。
    for (int up = 1; segs[0].empty() && up <= 4 && line - up >= 0; ++up)
    {
        std::wstring t = LineContent(st, line - up);
        TrimRight(t);
        if (t.empty())
            continue;
        const wchar_t tail = t.back();
        segs.push_back(t);
        if (tail != L',' && tail != L':')
            break;
    }

    // 最近的非空行以 ) 或 ; 结尾 → 函数体 / 语句块，不加分号
    const std::wstring *nearest = nullptr;
    for (size_t s = 0; s < segs.size(); ++s)
    {
        if (!segs[s].empty())
        {
            nearest = &segs[s];
            break;
        }
    }
    if (nearest == nullptr)
        return false;
    if (nearest->back() == L')' || nearest->back() == L';')
        return false;

    for (size_t s = 0; s < segs.size(); ++s)
    {
        if (HasTypeKeyword(segs[s]))
            return true;
    }
    return false;
}

// 插入 "{};" 并把光标放在两个大括号之间：随后按 Enter 仍会拆成
// "{" / 缩进空行 / "}" 三行，分号留在右大括号后面。
static void InsertStructBrace(HWND hwnd, EditorState *st)
{
    const size_t at = st->caret;
    DoInsert(hwnd, st, at, at, L"{};");
    st->caret = at + 1;
    st->anchor = st->caret;
    st->hasSel = false;
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

// 找出包围当前光标位置的那个 "{" 所在的行号（用于判断「是不是在类体 /
// switch 里」，并据此算标签的缩进）。找不到未配对的开括号时返回 -1。
static int EnclosingBlockLine(const EditorState *st)
{
    int depth = 0;
    size_t p = st->caret;
    while (p > 0)
    {
        --p;
        const wchar_t c = st->text[p];
        if (c == L'}')
        {
            ++depth;
            continue;
        }
        if (c != L'{')
            continue;
        if (depth > 0)
        {
            --depth;
            continue;
        }
        return LineOfOffset(st, p);
    }
    return -1;
}

// 该 "{" 所在的上下文行：形如 "class Foo" 时继续向上把继承列表一起纳入。
static std::wstring EnclosingBlockHead(const EditorState *st, int braceLine)
{
    if (braceLine < 0)
        return std::wstring();
    std::wstring t = LineContent(st, braceLine);
    TrimRight(t);
    int line = braceLine;
    while (!t.empty() && (t.back() == L':' || t.back() == L',') && line > 0)
    {
        --line;
        std::wstring up = LineContent(st, line);
        TrimRight(up);
        if (up.empty())
            break;
        t = up + L" " + t;
    }
    return t;
}

/*  语法的强制补全：在代码语言里打完关键字再敲空格，直接带出结构骨架。
    if / for / while / switch / catch      →  kw () {\n     \n}
    do / try / namespace                   →  kw {\n     \n}
    public / private / protected / default →  kw: 换行并保持缩进
    （访问说明符只在类体里展开，default 只在 switch 里展开）          */
enum SynKind
{
    SYN_PARENS, // kw () { … }
    SYN_BLOCK,  // kw { … }
    SYN_LABEL   // kw: 换行缩进
};

struct SynBlock
{
    const wchar_t *kw;
    SynKind kind;
};

static const SynBlock kSynBlocks[] = {
    { L"if", SYN_PARENS },      { L"for", SYN_PARENS },     { L"while", SYN_PARENS },
    { L"switch", SYN_PARENS },  { L"catch", SYN_PARENS },
    { L"do", SYN_BLOCK },       { L"try", SYN_BLOCK },      { L"namespace", SYN_BLOCK },
    { L"public", SYN_LABEL },   { L"private", SYN_LABEL },  { L"protected", SYN_LABEL },
    { L"default", SYN_LABEL },
    { nullptr, SYN_PARENS }
};

static bool ExpandSyntaxBlock(HWND hwnd, EditorState *st)
{
    if (!PairEnabled(st))
        return false;
    size_t i = st->caret;
    while (i > 0 && IsIdentifierChar(st->text[i - 1]))
        --i;
    if (i == st->caret)
        return false;
    const std::wstring word = st->text.substr(i, st->caret - i);

    const SynBlock *hit = nullptr;
    for (int k = 0; kSynBlocks[k].kw != nullptr; ++k)
    {
        if (word == kSynBlocks[k].kw)
        {
            hit = &kSynBlocks[k];
            break;
        }
    }
    if (!hit)
        return false;

    // `using namespace std;` 里的 namespace 是 using 指令，不是命名空间定义：
    // 它后面不需要大括号，别补骨架（否则一条 using 会被拆成三段）。
    if (word == L"namespace")
    {
        size_t q = i;
        while (q > 0 && (st->text[q - 1] == L' ' || st->text[q - 1] == L'\t'))
            --q;
        const size_t e = q;
        while (q > 0 && IsIdentifierChar(st->text[q - 1]))
            --q;
        if (e > q && st->text.substr(q, e - q) == L"using")
            return false;
    }
    int braceLine = -1;
    if (hit->kind == SYN_LABEL)
    {
        braceLine = EnclosingBlockLine(st);
        const std::wstring ctx = EnclosingBlockHead(st, braceLine);
        if (ctx.empty())
            return false;
        if (word == L"default")
        {
            // default: 只属于 switch
            if (ctx.find(L"switch") == std::wstring::npos)
                return false;
        }
        else if (!HasTypeKeyword(ctx))
        {
            // public / private / protected 只属于类体
            return false;
        }

        // 标签整行重排：把「本行缩进 + 关键字」换成「类/switch 缩进 + 一级 +
        // 关键字:」，下一行缩进再深一级。这样 public: 与 default: 总是落在
        // 该在位置，不依赖当时光标前的缩进是否规整。
        const std::wstring bline = LineContent(st, braceLine);
        size_t q = 0;
        while (q < bline.size() && (bline[q] == L' ' || bline[q] == L'\t'))
            ++q;
        const std::wstring labelIndent = bline.substr(0, q) + L"    ";
        const std::wstring bodyIndent = labelIndent + L"    ";
        const size_t ls = LineStart(st, LineOfOffset(st, st->caret));
        const size_t at = st->caret;
        const std::wstring repl = labelIndent + word + L":\n" + bodyIndent;
        DoInsert(hwnd, st, ls, at, repl);
        st->caret = ls + repl.size();
        st->anchor = st->caret;
        st->hasSel = false;
        EnsureCaretVisible(hwnd, st);
        NotifySelChange(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return true;
    }

    // 行首缩进
    const int line = LineOfOffset(st, st->caret);
    const std::wstring head = LineContent(st, line);
    size_t p = 0;
    while (p < head.size() && (head[p] == L' ' || head[p] == L'\t'))
        ++p;
    const std::wstring indent = head.substr(0, p);
    const std::wstring inner = indent + L"    ";

    std::wstring ins;
    size_t caretOff = 0;
    if (hit->kind == SYN_PARENS)
    {
        ins = L" () {\n" + inner + L"\n" + indent + L"}";
        caretOff = 2; // 落在 ( 和 ) 之间
    }
    else
    {
        ins = L" {\n" + inner + L"\n" + indent + L"}";
        caretOff = 3; // 落在 { 之后
    }

    const size_t at = st->caret;
    DoInsert(hwnd, st, at, at, ins);
    st->caret = at + caretOff;
    st->anchor = st->caret;
    st->hasSel = false;
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

// "<" is treated as a template bracket only on a line that carries a '#'
// (e.g. #include <vector>) or that already mentions an STL container, so a
// plain "a < b" comparison is never turned into "a <> b".
static bool AnglePairContext(const EditorState *st)
{
    if (!st->lang || !st->lang->id)
        return false;
    const std::wstring id = st->lang->id;
    if (id != L"cpp" && id != L"c" && id != L"cs" && id != L"objc" && id != L"java" &&
        id != L"ts" && id != L"rust")
        return false;

    const int line = LineOfOffset(st, st->caret);
    const std::wstring prefix =
        st->text.substr(LineStart(st, line), LineCol(st, st->caret));
    if (prefix.find(L'#') != std::wstring::npos)
        return true;
    // "template<" 也是模板语法，< 在这里同样成对出现
    if (prefix.find(L"template") != std::wstring::npos)
        return true;

    static const wchar_t *const kStlNames[] = {
        L"vector", L"map", L"set", L"list", L"deque", L"queue", L"stack", L"array",
        L"string", L"wstring", L"pair", L"tuple", L"optional", L"variant", L"function",
        L"bitset", L"unordered_map", L"unordered_set", L"multimap", L"multiset",
        L"priority_queue", L"shared_ptr", L"unique_ptr", L"weak_ptr", L"span",
        L"string_view", L"forward_list", L"valarray", L"complex", L"allocator",
        L"iterator", L"std", nullptr
    };

    size_t i = 0;
    while (i < prefix.size())
    {
        if (!IsIdentifierChar(prefix[i]))
        {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < prefix.size() && IsIdentifierChar(prefix[j]))
            ++j;
        const std::wstring word = prefix.substr(i, j - i);
        for (int k = 0; kStlNames[k] != nullptr; ++k)
        {
            if (word == kStlNames[k])
                return true;
        }
        i = j;
    }
    return false;
}

// Insert the pair and leave the caret between the two characters; with a
// selection the pair wraps the selected text and keeps it selected.
static void InsertPair(HWND hwnd, EditorState *st, wchar_t open)
{
    const wchar_t closeC = MatchingCloser(open);
    if (closeC == 0)
        return;

    if (st->hasSel)
    {
        const size_t a = (std::min)(st->anchor, st->caret);
        const size_t b = (std::max)(st->anchor, st->caret);
        const std::wstring inner = st->text.substr(a, b - a);
        DoInsert(hwnd, st, a, b,
                 std::wstring(1, open) + inner + std::wstring(1, closeC));
        st->anchor = a + 1;
        st->caret = a + 1 + inner.size();
        st->hasSel = (st->caret != st->anchor);
    }
    else
    {
        const size_t at = st->caret;
        DoInsert(hwnd, st, at, at,
                 std::wstring(1, open) + std::wstring(1, closeC));
        st->caret = at + 1;
        st->anchor = st->caret;
        st->hasSel = false;
    }
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

static void MoveVertical(HWND hwnd, EditorState *st, int deltaRows, bool extend)
{
    // 记住想保持的显示列（goal column）：连续上下移动穿过短行时不会“粘”
    // 在行尾回不来。这是 Scintilla 的 xOffset、VSCode 的 goalColumn 的同一件事。
    int goal = st->desiredCol >= 0 ? st->desiredCol : DispColAtOffset(st, st->caret);
    if (goal < 0)
        goal = 0;

    // 一律按“视觉行”移动：开了自动换行时，一个逻辑行可能占好几行，
    // 按逻辑行跳会一下窜过整块（旧实现就是这样，按一下 Down 跑五行的感觉）。
    const int total = (std::max)(1, TotalRows(hwnd, st));
    const int row = RowOfOffset(hwnd, st, st->caret);
    int nrow = row + deltaRows;
    nrow = (std::max)(0, (std::min)(nrow, total - 1));

    int col = goal;
    if (st->wrap)
    {
        // OffsetAt 的列参数是相对该视觉行起点的，要减掉续行行首的显示列。
        col = (std::max)(0, goal - LineColOfRow(hwnd, st, nrow).second);
    }
    size_t newPos = OffsetAt(hwnd, st, nrow, col);
    MoveCaretTo(hwnd, st, newPos, extend);
    st->desiredCol = goal;
}

/* ------------------------------------------------------------------ */
/*  Clipboard                                                          */
/* ------------------------------------------------------------------ */

static std::wstring SelectionText(const EditorState *st)
{
    if (!st->hasSel)
        return L"";
    size_t a = (std::min)(st->anchor, st->caret);
    size_t b = (std::max)(st->anchor, st->caret);
    return st->text.substr(a, b - a);
}

static void DoCopy(HWND hwnd, const EditorState *st)
{
    std::wstring sel = SelectionText(st);
    if (sel.empty())
        return;
    clip::WriteText(hwnd, sel);
}

static void DoPaste(HWND hwnd, EditorState *st)
{
    std::wstring s;
    if (!clip::ReadText(hwnd, s))
        return;
    size_t a = st->hasSel ? (std::min)(st->anchor, st->caret) : st->caret;
    size_t b = st->hasSel ? (std::max)(st->anchor, st->caret) : st->caret;
    DoInsert(hwnd, st, a, b, s);
}

static void DoCut(HWND hwnd, EditorState *st)
{
    DoCopy(hwnd, st);
    DeleteSelection(hwnd, st);
}

/* ------------------------------------------------------------------ */
/*  Code completion                                                    */
/* ------------------------------------------------------------------ */

static void BuildCandidates(EditorState *st)
{
    std::set<std::wstring> seen;
    st->candidates.clear();
    if (st->text.size() > 4u * 1024u * 1024u)
    {
        st->candidatesDirty = false;
        st->lastBuildLen = st->text.size();
        return;
    }
    const LanguageDef *L = st->lang;

    // 1. User-defined symbols (functions / classes / structs / variables /
    //    enums / macros / modules) scanned from the whole document and from
    //    the user's local headers. System-header symbols (src==1) are kept
    //    only for diagnostics, not completion (too noisy; std functions are
    //    covered by the preset table below).
    for (const UserSym &s : st->userSyms)
    {
        if (s.src == 1)
            continue;
        std::wstring tag = L"u";
        tag += s.tag;
        if (seen.insert(s.name).second)
            st->candidates.push_back({s.name, tag});
    }
    // 2. Preset library functions (with their header requirement for checks).
    if (L && L->id)
    {
        size_t pc = 0;
        const PresetFunc *presets = PresetsFor(L->id, pc);
        for (size_t i = 0; i < pc; ++i)
            if (seen.insert(presets[i].name).second)
                st->candidates.push_back({presets[i].name, L"F"});
    }
    // 2b. Preset variables / constants (typed prefix from the tag field).
    if (L && L->id)
    {
        size_t vc = 0;
        const PresetVar *vars = PresetVarsFor(L->id, vc);
        for (size_t i = 0; i < vc; ++i)
        {
            std::wstring tag(1, vars[i].tag);
            if (seen.insert(vars[i].name).second)
                st->candidates.push_back({vars[i].name, tag});
        }
    }
    // 3. Language keywords / built-in types / literals.
    if (L)
    {
        for (const wchar_t *const *p = L->keywords; p && *p; ++p)
            if (seen.insert(*p).second)
                st->candidates.push_back({*p, L"K"});
        for (const wchar_t *const *p = L->types; p && *p; ++p)
            if (seen.insert(*p).second)
                st->candidates.push_back({*p, L"C"});
        for (const wchar_t *const *p = L->literals; p && *p; ++p)
            if (seen.insert(*p).second)
                st->candidates.push_back({*p, L"L"});
    }
    // 4. Any other identifier in the document (>=2 chars) -> user variable guess.
    //    大文件不再整篇扫：整篇扫一遍 2 MB 的文本要 100 ms 上下，停手 60 ms
    //    后弹一次补全就卡一下，比补全本身还慢。这里改成只扫光标附近的一段
    //    （局部变量基本都在附近），并给标识符总数封顶。
    const size_t kWindow = 256u * 1024u;
    size_t from = 0;
    size_t to = st->text.size();
    if (to > kWindow * 2)
    {
        from = (st->caret > kWindow) ? st->caret - kWindow : 0;
        to = (std::min)(st->text.size(), from + kWindow * 2);
    }
    size_t i = from;
    const size_t n = to;
    int found = 0;
    while (i < n)
    {
        if (IsIdentifierStart(st->text[i]))
        {
            size_t j = i;
            while (j < n && IsIdentifierChar(st->text[j]))
                ++j;
            if (j - i >= 2)
            {
                std::wstring w = st->text.substr(i, j - i);
                if (seen.insert(w).second)
                {
                    st->candidates.push_back({w, L"uV"});
                    if (++found > 4000)
                        break;
                }
            }
            i = j;
        }
        else
            ++i;
    }
    if (st->candidates.size() > 2000)
        st->candidates.resize(2000);
    st->candidatesDirty = false;
    st->lastBuildLen = st->text.size();
}

static void FilterMatches(EditorState *st, const std::wstring &prefix)
{
    st->matches.clear();
    for (const auto &c : st->candidates)
    {
        if (prefix.size() <= c.name.size() &&
            std::equal(prefix.begin(), prefix.end(), c.name.begin(),
                       [](wchar_t x, wchar_t y) { return towlower(x) == towlower(y); }))
            st->matches.push_back(c);
    }
    std::stable_sort(st->matches.begin(), st->matches.end(),
                     [&](const CompItem &a, const CompItem &b)
                     {
                         // Best-match ranking: exact-case prefix first, then shorter,
                         // then case-insensitive alphabetical.
                         bool ea = (a.name.size() >= prefix.size() &&
                                    a.name.compare(0, prefix.size(), prefix) == 0);
                         bool eb = (b.name.size() >= prefix.size() &&
                                    b.name.compare(0, prefix.size(), prefix) == 0);
                         if (ea != eb)
                             return ea;
                         if (a.name.size() != b.name.size())
                             return a.name.size() < b.name.size();
                         return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
                     });
    st->compSel = 0;
    st->compTop = 0;
}

static void UpdateCompTop(EditorState *st)
{
    int n = static_cast<int>(st->matches.size());
    if (n <= 3)
    {
        st->compTop = 0;
        return;
    }
    int want = st->compSel - 1; // keep the selection in the middle visible row
    if (want < 0)
        want = 0;
    if (want > n - 3)
        want = n - 3;
    st->compTop = want;
}

static void ShowCompletion(HWND hwnd, EditorState *st)
{
    if (st->matches.empty())
    {
        HideCompletion(hwnd, st);
        return;
    }
    if (!st->popup)
    {
        st->popup = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED,
                                    kCompletionClass, L"", WS_POPUP, 0, 0, 80, 40,
                                    GetParent(hwnd), nullptr, GetModuleHandleW(nullptr), nullptr);
        if (st->popup)
        {
            SetWindowLongPtrW(st->popup, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(hwnd));
            // Semi-transparent popup list.
            SetLayeredWindowAttributes(st->popup, 0, 200, LWA_ALPHA);
        }
    }
    if (!st->popup)
        return;

    int itemH = (std::max)(12, st->lineH);
    size_t shown = (std::min)(st->matches.size(), static_cast<size_t>(3));
    if (shown < 1)
        shown = 1;
    UpdateCompTop(st);

    int row = RowOfOffset(hwnd, st, st->caret);
    int col = DispColAtOffset(st, st->caret);
    int baseDc = 0;
    if (st->wrap)
        baseDc = LineColOfRow(hwnd, st, row).second;
    int px = st->gutterW + (col - st->leftChar - baseDc) * st->charW;
    int py = (row - st->topRow) * st->lineH + st->lineH;
    POINT pt = {px, py};
    ClientToScreen(hwnd, &pt);

    int maxW = 0;
    for (const auto &m : st->matches)
    {
        int w = static_cast<int>(m.tag.size()) + 1; // tag + separating space (tags are ASCII)
        w += DispWidth(m.name, m.name.size());
        maxW = (std::max)(maxW, w);
    }
    int popupW = (std::max)(96, (std::min)(360, maxW * st->charW + 24));
    int popupH = static_cast<int>(shown) * itemH + 4;

    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (GetMonitorInfoW(hm, &mi))
    {
        RECT wa = mi.rcWork;
        if (pt.y + popupH > wa.bottom)
            pt.y -= popupH + st->lineH;
        if (pt.x + popupW > wa.right)
            pt.x = wa.right - popupW;
        if (pt.x < wa.left)
            pt.x = wa.left;
        if (pt.y < wa.top)
            pt.y = wa.top;
    }
    SetWindowPos(st->popup, HWND_TOPMOST, pt.x, pt.y, popupW, popupH, SWP_NOACTIVATE);
    ShowWindow(st->popup, SW_SHOWNA);
    InvalidateRect(st->popup, nullptr, TRUE);
}

static void TriggerCompletion(HWND hwnd, EditorState *st, bool force)
{
    size_t ws = st->caret;
    while (ws > 0 && IsIdentifierChar(st->text[ws - 1]))
        --ws;
    st->compWordStart = ws;

    if (st->candidatesDirty || st->text.size() > st->lastBuildLen + 512)
    {
        // 候选表依赖整篇符号表；有未落地的语义扫描就先补上（触发补全才做）。
        if (st->semDirty)
            RefreshSemantic(hwnd, st);
        BuildCandidates(st);
    }

    std::wstring prefix = st->text.substr(ws, st->caret - ws);

    // 光标前还没有正在输入的词（刚敲完空格 / 括号 / 标点）时不该弹窗：那时
    // 候选表会和屏幕上这个位置毫无关系，看着像是“自动补全乱弹”。
    if (prefix.empty() && !force)
    {
        st->compActive = false;
        HideCompletion(hwnd, st);
        return;
    }

    FilterMatches(st, prefix);

    // 打完的这个词本身就已经是唯一候选 —— 没有可补的内容，不弹窗。
    if (!prefix.empty() && !st->matches.empty())
    {
        bool anyLonger = false;
        for (const auto &m : st->matches)
        {
            if (m.name.size() > prefix.size())
            {
                anyLonger = true;
                break;
            }
        }
        if (!anyLonger)
            st->matches.clear();
    }

    if (!st->matches.empty() || (force && !prefix.empty()))
    {
        st->compActive = true;
        ShowCompletion(hwnd, st);
    }
    else
    {
        st->compActive = false;
        HideCompletion(hwnd, st);
    }
}

static void AcceptCompletion(HWND hwnd, EditorState *st, size_t index)
{
    if (!st->compActive || index >= st->matches.size())
    {
        HideCompletion(hwnd, st);
        return;
    }
    std::wstring word = st->matches[index].name;
    size_t ws = (std::min)(st->compWordStart, st->text.size());
    HideCompletion(hwnd, st);
    DoInsert(hwnd, st, ws, st->caret, word);
    EnsureCaretVisible(hwnd, st);
    InvalidateRect(hwnd, nullptr, FALSE);
}

LRESULT CALLBACK CompletionWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    HWND editor = reinterpret_cast<HWND>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    EditorState *st = editor ? GetState(editor) : nullptr;
    if (!st)
        return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg)
    {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        COLORREF bg = IsDarkMode() ? RGB(37, 37, 38) : RGB(240, 240, 240);
        COLORREF fg = IsDarkMode() ? RGB(220, 220, 220) : RGB(0, 0, 0);
        COLORREF selBg = IsDarkMode() ? RGB(51, 110, 158) : RGB(150, 190, 240);
        COLORREF selFg = IsDarkMode() ? RGB(255, 255, 255) : RGB(0, 0, 0);

        HBRUSH hb = CreateSolidBrush(bg);
        FillRect(dc, &rc, hb);
        DeleteObject(hb);

        HFONT use = st->font ? st->font : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        HFONT old = reinterpret_cast<HFONT>(SelectObject(dc, use));
        SetBkMode(dc, TRANSPARENT);

        int itemH = (std::max)(12, st->lineH);
        int shown = (std::min)(static_cast<int>(st->matches.size()), 3);
        int top = st->compTop;
        for (int i = 0; i < shown; ++i)
        {
            int mi = top + i;
            RECT it = {2, i * itemH + 2, rc.right - 2, (i + 1) * itemH + 2};
            if (mi == st->compSel)
            {
                HBRUSH sh = CreateSolidBrush(selBg);
                FillRect(dc, &it, sh);
                DeleteObject(sh);
                SetTextColor(dc, selFg);
            }
            else
                SetTextColor(dc, fg);
            const CompItem &ci = st->matches[mi];
            std::wstring tagLine = ci.tag + L" ";
            SIZE szTag = {};
            GetTextExtentPoint32W(dc, tagLine.c_str(), static_cast<int>(tagLine.size()), &szTag);
            // Type prefix in a muted color, then the name.
            RECT tr = it;
            tr.left += 4;
            SetTextColor(dc, mi == st->compSel ? selFg : (IsDarkMode() ? RGB(150, 150, 150) : RGB(120, 120, 120)));
            DrawTextW(dc, tagLine.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
            tr.left += szTag.cx;
            SetTextColor(dc, mi == st->compSel ? selFg : fg);
            DrawTextW(dc, ci.name.c_str(), -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        }
        // "more items below" indicator when the list is scrollable
        if (static_cast<int>(st->matches.size()) > top + shown)
        {
            RECT mr = {rc.left, rc.bottom - 9, rc.right, rc.bottom};
            SetTextColor(dc, RGB(130, 130, 130));
            DrawTextW(dc, L"\u25BC", -1, &mr, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        }
        SelectObject(dc, old);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:
    {
        int itemH = (std::max)(12, st->lineH);
        int y = GET_Y_LPARAM(lParam);
        int row = (y - 2) / itemH;
        int idx = st->compTop + row;
        if (idx < 0)
            idx = 0;
        if (idx >= static_cast<int>(st->matches.size()))
            idx = static_cast<int>(st->matches.size()) - 1;
        if (idx != st->compSel)
        {
            st->compSel = idx;
            UpdateCompTop(st);
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        return 0;
    }
    case WM_LBUTTONUP:
    {
        int itemH = (std::max)(12, st->lineH);
        int y = GET_Y_LPARAM(lParam);
        int row = (y - 2) / itemH;
        int idx = st->compTop + row;
        if (idx >= 0 && idx < static_cast<int>(st->matches.size()))
        {
            st->compSel = idx;
            AcceptCompletion(editor, st, static_cast<size_t>(idx));
        }
        else
            HideCompletion(editor, st);
        return 0;
    }
    case WM_LBUTTONDOWN:
        return 0;
    case WM_MOUSEWHEEL:
    {
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        int step = (delta < 0) ? 1 : -1;
        int n = static_cast<int>(st->matches.size());
        st->compSel += step;
        if (st->compSel < 0)
            st->compSel = 0;
        if (st->compSel >= n)
            st->compSel = (n > 0) ? n - 1 : 0;
        UpdateCompTop(st);
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ------------------------------------------------------------------ */
/*  Public API                                                         */
/* ------------------------------------------------------------------ */

std::wstring CE_GetText(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    return st ? st->text : L"";
}

void CE_SetText(HWND hwnd, const std::wstring &text)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    std::wstring norm;
    norm.reserve(text.size());
    for (wchar_t c : text)
        if (c != L'\r')
            norm += c;
    st->text = norm;
    InvalidateLineIndex(st);
    st->lineState.clear();      // 整篇换文本，块状态必须从第 0 行重算
    st->maxLineLenDirty = true;
    st->wrapDirty = true;
    st->caret = 0;
    st->anchor = 0;
    st->hasSel = false;
    st->topRow = 0;
    st->leftChar = 0;
    st->undo.clear();
    st->redo.clear();
    st->candidatesDirty = true;
    st->lastBuildLen = 0;
    RecomputeMetrics(hwnd, st);
    RecomputeLineStates(st, 0);
    RefreshSemantic(hwnd, st);
    UpdateScrollbars(hwnd, st);
    InvalidateRect(hwnd, nullptr, TRUE);
}

void CE_GetSelection(HWND hwnd, DWORD *start, DWORD *end)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    if (start)
        *start = static_cast<DWORD>((std::min)(st->anchor, st->caret));
    if (end)
        *end = static_cast<DWORD>((std::max)(st->anchor, st->caret));
}

void CE_SetSelection(HWND hwnd, DWORD start, DWORD end)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    if (end == static_cast<DWORD>(-1))
        end = static_cast<DWORD>(st->text.size());
    if (start > st->text.size())
        start = static_cast<DWORD>(st->text.size());
    if (end > st->text.size())
        end = static_cast<DWORD>(st->text.size());
    st->anchor = start;
    st->caret = end;
    st->hasSel = (start != end);
    HideCompletion(hwnd, st);
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CE_ReplaceSelection(HWND hwnd, const wchar_t *text)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    if (!text)
        text = L"";
    size_t a = st->hasSel ? (std::min)(st->anchor, st->caret) : st->caret;
    size_t b = st->hasSel ? (std::max)(st->anchor, st->caret) : st->caret;
    HideCompletion(hwnd, st);
    DoInsert(hwnd, st, a, b, text);
}

int CE_LineFromChar(HWND hwnd, DWORD pos)
{
    EditorState *st = GetState(hwnd);
    return st ? LineOfOffset(st, pos) : 0;
}

int CE_LineIndex(HWND hwnd, int line)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return -1;
    if (line < 0 || line >= LineCount(st))
        return -1;
    return static_cast<int>(LineStart(st, line));
}

void CE_ScrollCaret(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    EnsureCaretVisible(hwnd, st);
    InvalidateRect(hwnd, nullptr, FALSE);
}

std::pair<int, int> CE_GetCursor(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return {1, 1};
    // Column is reported in display columns (CJK char = 2 columns) so the
    // status bar matches what the user sees.
    return {LineOfOffset(st, st->caret) + 1, DispColAtOffset(st, st->caret) + 1};
}

void CE_Undo(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st || st->undo.empty())
        return;
    UndoAction a = st->undo.back();
    st->undo.pop_back();
    InvalidateLineIndex(st);
    st->text.replace(a.start, a.inserted.size(), a.removed);
    InvalidateLineIndex(st);
    st->caret = a.start;
    st->anchor = a.start;
    st->hasSel = false;
    st->desiredCol = -1;
    st->redo.push_back(a);
    HideCompletion(hwnd, st);
    st->candidatesDirty = true;
    InvalidateWrapTable(st);
    const int line = LineOfOffset(st, a.start);
    // 被恢复的文本可能带换行，后面那几行的分词状态也变了，不能提前停手。
    const int lastAffected =
        line + static_cast<int>(std::count(a.removed.begin(), a.removed.end(), L'\n'));
    RecomputeLineStates(st, line, lastAffected);
    // 整篇语义扫描推迟到停手后再跑：撤销时同步扫一遍几 MB 的文档会明显卡住。
    if (!st->semDirty)
    {
        st->semDirty = true;
        SetTimer(hwnd, 3, 160, nullptr);
    }
    UpdateScrollbars(hwnd, st);
    ResetCaretBlink(hwnd, st);
    NotifyChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CE_Redo(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st || st->redo.empty())
        return;
    UndoAction a = st->redo.back();
    st->redo.pop_back();
    InvalidateLineIndex(st);
    st->text.replace(a.start, a.removed.size(), a.inserted);
    InvalidateLineIndex(st);
    st->caret = a.start + a.inserted.size();
    st->anchor = st->caret;
    st->hasSel = false;
    st->desiredCol = -1;
    st->undo.push_back(a);
    HideCompletion(hwnd, st);
    st->candidatesDirty = true;
    InvalidateWrapTable(st);
    const int line = LineOfOffset(st, a.start);
    const int lastAffected =
        line + static_cast<int>(std::count(a.inserted.begin(), a.inserted.end(), L'\n'));
    RecomputeLineStates(st, line, lastAffected);
    if (!st->semDirty)
    {
        st->semDirty = true;
        SetTimer(hwnd, 3, 160, nullptr);
    }
    UpdateScrollbars(hwnd, st);
    ResetCaretBlink(hwnd, st);
    NotifyChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

bool CE_CanUndo(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    return st && !st->undo.empty();
}

void CE_SelectAll(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    st->anchor = 0;
    st->caret = st->text.size();
    st->hasSel = !st->text.empty();
    HideCompletion(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CE_InsertAtCaret(HWND hwnd, const std::wstring &s)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    size_t a = st->hasSel ? (std::min)(st->anchor, st->caret) : st->caret;
    size_t b = st->hasSel ? (std::max)(st->anchor, st->caret) : st->caret;
    HideCompletion(hwnd, st);
    DoInsert(hwnd, st, a, b, s);
}

void CE_SetFont(HWND hwnd, HFONT font)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    st->font = font;
    RecomputeMetrics(hwnd, st);
    UpdateScrollbars(hwnd, st);
    InvalidateRect(hwnd, nullptr, TRUE);
}

void CE_SetWordWrap(HWND hwnd, bool wrap)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    st->wrap = wrap;
    st->wrapDirty = true;
    if (wrap)
        st->leftChar = 0;
    RecomputeGutter(st);   // 折行时行号栏要多留一列画 ┌ │ └
    UpdateScrollbars(hwnd, st);
    InvalidateRect(hwnd, nullptr, TRUE);
}

bool CE_GetWordWrap(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    return st ? st->wrap : false;
}

bool CE_WhitespaceVisible(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    return st ? st->showWs : false;
}


void CE_Refresh(HWND hwnd)
{
    InvalidateRect(hwnd, nullptr, TRUE);
}

// 「编译 → 代码检查」开关切换后同步编辑器：关掉时立刻抹掉红线和待弹的提示，
// 重新打开时重扫一遍把问题标回来。
void CE_SetCodeCheck(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    if (!g_state.codeCheck)
    {
        st->diagLines.clear();
        st->diagMsgs.clear();
        st->diagPopupArmed = false;
        st->lastPoppedDiags.clear();
        KillTimer(hwnd, 2);
    }
    else
    {
        RefreshSemantic(hwnd, st);
    }
    InvalidateRect(hwnd, nullptr, TRUE);
}

void CE_SetLanguage(HWND hwnd, const LanguageDef *lang)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    st->lang = lang;
    st->candidatesDirty = true;
    st->lastBuildLen = 0;
    RecomputeLineStates(st, 0);
    RefreshSemantic(hwnd, st);
    InvalidateRect(hwnd, nullptr, TRUE);
}

void CE_SetFilePath(HWND hwnd, const std::wstring &path)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    if (st->filePath != path)
    {
        st->filePath = path;
        RefreshSemantic(hwnd, st); // pick up local-header symbols for the new dir
        InvalidateRect(hwnd, nullptr, TRUE);
    }
}

int CE_CaretLine(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    return st ? LineOfOffset(st, st->caret) : -1;
}

void CE_ToggleBookmark(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    std::vector<int> &v = BmkOf(st->filePath);
    const int line = LineOfOffset(st, st->caret);
    auto it = std::find(v.begin(), v.end(), line);
    if (it != v.end())
        v.erase(it);
    else
        v.push_back(line);
    std::sort(v.begin(), v.end());
    BmkSave(st->filePath);
    InvalidateRect(hwnd, nullptr, FALSE);
}

// 跳到下一个 / 上一个书签；没有书签时返回 false（菜单可据此提示）。
bool CE_NextBookmark(HWND hwnd, bool backward)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return false;
    const std::vector<int> &v = BmkOf(st->filePath);
    if (v.empty())
        return false;
    const int line = LineOfOffset(st, st->caret);
    int target = -1;
    if (!backward)
    {
        for (int l : v)
            if (l > line) { target = l; break; }
        if (target < 0)
            target = v.front();
    }
    else
    {
        for (int l : v)
            if (l < line) target = l;
        if (target < 0)
            target = v.back();
    }
    target = (std::max)(0, (std::min)(target, LineCount(st) - 1));
    st->caret = LineStart(st, target);
    st->anchor = st->caret;
    st->hasSel = false;
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

int CE_BookmarkCount(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    return st ? static_cast<int>(BmkOf(st->filePath).size()) : 0;
}

void CE_ClearFileBookmarks(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    BmkOf(st->filePath).clear();
    BmkSave(st->filePath);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CE_ClearAllBookmarks()
{
    for (auto &kv : g_bmk)
    {
        kv.second.clear();
        BmkSave(kv.first);
    }
}

// 注释 / 取消注释当前选中行（无选中则为当前行），使用当前语言的行注释符。
void CE_ToggleComment(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st || !st->lang || !st->lang->lineComment || !*st->lang->lineComment)
        return;
    const std::wstring tok = st->lang->lineComment;

    size_t a = st->caret, b = st->caret;
    if (st->hasSel)
    {
        a = (std::min)(st->anchor, st->caret);
        b = (std::max)(st->anchor, st->caret);
    }
    int l1 = LineOfOffset(st, a);
    int l2 = LineOfOffset(st, b);
    // 选区正好停在下一行行首时，那一行不该算进来
    if (b > a && l2 > l1 && b == LineStart(st, l2))
        --l2;

    bool allCommented = true;
    bool any = false;
    for (int l = l1; l <= l2; ++l)
    {
        const std::wstring content = LineContent(st, l);
        size_t k = 0;
        while (k < content.size() && (content[k] == L' ' || content[k] == L'\t'))
            ++k;
        if (k >= content.size())
            continue; // 空行不参与判断
        any = true;
        if (content.compare(k, tok.size(), tok) != 0)
            allCommented = false;
    }
    if (!any)
        return;

    // 自下而上改，前面的偏移量就不会被后面的编辑影响
    for (int l = l2; l >= l1; --l)
    {
        const std::wstring content = LineContent(st, l);
        size_t k = 0;
        while (k < content.size() && (content[k] == L' ' || content[k] == L'\t'))
            ++k;
        if (k >= content.size())
            continue;
        const size_t ls = LineStart(st, l);
        if (!allCommented)
        {
            DoInsert(hwnd, st, ls + k, ls + k, tok + L" ");
        }
        else
        {
            size_t del = tok.size();
            if (k + del < content.size() && content[k + del] == L' ')
                ++del;
            DoInsert(hwnd, st, ls + k, ls + k + del, L"");
        }
    }
    st->anchor = LineStart(st, (std::min)(l1, LineCount(st) - 1));
    st->caret = st->anchor;
    st->hasSel = true;
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

// 选中内容转大写 / 小写（无选中则转换整篇）。
void CE_ChangeCase(HWND hwnd, bool upper)
{
    EditorState *st = GetState(hwnd);
    if (!st || st->text.empty())
        return;
    size_t a = 0, b = st->text.size();
    if (st->hasSel)
    {
        a = (std::min)(st->anchor, st->caret);
        b = (std::max)(st->anchor, st->caret);
    }
    if (a >= b)
        return;
    std::wstring repl = st->text.substr(a, b - a);
    for (size_t i = 0; i < repl.size(); ++i)
        repl[i] = static_cast<wchar_t>(upper ? towupper(repl[i]) : towlower(repl[i]));
    if (repl == st->text.substr(a, b - a))
        return;
    DoInsert(hwnd, st, a, b, repl);
    st->anchor = a;
    st->caret = a + repl.size();
    st->hasSel = true;
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

/* ------------------------------------------------------------------ */
/*  行级编辑（缩进 / 排序 / 联行 / 格式化 / 块注释 …）                  */
/* ------------------------------------------------------------------ */

// 取「选中行」的字符范围：无选区时就是光标所在的那一行。
static void SelLineRange(const EditorState *st, int &l1, int &l2, size_t &a, size_t &b)
{
    const size_t s = st->hasSel ? (std::min)(st->anchor, st->caret) : st->caret;
    const size_t e = st->hasSel ? (std::max)(st->anchor, st->caret) : st->caret;
    l1 = LineOfOffset(st, s);
    l2 = LineOfOffset(st, e);
    if (e > s && l2 > l1 && e == LineStart(st, l2))
        --l2;
    l1 = (std::max)(0, (std::min)(l1, LineCount(st) - 1));
    l2 = (std::max)(l1, (std::min)(l2, LineCount(st) - 1));
    a = LineStart(st, l1);
    b = (l2 + 1 < LineCount(st)) ? LineStart(st, l2 + 1) : st->text.size();
}

// 把一段文本按行切开，行尾（\r\n / \n）单独记，重建时才不会把 CRLF 弄丢。
static void SplitRegion(const std::wstring &r, std::vector<std::wstring> &lines,
                        std::vector<std::wstring> &eols)
{
    lines.clear();
    eols.clear();
    size_t pos = 0;
    while (pos <= r.size())
    {
        const size_t nl = r.find(L'\n', pos);
        if (nl == std::wstring::npos)
        {
            lines.push_back(r.substr(pos));
            eols.push_back(std::wstring());
            break;
        }
        size_t end = nl;
        if (end > pos && r[end - 1] == L'\r')
        {
            lines.push_back(r.substr(pos, end - pos - 1));
            eols.push_back(L"\r\n");
        }
        else
        {
            lines.push_back(r.substr(pos, end - pos));
            eols.push_back(L"\n");
        }
        pos = nl + 1;
    }
}

static std::wstring JoinRegion(const std::vector<std::wstring> &lines, const std::vector<std::wstring> &eols)
{
    std::wstring out;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        out += lines[i];
        out += eols[i];
    }
    return out;
}

static std::wstring LeadingWs(const std::wstring &s)
{
    size_t k = 0;
    while (k < s.size() && (s[k] == L' ' || s[k] == L'\t'))
        ++k;
    return s.substr(0, k);
}

// 用一次 DoInsert 替换整段选中行，保持选区落在替换后的行块上。
static void ReplaceLines(HWND hwnd, EditorState *st, size_t a, size_t b, const std::wstring &repl,
                         bool keepSel)
{
    DoInsert(hwnd, st, a, b, repl);
    if (keepSel)
    {
        st->anchor = a;
        st->caret = a + repl.size();
        st->hasSel = (st->caret != st->anchor);
    }
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CE_IndentLines(HWND hwnd, int delta)
{
    EditorState *st = GetState(hwnd);
    if (!st || delta == 0)
        return;
    int l1, l2;
    size_t a, b;
    SelLineRange(st, l1, l2, a, b);

    std::vector<std::wstring> lines, eols;
    SplitRegion(st->text.substr(a, b - a), lines, eols);
    for (size_t i = 0; i < lines.size(); ++i)
    {
        if (eols[i].empty() && lines[i].empty())
            continue; // 末尾空行不加缩进
        if (delta > 0)
        {
            lines[i] = std::wstring(static_cast<size_t>(delta), L' ') + lines[i];
        }
        else
        {
            size_t k = 0;
            while (k < lines[i].size() && k < static_cast<size_t>(-delta) && lines[i][k] == L' ')
                ++k;
            if (k > 0)
                lines[i].erase(0, k);
            else if (!lines[i].empty() && lines[i][0] == L'\t')
                lines[i].erase(0, 1);
        }
    }
    ReplaceLines(hwnd, st, a, b, JoinRegion(lines, eols), true);
}

void CE_MoveLines(HWND hwnd, int dir)
{
    EditorState *st = GetState(hwnd);
    if (!st || dir == 0)
        return;
    int l1, l2;
    size_t a, b;
    SelLineRange(st, l1, l2, a, b);

    if (dir < 0)
    {
        if (l1 <= 0)
            return;
        const size_t prev = LineStart(st, l1 - 1);
        const std::wstring prevText = st->text.substr(prev, a - prev);
        const std::wstring block = st->text.substr(a, b - a);
        ReplaceLines(hwnd, st, prev, b, block + prevText, true);
    }
    else
    {
        if (l2 + 1 >= LineCount(st))
            return;
        const size_t nextEnd = (l2 + 2 < LineCount(st)) ? LineStart(st, l2 + 2) : st->text.size();
        const std::wstring block = st->text.substr(a, b - a);
        const std::wstring nextText = st->text.substr(b, nextEnd - b);
        ReplaceLines(hwnd, st, a, nextEnd, nextText + block, true);
    }
}

// 复制当前行（或选中行）到下面，Ctrl+D。无选中时连行尾一起复制，光标留在
// 原来那一行，这样连按几次是"往下复制"而不是越跑越远。
void CE_DuplicateLines(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    int l1, l2;
    size_t a, b;
    SelLineRange(st, l1, l2, a, b);
    const std::wstring block = st->text.substr(a, b - a);
    std::wstring ins = block;
    // 选区在文件末尾且没有换行结尾时，补一个换行再复制，避免两行黏在一起
    if (!ins.empty() && ins.back() != L'\n')
        ins += DocEol(st);
    const size_t caretBefore = st->caret;
    const size_t anchorBefore = st->anchor;
    DoInsert(hwnd, st, b, b, ins);
    st->anchor = anchorBefore;
    st->caret = caretBefore;
    st->hasSel = (anchorBefore != caretBefore);
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

// 删除当前行（或选中行），Ctrl+Shift+K。
void CE_DeleteLines(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    int l1, l2;
    size_t a, b;
    SelLineRange(st, l1, l2, a, b);
    size_t delA = a, delB = b;
    if (delB > delA && st->text[delB - 1] != L'\n' && delA > 0)
    {
        // 最后一行没有行尾：连着它前面那个换行一起删，不然会留下空行
        delA -= 1;
        if (delA > 0 && st->text[delA - 1] == L'\r')
            --delA;
    }
    DoInsert(hwnd, st, delA, delB, L"");
    st->caret = delA;
    st->anchor = delA;
    st->hasSel = false;
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

// 选中当前行（含行尾），Ctrl+L。
void CE_SelectLines(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    int l1, l2;
    size_t a, b;
    SelLineRange(st, l1, l2, a, b);
    st->anchor = a;
    st->caret = b;
    st->hasSel = (a != b);
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CE_SortLines(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    int l1, l2;
    size_t a, b;
    SelLineRange(st, l1, l2, a, b);
    if (l1 >= l2)
        return;
    std::vector<std::wstring> lines, eols;
    SplitRegion(st->text.substr(a, b - a), lines, eols);
    bool trailingNewline = !eols.empty() && !eols.back().empty();
    std::vector<std::wstring> body;
    std::wstring lastEol;
    if (trailingNewline)
    {
        body.assign(lines.begin(), lines.end() - 1);
        lastEol = eols.back();
    }
    else
    {
        body = lines;
        lastEol.clear();
    }
    std::sort(body.begin(), body.end());
    std::wstring out;
    for (size_t i = 0; i < body.size(); ++i)
    {
        out += body[i];
        out += L"\r\n";
    }
    if (!trailingNewline && !out.empty())
        out.resize(out.size() - 2);
    (void)lastEol;
    ReplaceLines(hwnd, st, a, b, out, true);
}

void CE_JoinLines(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    int l1, l2;
    size_t a, b;
    SelLineRange(st, l1, l2, a, b);
    if (l1 >= l2)
        return;
    std::vector<std::wstring> lines, eols;
    SplitRegion(st->text.substr(a, b - a), lines, eols);
    std::wstring joined;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        std::wstring t = lines[i];
        size_t head = 0;
        while (head < t.size() && (t[head] == L' ' || t[head] == L'\t'))
            ++head;
        t = t.substr(head);
        while (!t.empty() && (t.back() == L' ' || t.back() == L'\t'))
            t.pop_back();
        if (t.empty())
            continue;
        if (!joined.empty())
            joined += L" ";
        joined += t;
    }
    std::wstring out = joined;
    if (!eols.empty() && !eols.back().empty())
        out += eols.back();
    ReplaceLines(hwnd, st, a, b, out, true);
}

void CE_TrimTrailing(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    int l1, l2;
    size_t a, b;
    SelLineRange(st, l1, l2, a, b);
    std::vector<std::wstring> lines, eols;
    SplitRegion(st->text.substr(a, b - a), lines, eols);
    for (size_t i = 0; i < lines.size(); ++i)
        while (!lines[i].empty() && (lines[i].back() == L' ' || lines[i].back() == L'\t'))
            lines[i].pop_back();
    ReplaceLines(hwnd, st, a, b, JoinRegion(lines, eols), true);
}

void CE_ConvertIndent(HWND hwnd, bool toTabs)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    int l1, l2;
    size_t a, b;
    SelLineRange(st, l1, l2, a, b);
    std::vector<std::wstring> lines, eols;
    SplitRegion(st->text.substr(a, b - a), lines, eols);
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const size_t lw = LeadingWs(lines[i]).size();
        std::wstring lead = lines[i].substr(0, lw);
        if (toTabs)
        {
            std::wstring t;
            int col = 0;
            for (wchar_t c : lead)
            {
                if (c == L' ')
                {
                    ++col;
                    if (col == 4)
                    {
                        t += L'\t';
                        col = 0;
                    }
                }
                else
                {
                    t += L'\t';
                    col = 0;
                }
            }
            if (col > 0)
                t += std::wstring(static_cast<size_t>(col), L' ');
            lines[i] = t + lines[i].substr(lw);
        }
        else
        {
            std::wstring t;
            for (wchar_t c : lead)
                t += (c == L'\t') ? std::wstring(4, L' ') : std::wstring(1, c);
            lines[i] = t + lines[i].substr(lw);
        }
    }
    ReplaceLines(hwnd, st, a, b, JoinRegion(lines, eols), true);
}

// 简单的花括号缩进器：字符串 / 注释里的括号不算数，'}' 所在行先减一级。
void CE_FormatDocument(HWND hwnd, bool selectionOnly)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    int l1, l2;
    size_t a, b;
    if (selectionOnly && st->hasSel)
        SelLineRange(st, l1, l2, a, b);
    else
    {
        l1 = 0;
        l2 = LineCount(st) - 1;
        a = 0;
        b = st->text.size();
    }

    std::vector<std::wstring> lines, eols;
    SplitRegion(st->text.substr(a, b - a), lines, eols);

    int depth = 0;
    bool inBlock = false;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        std::wstring &l = lines[i];
        const std::wstring lead = LeadingWs(l);
        std::wstring body = l.substr(lead.size());
        if (body.empty())
        {
            l.clear();
            continue;
        }
        bool startsClose = !inBlock && body[0] == L'}';
        int level = depth - (startsClose ? 1 : 0);
        if (level < 0)
            level = 0;
        l = std::wstring(static_cast<size_t>(level) * 4, L' ') + body;

        // 扫这一行，更新下一行的深度（跳过字符串与行注释）
        bool inStr = false, inChr = false;
        wchar_t quote = 0;
        for (size_t k = 0; k < body.size(); ++k)
        {
            wchar_t c = body[k];
            if (inBlock)
            {
                if (c == L'*' && k + 1 < body.size() && body[k + 1] == L'/')
                {
                    inBlock = false;
                    ++k;
                }
                continue;
            }
            if (inStr)
            {
                if (c == L'\\')
                {
                    ++k;
                    continue;
                }
                if (c == quote)
                    inStr = false;
                continue;
            }
            if (inChr)
            {
                if (c == L'\\')
                {
                    ++k;
                    continue;
                }
                if (c == L'\'')
                    inChr = false;
                continue;
            }
            if (c == L'/' && k + 1 < body.size() && body[k + 1] == L'/')
                break;
            if (c == L'/' && k + 1 < body.size() && body[k + 1] == L'*')
            {
                inBlock = true;
                ++k;
                continue;
            }
            if (c == L'"' || c == L'\'')
            {
                inStr = true;
                quote = c;
                continue;
            }
            if (c == L'{')
                ++depth;
            else if (c == L'}')
                depth = (depth > 0) ? depth - 1 : 0;
        }
    }
    ReplaceLines(hwnd, st, a, b, JoinRegion(lines, eols), true);
}

void CE_ToggleBlockComment(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st || !st->lang || !st->lang->blockStart || !st->lang->blockEnd)
        return;
    const std::wstring bs = st->lang->blockStart;
    const std::wstring be = st->lang->blockEnd;
    if (!st->hasSel)
    {
        // 没选区：注释光标所在整行
        int l1, l2;
        size_t a, b;
        SelLineRange(st, l1, l2, a, b);
        const std::wstring inner = st->text.substr(a, b - a);
        ReplaceLines(hwnd, st, a, b, bs + inner + be, true);
        return;
    }
    size_t a = (std::min)(st->anchor, st->caret);
    size_t b = (std::max)(st->anchor, st->caret);
    // 已经包在注释里就脱掉
    if (a >= bs.size() && b + be.size() <= st->text.size() &&
        st->text.compare(a - bs.size(), bs.size(), bs) == 0 &&
        st->text.compare(b, be.size(), be) == 0)
    {
        st->anchor = a - bs.size();
        st->caret = b + be.size();
        DoInsert(hwnd, st, st->anchor, st->caret, st->text.substr(a, b - a));
        st->anchor = a - bs.size();
        st->caret = st->anchor + (b - a);
        st->hasSel = true;
    }
    else
    {
        const std::wstring inner = st->text.substr(a, b - a);
        DoInsert(hwnd, st, a, b, bs + inner + be);
        st->anchor = a;
        st->caret = a + bs.size() + inner.size() + be.size();
        st->hasSel = true;
    }
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

static bool IsWordChar(wchar_t c)
{
    return iswalnum(c) || c == L'_';
}

void CE_ExpandSelection(HWND hwnd, int mode) // 0=行 1=词 2=包含块
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    if (mode == 0)
    {
        int l1, l2;
        size_t a, b;
        SelLineRange(st, l1, l2, a, b);
        st->anchor = a;
        st->caret = b;
        st->hasSel = true;
    }
    else if (mode == 1)
    {
        size_t p = st->caret;
        size_t a = p, b = p;
        while (a > 0 && IsWordChar(st->text[a - 1]))
            --a;
        while (b < st->text.size() && IsWordChar(st->text[b]))
            ++b;
        if (a == b)
            return;
        st->anchor = a;
        st->caret = b;
        st->hasSel = true;
    }
    else
    {
        const size_t p = st->caret;
        int depth = 0;
        size_t a = std::wstring::npos;
        for (size_t i = p; i > 0; --i)
        {
            if (st->text[i - 1] == L'}')
                ++depth;
            else if (st->text[i - 1] == L'{')
            {
                if (depth == 0)
                {
                    a = i - 1;
                    break;
                }
                --depth;
            }
        }
        if (a == std::wstring::npos)
            return;
        int d2 = 0;
        size_t b = std::wstring::npos;
        for (size_t i = a; i < st->text.size(); ++i)
        {
            if (st->text[i] == L'{')
                ++d2;
            else if (st->text[i] == L'}')
            {
                --d2;
                if (d2 == 0)
                {
                    b = i + 1;
                    break;
                }
            }
        }
        if (b == std::wstring::npos)
            return;
        st->anchor = a;
        st->caret = b;
        st->hasSel = true;
    }
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CE_ShrinkSelection(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st || !st->hasSel)
        return;
    size_t a = (std::min)(st->anchor, st->caret);
    size_t b = (std::max)(st->anchor, st->caret);
    // 先缩到选中内容的首尾空白之内；已经贴着内容就缩到光标所在的行
    while (a < b && (st->text[a] == L' ' || st->text[a] == L'\t' || st->text[a] == L'\r' || st->text[a] == L'\n'))
        ++a;
    while (b > a && (st->text[b - 1] == L' ' || st->text[b - 1] == L'\t' || st->text[b - 1] == L'\r' || st->text[b - 1] == L'\n'))
        --b;
    if (a == b)
    {
        const int l = LineOfOffset(st, st->caret);
        a = LineStart(st, l);
        b = (l + 1 < LineCount(st)) ? LineStart(st, l + 1) : st->text.size();
    }
    else if (a <= (std::min)(st->anchor, st->caret) && b >= (std::max)(st->anchor, st->caret))
    {
        // 没有可再缩的空白：退到当前行
        const int l = LineOfOffset(st, st->caret);
        a = LineStart(st, l);
        b = (l + 1 < LineCount(st)) ? LineStart(st, l + 1) : st->text.size();
    }
    st->anchor = a;
    st->caret = b;
    st->hasSel = (a != b);
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CE_ToggleWhitespace(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    st->showWs = !st->showWs;
    InvalidateRect(hwnd, nullptr, FALSE);
}

// 下一个 / 上一个方法：按「行里有 (...) 且不是以 ; 结尾的声明行」粗判。
static void CollectMethodLines(const EditorState *st, std::vector<int> &out)
{
    out.clear();
    const int n = LineCount(st);
    for (int i = 0; i < n; ++i)
    {
        const std::wstring raw = LineContent(st, i);
        std::wstring t = raw;
        size_t k = 0;
        while (k < t.size() && (t[k] == L' ' || t[k] == L'\t'))
            ++k;
        t = t.substr(k);
        if (t.empty() || t[0] == L'#' || t[0] == L'/' || t[0] == L'*')
            continue;
        if (t.find(L'(') == std::wstring::npos || t.find(L')') == std::wstring::npos)
            continue;
        if (t.back() == L';')
            continue;
        if (t.compare(0, 3, L"if ") == 0 || t.compare(0, 4, L"for ") == 0 ||
            t.compare(0, 6, L"while ") == 0 || t.compare(0, 5, L"else ") == 0 ||
            t.compare(0, 6, L"switch") == 0 || t.compare(0, 7, L"return ") == 0)
            continue;
        out.push_back(i);
    }
}

void CE_GotoMethod(HWND hwnd, bool next)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    std::vector<int> lines;
    CollectMethodLines(st, lines);
    if (lines.empty())
        return;
    const int cur = LineOfOffset(st, st->caret);
    int target = -1;
    if (next)
    {
        for (int l : lines)
            if (l > cur) { target = l; break; }
        if (target < 0)
            target = lines.front();
    }
    else
    {
        for (int l : lines)
            if (l < cur) target = l;
        if (target < 0)
            target = lines.back();
    }
    st->caret = LineStart(st, target);
    st->anchor = st->caret;
    st->hasSel = false;
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

// 大纲：函数 / 方法 / 类 / 结构体 / 命名空间，供「大纲显示」小窗用。
void CE_CollectOutline(HWND hwnd, std::vector<std::wstring> &names, std::vector<int> &lines)
{
    names.clear();
    lines.clear();
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    std::vector<int> methods;
    CollectMethodLines(st, methods);
    const int n = LineCount(st);
    for (int i = 0; i < n; ++i)
    {
        const std::wstring raw = LineContent(st, i);
        std::wstring t = raw;
        size_t k = 0;
        while (k < t.size() && (t[k] == L' ' || t[k] == L'\t'))
            ++k;
        t = t.substr(k);
        bool isType = t.compare(0, 6, L"class ") == 0 || t.compare(0, 7, L"struct ") == 0 ||
                      t.compare(0, 10, L"namespace ") == 0 || t.compare(0, 5, L"enum ") == 0;
        if (isType || std::find(methods.begin(), methods.end(), i) != methods.end())
        {
            names.push_back(t);
            lines.push_back(i);
        }
    }
}

// 子字（camelCase / 下划线）跳转，Ctrl+Alt+方向键用。
void CE_MoveSubword(HWND hwnd, bool forward)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    size_t p = st->caret;
    if (forward)
    {
        while (p < st->text.size() && !IsWordChar(st->text[p]))
            ++p;
        while (p + 1 < st->text.size() && IsWordChar(st->text[p + 1]))
        {
            if (iswupper(st->text[p + 1]) && iswlower(st->text[p]))
                break;
            ++p;
        }
        if (p < st->text.size())
            ++p;
    }
    else
    {
        while (p > 0 && !IsWordChar(st->text[p - 1]))
            --p;
        while (p > 0 && IsWordChar(st->text[p - 1]))
        {
            if (p >= 2 && iswupper(st->text[p - 1]) && iswlower(st->text[p - 2]))
                break;
            --p;
        }
    }
    st->caret = p;
    st->anchor = p;
    st->hasSel = false;
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CE_ClearExtraCursors(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    st->extraCursors.clear();
    InvalidateRect(hwnd, nullptr, FALSE);
}

int CE_ExtraCursorCount(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    return st ? static_cast<int>(st->extraCursors.size()) : 0;
}

void CE_SuppressPendingCheck(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    KillTimer(hwnd, 2);
    if (st->diagPopupArmed && !st->diagMsgs.empty())
    {
        st->diagPopupArmed = false;
        st->lastPoppedDiags = st->diagMsgs; // don't re-nag for the same errors
    }
}

void CE_RequestCompletion(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    TriggerCompletion(hwnd, st, true);
}

void CE_CommitCompletion(HWND hwnd)
{
    EditorState *st = GetState(hwnd);
    if (!st)
        return;
    AcceptCompletion(hwnd, st, static_cast<size_t>(st->compSel));
}

/* ------------------------------------------------------------------ */
/*  Window procedure                                                   */
/* ------------------------------------------------------------------ */

// Blits the composed frame onto the window DC, limited to the damaged rect so
// a caret blink does not push a whole screen worth of pixels.
static void BlitBackBuffer(HDC hdc, HDC memDC, const RECT &damage)
{
    int x = damage.left;
    int y = damage.top;
    int w = damage.right - damage.left;
    int h = damage.bottom - damage.top;
    if (w <= 0 || h <= 0)
        return;
    BitBlt(hdc, x, y, w, h, memDC, x, y, SRCCOPY);
}

// Returns a DC whose bitmap matches the client size, or nullptr when a
// back buffer cannot be allocated (then the caller paints straight to screen).
static HDC EnsureBackBuffer(EditorState *st, HDC refDC, int width, int height)
{
    if (!st || width <= 0 || height <= 0)
        return nullptr;
    if (!st->backDC)
    {
        st->backDC = CreateCompatibleDC(refDC);
        if (!st->backDC)
            return nullptr;
    }
    if (!st->backBmp || st->backW != width || st->backH != height)
    {
        if (st->backBmp)
        {
            SelectObject(st->backDC, st->backOld);
            DeleteObject(st->backBmp);
            st->backBmp = nullptr;
        }
        st->backBmp = CreateCompatibleBitmap(refDC, width, height);
        if (!st->backBmp)
            return nullptr;
        st->backOld = reinterpret_cast<HBITMAP>(SelectObject(st->backDC, st->backBmp));
        st->backW = width;
        st->backH = height;
    }
    return st->backDC;
}

// 多光标编辑：把同一笔操作应用到主光标 + 所有额外光标上。
static void MultiEdit(HWND hwnd, EditorState *st, const std::wstring &ins, bool backspace, bool delForward)
{
    std::vector<size_t> all = st->extraCursors;
    all.push_back(st->caret);
    std::sort(all.begin(), all.end());

    struct Op { size_t start, end; std::wstring repl; };
    std::vector<Op> ops;
    for (size_t p : all)
    {
        if (backspace)
        {
            if (p > 0)
                ops.push_back({p - 1, p, L""});
        }
        else if (delForward)
        {
            if (p < st->text.size())
                ops.push_back({p, p + 1, L""});
        }
        else
        {
            ops.push_back({p, p, ins});
        }
    }
    if (ops.empty())
        return;

    // 自后向前改，前面的偏移量就不会被后面的编辑带偏。
    for (size_t i = ops.size(); i-- > 0;)
    {
        const Op &o = ops[i];
        if (o.start <= st->text.size() && o.end <= st->text.size())
            DoInsert(hwnd, st, o.start, o.end, o.repl);
    }

    size_t mainPos = all.back();
    size_t newMain = mainPos;
    std::vector<size_t> newExtras;
    for (size_t p : all)
    {
        long long np = static_cast<long long>(p);
        for (const Op &o : ops)
        {
            if (o.start <= p)
                np += static_cast<long long>(o.repl.size()) - static_cast<long long>(o.end - o.start);
        }
        if (np < 0)
            np = 0;
        if (np > static_cast<long long>(st->text.size()))
            np = static_cast<long long>(st->text.size());
        if (p == mainPos)
            newMain = static_cast<size_t>(np);
        else
            newExtras.push_back(static_cast<size_t>(np));
    }
    st->caret = newMain;
    st->anchor = newMain;
    st->hasSel = false;
    st->extraCursors = newExtras;
    st->candidatesDirty = true;
    EnsureCaretVisible(hwnd, st);
    NotifySelChange(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}

LRESULT CALLBACK CodeEditorWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_NCCREATE:
    {
        EditorState *ns = new EditorState();
        ns->font = g_state.hFont;
        ns->lang = LanguageById(L"text");
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ns));
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    case WM_CREATE:
    {
        EditorState *st = GetState(hwnd);
        if (st)
        {
            RecomputeMetrics(hwnd, st);
            RecomputeLineStates(st, 0);
        }
        return 0;
    }
    case WM_NCDESTROY:
    {
        EditorState *st = GetState(hwnd);
        if (st)
        {
            if (st->popup)
                DestroyWindow(st->popup);
            if (st->backDC)
            {
                if (st->backBmp)
                {
                    SelectObject(st->backDC, st->backOld);
                    DeleteObject(st->backBmp);
                }
                DeleteDC(st->backDC);
            }
            delete st;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    case WM_ERASEBKGND:
        return 1; // everything is painted in WM_PAINT

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        EditorState *st = GetState(hwnd);

        // Compose the frame off screen, then blit it in one go. Without this
        // the direct-to-window painting showed the background fill first and
        // the text afterwards, which read as flicker on every scroll tick.
        int width = rc.right - rc.left;
        int height = rc.bottom - rc.top;
        HDC memDC = EnsureBackBuffer(st, hdc, width, height);
        HDC dc = memDC ? memDC : hdc;

        if (g_state.background.enabled && g_bgImage)
        {
            UpdateBackgroundBitmap(hwnd);
            if (g_bgBitmap)
            {
                HDC mem = CreateCompatibleDC(dc);
                HBITMAP old = reinterpret_cast<HBITMAP>(SelectObject(mem, g_bgBitmap));
                BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
                DeleteDC(mem);
            }
            else
            {
                HBRUSH hb = CreateSolidBrush(ColBg());
                FillRect(dc, &rc, hb);
                DeleteObject(hb);
            }
        }
        else
        {
            HBRUSH hb = CreateSolidBrush(ColBg());
            FillRect(dc, &rc, hb);
            DeleteObject(hb);
        }

        if (!st)
        {
            if (memDC)
                BlitBackBuffer(hdc, memDC, ps.rcPaint);
            EndPaint(hwnd, &ps);
            return 0;
        }

        if (LineCount(st) != st->lastLineCount)
            RecomputeGutter(st);

        int fc = FitChars(hwnd, st);
        int vis = VisibleRows(hwnd, st);
        int nlines = LineCount(st);
        int totalRows = TotalRows(hwnd, st);
        int caretLine = LineOfOffset(st, st->caret);

        // 折行表必须在按可视行遍历之前刷新：否则窗口宽度变过以后表还是旧的，
        // LineColOfRow() 会按旧表把续行算成下一逻辑行，行号跟着错位一格。
        EnsureWrap(hwnd, const_cast<EditorState *>(st));

        RECT gr = {rc.left, rc.top, st->gutterW, rc.bottom};
        HBRUSH ghb = CreateSolidBrush(ColGutter());
        FillRect(dc, &gr, ghb);
        DeleteObject(ghb);

        HFONT use = st->font ? st->font : static_cast<HFONT>(GetStockObject(ANSI_FIXED_FONT));
        HFONT oldFont = reinterpret_cast<HFONT>(SelectObject(dc, use));
        SetBkMode(dc, TRANSPARENT);

        size_t selA = (std::min)(st->anchor, st->caret);
        size_t selB = (std::max)(st->anchor, st->caret);

        // 选中文字后，全文里同样的文本都铺一层浅蓝底（只对当前可视行查找，
        // 屏幕上看到的范围就够用；太长或跨行的选区不做这种高亮）。
        std::wstring hiNeedle;
        if (st->hasSel && selB > selA && selB - selA <= 200)
        {
            hiNeedle = st->text.substr(selA, selB - selA);
            if (hiNeedle.find(L'\r') != std::wstring::npos ||
                hiNeedle.find(L'\n') != std::wstring::npos)
                hiNeedle.clear();
        }

        // 光标左/右紧邻括号时，把它和配对的那个括号铺一层浅红底。
        std::size_t brA = 0, brB = 0;
        const bool haveBr = BracketPairAtCaret(st, brA, brB);

        // 按损坏区域重绘：光标闪烁只会失效一个小矩形，这时只重画它盖住的
        // 那两三行，不必把整屏文本重新排版（Scintilla 的按行失效思路）。
        const int lh = (std::max)(1, st->lineH);
        RECT dmg = ps.rcPaint;
        int rowFirst = 0;
        int rowLast = vis;
        if (dmg.bottom > dmg.top && dmg.bottom <= rc.bottom + lh)
        {
            rowFirst = (std::max)(0, static_cast<int>(dmg.top - rc.top) / lh);
            rowLast = (std::min)(vis, (static_cast<int>(dmg.bottom - rc.top) + lh - 1) / lh);
            if (rowLast < rowFirst)
                rowLast = rowFirst;
        }

        // 书签行先取一份快照：原来是每个可视行都去 map 里找一次并且逐条线性
        // 比较，行数一多光这一项就占了整帧的很大一块。
        std::vector<int> bmk = BmkOf(st->filePath);
        std::sort(bmk.begin(), bmk.end());

        HBRUSH brSel = CreateSolidBrush(ColSelBg());
        HBRUSH brMatch = CreateSolidBrush(ColMatchSelBg());
        HBRUSH brBr = CreateSolidBrush(ColMatchBrBg());
        HBRUSH brErr = CreateSolidBrush(ColErrBg());
        HBRUSH brBmk = CreateSolidBrush(IsDarkMode() ? RGB(96, 165, 250) : RGB(37, 99, 235));
        HBRUSH brWs = st->showWs ? CreateSolidBrush(IsDarkMode() ? RGB(95, 95, 95) : RGB(175, 175, 175))
                                 : nullptr;

        // 逐行缓存：一个逻辑行折成多段时（长行 / 压缩过的 JSON），续行不再
        // 重复 substr、重算列宽、重新分词，只做一次。
        std::vector<LineToken> tok;
        std::wstring content;
        std::vector<int> starts;
        std::vector<int> colX;
        size_t len = 0;
        int cachedLine = -1;

        for (int vr = rowFirst; vr < rowLast; ++vr)
        {
            int row = st->topRow + vr;
            int y = vr * lh;
            if (row < 0 || row >= totalRows)
                break;

            int line = row;
            int within = 0;
            if (st->wrap)
            {
                line = LineOfRow(hwnd, st, row);
                if (line + 1 < static_cast<int>(st->wrapPrefix.size()))
                    within = row - st->wrapPrefix[line];
            }
            if (line < 0 || line >= nlines)
                continue;

            if (line != cachedLine)
            {
                cachedLine = line;
                content = LineContent(st, line);
                len = content.size();
                starts.clear();
                if (st->wrap)
                    WrapRowStarts(content, fc, starts);
                colX.assign(len + 1, 0);
                for (size_t k = 0; k < len; ++k)
                {
                    wchar_t nx = (k + 1 < len) ? content[k + 1] : 0;
                    colX[k + 1] = colX[k] + CharCols(content[k], nx);
                }
                tok.clear();
                if (len > 0)
                {
                    unsigned char in = (static_cast<int>(st->lineState.size()) > line)
                                           ? st->lineState[line]
                                           : 0;
                    unsigned char out = 0;
                    TokenizeLine(st->lang, content, in, out, tok);
                }
            }

            size_t rowStartIdx = 0;
            size_t rowEndIdx = len;
            int baseDc = 0;
            if (st->wrap)
            {
                int last = static_cast<int>(starts.size()) - 2;
                if (within > last)
                    within = last;
                if (within < 0)
                    within = 0;
                rowStartIdx = static_cast<size_t>(starts[within]);
                rowEndIdx = static_cast<size_t>(starts[within + 1]);
                if (rowStartIdx < colX.size())
                    baseDc = colX[rowStartIdx];
            }
            if (rowStartIdx >= len && len > 0)
                continue;

            bool lineRed = std::find(st->diagLines.begin(), st->diagLines.end(), line) != st->diagLines.end();

            // Error row: paint the text area with a red background, but keep
            // the syntax text colours intact (no forced red text).
            if (lineRed)
            {
                RECT er = {st->gutterW, y, rc.right, y + lh};
                FillRect(dc, &er, brErr);
            }

            // Gutter numbering.  A hard line that got soft-wrapped into several
            // visual rows counts as ONE line: the number is printed only once,
            // vertically centred over the block, and the block is bracketed on
            // the left with ┌ / │ / └ so it is obvious the rows belong together.
            int lineRows = LineRows(hwnd, st, line);
            {
                // 书签标记画在编号左侧：一个蓝色小方块，折行块只在首行画一次。
                if (within == 0 && std::binary_search(bmk.begin(), bmk.end(), line))
                {
                    int cy = y + st->lineH / 2;
                    int half = (std::max)(2, (std::min)(4, st->lineH / 6));
                    RECT br = {3, cy - half, 3 + half * 2, cy + half};
                    FillRect(dc, &br, brBmk);
                }
                bool cur = (line == caretLine);
                SetTextColor(dc, cur ? ColGutterCur() : ColGutterText());
                wchar_t buf[24];
                swprintf(buf, 24, L"%d", line + 1);
                if (lineRows <= 1)
                {
                    RECT tr = {2, y, st->gutterW - 4, y + st->lineH};
                    DrawTextW(dc, buf, -1, &tr, DT_SINGLELINE | DT_RIGHT | DT_VCENTER);
                }
                else
                {
                    // 折行块左侧的中括号：竖线逐行相接，首行/末行加一横臂。
                    // 用线条画而不是字形，字形在不同字体里高度不一致会在拐角断线。
                    const int bx = 7;
                    const int arm = (std::max)(9, st->charW / 2 + 2);
                    HPEN pen = CreatePen(PS_SOLID, 1, cur ? ColGutterCur() : ColGutterText());
                    HGDIOBJ oldPen = SelectObject(dc, pen);
                    MoveToEx(dc, bx, y, nullptr);
                    LineTo(dc, bx, y + st->lineH);
                    if (within == 0)
                    {
                        MoveToEx(dc, bx, y + 1, nullptr);
                        LineTo(dc, bx + arm, y + 1);
                    }
                    else if (within >= lineRows - 1)
                    {
                        MoveToEx(dc, bx, y + st->lineH - 1, nullptr);
                        LineTo(dc, bx + arm, y + st->lineH - 1);
                    }
                    SelectObject(dc, oldPen);
                    DeleteObject(pen);
                    // The number appears once, vertically centred on the whole block.
                    // 偶数个视觉行没有正中间那一行，就把数字画在中间两行的交界处。
                    int mid = (lineRows - 1) / 2;
                    if (within == mid)
                    {
                        int hgt = ((lineRows % 2) == 0) ? 2 * st->lineH : st->lineH;
                        RECT tr = {bx + arm + 2, y, st->gutterW - 4, y + hgt};
                        DrawTextW(dc, buf, -1, &tr, DT_SINGLELINE | DT_RIGHT | DT_VCENTER);
                    }
                }
            }

            // Cumulative display columns for every char offset in this line.
            // (colX 已按逻辑行缓存，续行直接复用)

            size_t ls = LineStart(st, line);

            // 括号配对高亮（先画底，再画文字和选区，选区盖在上面）
            if (haveBr)
            {
                for (size_t bp : {brA, brB})
                {
                    if (bp < ls + rowStartIdx || bp >= ls + rowEndIdx)
                        continue;
                    size_t k = bp - ls;
                    if (k + 1 > content.size())
                        continue;
                    int bx0 = st->gutterW + (colX[k] - st->leftChar - baseDc) * st->charW;
                    int bx1 = st->gutterW + (colX[k + 1] - st->leftChar - baseDc) * st->charW;
                    if (bx1 <= st->gutterW)
                        continue;
                    RECT brr = {bx0, y + 1, bx1, y + st->lineH - 1};
                    FillRect(dc, &brr, brBr);
                }
            }

            // 同文高亮（浅蓝）：当前行内所有与选区相同的文本
            if (!hiNeedle.empty())
            {
                size_t searchFrom = rowStartIdx;
                int hits = 0;
                while (hits < 200)
                {
                    size_t hp = content.find(hiNeedle, searchFrom);
                    if (hp == std::wstring::npos || hp + hiNeedle.size() > rowEndIdx)
                        break;
                    int hx0 = st->gutterW + (colX[hp] - st->leftChar - baseDc) * st->charW;
                    int hx1 = st->gutterW + (colX[hp + hiNeedle.size()] - st->leftChar - baseDc) * st->charW;
                    if (hx1 > st->gutterW)
                    {
                        RECT hr = {hx0, y + 1, hx1, y + st->lineH - 1};
                        FillRect(dc, &hr, brMatch);
                    }
                    ++hits;
                    searchFrom = hp + 1;
                }
            }

            size_t ovA = (std::max)(ls + rowStartIdx, selA);
            size_t ovB = (std::min)(ls + rowEndIdx, selB);
            if (ovA < ovB)
            {
                size_t ca = ovA - ls;
                size_t cb = ovB - ls;
                int x0 = st->gutterW + (colX[ca] - st->leftChar - baseDc) * st->charW;
                int x1 = st->gutterW + (colX[cb] - st->leftChar - baseDc) * st->charW;
                RECT sr = {x0, y, x1, y + st->lineH};
                FillRect(dc, &sr, brSel);
            }

            if (len > 0)
            {
                for (const LineToken &t : tok)
                {
                    size_t ts = (std::max)(t.start, rowStartIdx);
                    size_t te = (std::min)(t.start + t.length, rowEndIdx);
                    if (ts >= te)
                        continue;
                    int x0 = st->gutterW + (colX[ts] - st->leftChar - baseDc) * st->charW;
                    if (x0 + st->charW <= st->gutterW)
                        continue;
                    COLORREF tc = ColTok(t.type);
                    COLORREF lc = 0;
                    if (st->lang && LangTokenColor(st->lang->id, static_cast<int>(t.type), &lc))
                        tc = lc;
                    if (t.type == TokType::Default && st->lang)
                    {
                        COLORREF pc = 0;
                        if (PluginsHighlight(st->lang->id,
                                             std::wstring(content, ts, te - ts), &pc))
                            tc = pc;
                    }
                    SetTextColor(dc, tc);
                    TextOutW(dc, x0, y, content.c_str() + static_cast<ptrdiff_t>(ts),
                             static_cast<int>(te - ts));
                }

                // 「查看空白」：空格画灰点，制表符画一段带箭头的横线。
                if (brWs)
                {
                    for (size_t k = rowStartIdx; k < rowEndIdx && k < content.size(); ++k)
                    {
                        if (content[k] != L' ' && content[k] != L'\t')
                            continue;
                        int x = st->gutterW + (colX[k] - st->leftChar - baseDc) * st->charW;
                        if (x + st->charW <= st->gutterW)
                            continue;
                        const int cy = y + st->lineH - 3;
                        if (content[k] == L' ')
                        {
                            RECT dr = {x + st->charW / 2 - 1, cy, x + st->charW / 2 + 1, cy + 2};
                            FillRect(dc, &dr, brWs);
                        }
                        else
                        {
                            RECT tr2 = {x + 1, cy - 1, x + st->charW - 2, cy + 1};
                            FillRect(dc, &tr2, brWs);
                            RECT ah = {x + st->charW - 3, cy - 3, x + st->charW - 1, cy + 3};
                            FillRect(dc, &ah, brWs);
                        }
                    }
                }
            }
        }

        DeleteObject(brSel);
        DeleteObject(brMatch);
        DeleteObject(brBr);
        DeleteObject(brErr);
        DeleteObject(brBmk);
        if (brWs)
            DeleteObject(brWs);

        if (st->focus && st->caretVisible && !st->dragMove)
        {
            int row = RowOfOffset(hwnd, st, st->caret);
            const int vr = row - st->topRow;
            if (vr >= 0 && vr < vis && vr >= rowFirst && vr < rowLast)
            {
                int col = DispColAtOffset(st, st->caret);
                int baseDc = 0;
                if (st->wrap)
                    baseDc = LineColOfRow(hwnd, st, row).second;
                int x = st->gutterW + (col - st->leftChar - baseDc) * st->charW;
                int y = vr * lh;
                HBRUSH cb = CreateSolidBrush(ColCaret());
                RECT cr = {x, y, x + 2, y + st->lineH};
                FillRect(dc, &cr, cb);
                DeleteObject(cb);
            }
        }

        // 额外光标（多光标）
        if (!st->extraCursors.empty())
        {
            for (size_t p : st->extraCursors)
            {
                int row = RowOfOffset(hwnd, st, p);
                const int vr = row - st->topRow;
                if (vr < 0 || vr >= vis || vr < rowFirst || vr >= rowLast)
                    continue;
                int col = DispColAtOffset(st, p);
                int baseDc = 0;
                if (st->wrap)
                    baseDc = LineColOfRow(hwnd, st, row).second;
                int x = st->gutterW + (col - st->leftChar - baseDc) * st->charW;
                int y = vr * lh;
                HBRUSH eb = CreateSolidBrush(RGB(220, 120, 60));
                RECT er = {x, y, x + 2, y + st->lineH};
                FillRect(dc, &er, eb);
                DeleteObject(eb);
            }
        }

        // 拖动文字时，在松开鼠标会落到的位置画一个零宽标记（不占字符位，
        // 只是在两个字之间竖一条虚线），告诉用户会插到哪里。
        if (st->dragMove && st->dropShown)
        {
            const int row = RowOfOffset(hwnd, st, st->dropPos);
            if (row >= st->topRow && row < st->topRow + vis)
            {
                const int col = DispColAtOffset(st, st->dropPos);
                int baseDc = 0;
                if (st->wrap)
                    baseDc = LineColOfRow(hwnd, st, row).second;
                const int x = st->gutterW + (col - st->leftChar - baseDc) * st->charW;
                const int y = (row - st->topRow) * st->lineH;
                HBRUSH mb = CreateSolidBrush(ColCaret());
                for (int seg = 0; seg + 2 <= st->lineH; seg += 5)
                {
                    RECT mr = {x, y + 1 + seg, x + 2, y + 3 + seg};
                    FillRect(dc, &mr, mb);
                }
                DeleteObject(mb);
            }
        }

        SelectObject(dc, oldFont);
        if (memDC)
            BlitBackBuffer(hdc, memDC, ps.rcPaint);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_SIZE:
        if (GetState(hwnd))
        {
            UpdateScrollbars(hwnd, GetState(hwnd));
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_GETDLGCODE:
        // 编辑器要吃掉全部按键（Tab / Enter / 方向键 / Esc），否则只要有别的
        // 控件在同一个对话框里，这些键就会被对话框导航逻辑抢走。
        return DLGC_WANTALLKEYS | DLGC_WANTARROWS | DLGC_WANTTAB | DLGC_WANTCHARS;

    case WM_SETFOCUS:
    {
        EditorState *st = GetState(hwnd);
        if (st)
        {
            st->focus = true;
            st->caretVisible = true;
            SetTimer(hwnd, 1, 500, nullptr);
            InvalidateCaret(hwnd, st);
        }
        return 0;
    }
    case WM_KILLFOCUS:
    {
        EditorState *st = GetState(hwnd);
        if (st)
        {
            st->focus = false;
            st->caretVisible = false;
            KillTimer(hwnd, 1);
            HideCompletion(hwnd, st);
            InvalidateCaret(hwnd, st);
        }
        return 0;
    }
    case WM_TIMER:
    {
        EditorState *st = GetState(hwnd);
        if (wParam == 1 && st)
        {
            st->caretVisible = !st->caretVisible;
            InvalidateCaret(hwnd, st);
        }
        if (wParam == 3 && st)
        {
            // 打字防抖：停手 260ms 后才跑整篇语义扫描
            KillTimer(hwnd, 3);
            if (st->semDirty)
                RefreshSemantic(hwnd, st);
        }
        if (wParam == 4 && st)
        {
            // 打字防抖：停手 60ms 后才重建候选表并弹补全
            KillTimer(hwnd, 4);
            TriggerCompletion(hwnd, st, false);
        }
        if (wParam == 2 && st)
        {
            KillTimer(hwnd, 2);
            if (st->diagPopupArmed && !st->diagMsgs.empty() && g_state.codeCheck)
            {
                st->diagPopupArmed = false;
                st->lastPoppedDiags = st->diagMsgs;
                if (!g_ignoreCheck) // "force compile": suppress the check popup
                {
                    std::wstring dlgMsg;
                    size_t shownMax = 6;
                    for (size_t i = 0; i < st->diagMsgs.size() && i < shownMax; ++i)
                    {
                        if (i)
                            dlgMsg += L"\n";
                        dlgMsg += L"- " + st->diagMsgs[i];
                    }
                    if (st->diagMsgs.size() > shownMax)
                        dlgMsg += L"\n- ... (共 " + std::to_wstring(st->diagMsgs.size()) + L" 处问题)";
                    MessageBoxW(GetParent(hwnd), dlgMsg.c_str(), L"代码检查", MB_ICONWARNING | MB_OK);
                }
            }
        }
        return 0;
    }
    case WM_SETCURSOR:
    {
        EditorState *st = GetState(hwnd);
        if (st && st->dragMove)
        {
            SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
            return TRUE;
        }
        SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
        return TRUE;
    }

    case WM_IME_COMPOSITION:
    {
        EditorState *st = GetState(hwnd);
        if (!st)
            break;
        // Insert the IME-committed text (Chinese/Japanese/Korean input).
        if (lParam & GCS_RESULTSTR)
        {
            HIMC himc = ImmGetContext(hwnd);
            if (himc)
            {
                DWORD len = ImmGetCompositionStringW(himc, GCS_RESULTSTR, nullptr, 0);
                if (len > 0)
                {
                    std::wstring s(len / sizeof(wchar_t), L'\0');
                    ImmGetCompositionStringW(himc, GCS_RESULTSTR, &s[0], len);
                    HideCompletion(hwnd, st);
                    DoInsert(hwnd, st, st->caret, st->caret, s);
                }
                ImmReleaseContext(hwnd, himc);
            }
            return 0;
        }
        if (lParam & GCS_COMPSTR)
            HideCompletion(hwnd, st);
        break;
    }
    case WM_IME_STARTCOMPOSITION:
    {
        EditorState *st = GetState(hwnd);
        HideCompletion(hwnd, st);
        // 把输入法的组字窗/候选窗摆到光标下：不设置时它们默认贴在窗口左上角，
        // 中文输入时候选框跑到屏幕边上，是最影响“手感”的问题之一。
        if (st)
        {
            EnsureCaretVisible(hwnd, st);
            const int row = RowOfOffset(hwnd, st, st->caret);
            int baseDc = 0;
            if (st->wrap)
                baseDc = LineColOfRow(hwnd, st, row).second;
            const int cx = st->gutterW +
                           (DispColAtOffset(st, st->caret) - st->leftChar - baseDc) * st->charW;
            const int cy = (row - st->topRow) * st->lineH;
            HIMC himc = ImmGetContext(hwnd);
            if (himc)
            {
                COMPOSITIONFORM cf = {};
                cf.dwStyle = CFS_POINT;
                cf.ptCurrentPos.x = cx;
                cf.ptCurrentPos.y = cy;
                ImmSetCompositionWindow(himc, &cf);
                CANDIDATEFORM cdf = {};
                cdf.dwIndex = 0;
                cdf.dwStyle = CFS_CANDIDATEPOS;
                cdf.ptCurrentPos.x = cx;
                cdf.ptCurrentPos.y = cy + st->lineH;
                ImmSetCandidateWindow(himc, &cdf);
                ImmReleaseContext(hwnd, himc);
            }
        }
        return 0;
    }

    case WM_CHAR:
    {
        EditorState *st = GetState(hwnd);
        if (!st)
            break;
        wchar_t c = static_cast<wchar_t>(wParam);
        if (st->suppressSpace && c == L' ')
        {
            st->suppressSpace = false;
            if (!st->hasSel)
                return 0;   // 自动配对后紧跟的那个空格要吞掉；有选区时仍按替换处理
        }
        if (c < 32)
            return 0; // editing controls are handled in WM_KEYDOWN
        if (!st->extraCursors.empty())
        {
            HideCompletion(hwnd, st);
            MultiEdit(hwnd, st, std::wstring(1, c), false, false);
            return 0;
        }
        bool idChar = IsIdentifierChar(c);
        if (st->compActive && !idChar)
            HideCompletion(hwnd, st);

        // 语法的强制补全：关键字后敲空格直接带出结构骨架（空格被吞掉）。
        if (c == L' ' && !st->hasSel && ExpandSyntaxBlock(hwnd, st))
            return 0;

        // 有选区时一律"用输入的字替换掉选中的文字"（括号、引号也不例外），
        // 不再把选区包进一对括号里。
        if (PairEnabled(st) && !st->hasSel)
        {
            if (c == L'{' && StructBraceContext(st) && CanAutoPair(st, L'}'))
            {
                InsertStructBrace(hwnd, st);
                return 0;
            }
            if (c == L'(' || c == L'[' || c == L'{')
            {
                if (CanAutoPair(st, MatchingCloser(c)))
                {
                    InsertPair(hwnd, st, c);
                    return 0;
                }
            }
            else if (c == L'<')
            {
                if (AnglePairContext(st) && CanAutoPair(st, L'>'))
                {
                    InsertPair(hwnd, st, c);
                    return 0;
                }
            }
            else if (IsQuoteChar(c))
            {
                // 单双引号当括号：后面已经是同一个引号就跳过，否则补一个收尾引号。
                if (!st->hasSel && st->caret < st->text.size() &&
                    st->text[st->caret] == c)
                {
                    MoveCaretTo(hwnd, st, st->caret + 1, false);
                    return 0;
                }
                if (CanAutoPairQuote(st, c))
                {
                    InsertPair(hwnd, st, c);
                    return 0;
                }
            }
            else if (c == L')' || c == L']' || c == L'}' || c == L'>')
            {
                // Typing the closing character in front of its own partner
                // just steps over it instead of duplicating the pair.
                if (!st->hasSel && st->caret < st->text.size() &&
                    st->text[st->caret] == c)
                {
                    MoveCaretTo(hwnd, st, st->caret + 1, false);
                    return 0;
                }
            }
        }

        // 有选区时输入字符应当替换掉选中的部分（和记事本/所有编辑器一致），
        // 不能只在光标处插入、把选中的文字留在原地。
        size_t insA = st->caret;
        size_t insB = st->caret;
        if (st->hasSel)
        {
            insA = (std::min)(st->anchor, st->caret);
            insB = (std::max)(st->anchor, st->caret);
        }
        DoInsert(hwnd, st, insA, insB, std::wstring(1, c));
        // 补全不再每敲一个字就重建整篇候选表（那是快速打字卡顿的主因）：
        // 改成停手 60ms 后再算，期间只让字先落地显示。
        if (idChar)
            SetTimer(hwnd, 4, 60, nullptr);
        // 输入队列里积压的按键会让 WM_PAINT 一直排不上队，看起来就是
        // “打完字才一起显示”；这里强制把这一笔立刻画出来。
        UpdateWindow(hwnd);
        return 0;
    }

    case WM_KEYDOWN:
    {
        EditorState *st = GetState(hwnd);
        if (!st)
            break;
        UINT vk = static_cast<UINT>(wParam);
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;

        if (st->compActive)
        {
            if (vk == VK_UP)
            {
                if (st->compSel > 0)
                    --st->compSel;
                UpdateCompTop(st);
                if (st->popup)
                    InvalidateRect(st->popup, nullptr, TRUE);
                return 0;
            }
            if (vk == VK_DOWN)
            {
                int n = static_cast<int>(st->matches.size());
                if (st->compSel < n - 1)
                    ++st->compSel;
                UpdateCompTop(st);
                if (st->popup)
                    InvalidateRect(st->popup, nullptr, TRUE);
                return 0;
            }
            if (vk == VK_RETURN || vk == VK_TAB)
            {
                AcceptCompletion(hwnd, st, static_cast<size_t>(st->compSel));
                return 0;
            }
            if (vk == VK_ESCAPE)
            {
                HideCompletion(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (ctrl && vk >= '1' && vk <= '9')
            {
                int idx = st->compTop + (vk - '1');
                if (idx >= 0 && idx < static_cast<int>(st->matches.size()))
                    AcceptCompletion(hwnd, st, static_cast<size_t>(idx));
                return 0;
            }
            HideCompletion(hwnd, st);
        }

        if (ctrl && vk == 'Z') { if (shift) CE_Redo(hwnd); else CE_Undo(hwnd); return 0; }
        if (ctrl && vk == 'Y') { CE_Redo(hwnd); return 0; }
        if (ctrl && vk == 'C') { DoCopy(hwnd, st); return 0; }
        if (ctrl && vk == 'X') { DoCut(hwnd, st); return 0; }
        if (ctrl && vk == 'V') { DoPaste(hwnd, st); return 0; }
        if (ctrl && vk == 'A') { CE_SelectAll(hwnd); return 0; }
        // 行操作三连（VSCode / Sublime 同款）：Ctrl+D 复制行、Ctrl+Shift+K 删除行、Ctrl+L 选中行
        if (ctrl && !shift && vk == 'D') { CE_DuplicateLines(hwnd); return 0; }
        if (ctrl && shift && vk == 'K') { CE_DeleteLines(hwnd); return 0; }
        if (ctrl && !shift && vk == 'L') { CE_SelectLines(hwnd); return 0; }
        if (!st->extraCursors.empty())
        {
            if (vk == VK_ESCAPE) { CE_ClearExtraCursors(hwnd); return 0; }
            if ((vk == VK_BACK || vk == VK_DELETE) && !ctrl && !shift)
            {
                MultiEdit(hwnd, st, L"", vk == VK_BACK, vk == VK_DELETE);
                return 0;
            }
        }
        if (vk == VK_F2)
        {
            if (ctrl && shift)
                CE_ClearFileBookmarks(hwnd);
            else if (ctrl)
                CE_ToggleBookmark(hwnd);
            else
                CE_NextBookmark(hwnd, shift);
            return 0;
        }
        if (ctrl && vk == VK_SPACE)
        {
            st->suppressSpace = true;
            TriggerCompletion(hwnd, st, true);
            return 0;
        }

        if (alt)
            break;

        switch (vk)
        {
        case VK_LEFT:
            MoveCaretTo(hwnd, st, ctrl ? WordLeft(st, st->caret)
                                       : PrevGrapheme(st->text, st->caret), shift);
            return 0;
        case VK_RIGHT:
            MoveCaretTo(hwnd, st, ctrl ? WordRight(st, st->caret)
                                       : NextGrapheme(st->text, st->caret, st->text.size()), shift);
            return 0;
        case VK_UP:
            if (ctrl) // Ctrl+↑/↓/PgUp/PgDn 只滚视图，不动光标（VSCode / Notepad++ 行为）
                ScrollViewRows(hwnd, st, -1);
            else
                MoveVertical(hwnd, st, -1, shift);
            return 0;
        case VK_DOWN:
            if (ctrl)
                ScrollViewRows(hwnd, st, 1);
            else
                MoveVertical(hwnd, st, 1, shift);
            return 0;
        case VK_PRIOR:
            if (ctrl)
                ScrollViewRows(hwnd, st, -VisibleRows(hwnd, st));
            else
                MoveVertical(hwnd, st, -VisibleRows(hwnd, st), shift);
            return 0;
        case VK_NEXT:
            if (ctrl)
                ScrollViewRows(hwnd, st, VisibleRows(hwnd, st));
            else
                MoveVertical(hwnd, st, VisibleRows(hwnd, st), shift);
            return 0;
        case VK_HOME:
        {
            if (ctrl)
            {
                MoveCaretTo(hwnd, st, 0, shift);
                return 0;
            }
            // 智能 Home（VSCode / Notepad++ / Sublime 的默认行为）：第一次按
            // 跳到本行第一个非空白字符，已经在那个位置时再按才回真正的行首。
            const int line = LineOfOffset(st, st->caret);
            const size_t ls = LineStart(st, line);
            const size_t le = ls + LineContentLen(st, line);
            size_t fw = ls;
            while (fw < le && (st->text[fw] == L' ' || st->text[fw] == L'\t'))
                ++fw;
            MoveCaretTo(hwnd, st, (st->caret > fw) ? fw : ls, shift);
            return 0;
        }
        case VK_END:
        {
            int line = LineOfOffset(st, st->caret);
            MoveCaretTo(hwnd, st, ctrl ? st->text.size()
                                       : LineStart(st, line) + LineContentLen(st, line), shift);
            return 0;
        }
        case VK_BACK:
            if (ctrl)
            {
                if (st->hasSel)
                    DeleteSelection(hwnd, st);
                else
                    DoInsert(hwnd, st, WordLeft(st, st->caret), st->caret, L"");
            }
            else if (st->hasSel)
                DeleteSelection(hwnd, st);
            else if (st->caret > 0)
            {
                // An indentation run is a block of four spaces: backspace over
                // one of them removes the whole run down to the previous
                // four-column tab stop instead of leaving a ragged indent.
                // 默认按“一个字素簇”退格，emoji 这类代理对不会被删成半个。
                size_t del = st->caret - PrevGrapheme(st->text, st->caret);
                if (st->text[st->caret - 1] == L' ')
                {
                    const int line = LineOfOffset(st, st->caret);
                    const size_t ls = LineStart(st, line);
                    bool indentOnly = true;
                    for (size_t i = ls; i < st->caret; ++i)
                    {
                        if (st->text[i] != L' ')
                        {
                            indentOnly = false;
                            break;
                        }
                    }
                    const int col = DispColAtOffset(st, st->caret);
                    const size_t step = static_cast<size_t>(col % 4 == 0 ? 4 : col % 4);
                    if (indentOnly && st->caret - ls >= step)
                        del = step;
                }
                DoInsert(hwnd, st, st->caret - del, st->caret, L"");
            }
            return 0;
        case VK_DELETE:
            if (ctrl)
            {
                if (st->hasSel)
                    DeleteSelection(hwnd, st);
                else
                    DoInsert(hwnd, st, st->caret, WordRight(st, st->caret), L"");
            }
            else if (st->hasSel)
                DeleteSelection(hwnd, st);
            else if (st->caret < st->text.size())
                DoInsert(hwnd, st, st->caret,
                         NextGrapheme(st->text, st->caret, st->text.size()), L"");
            return 0;
        case VK_RETURN:
        {
            // Enter typed between an auto-paired "{" and "}" opens the body:
            // the brace pair is split into three lines with the caret landing
            // on the indented empty line in between.
            if (!st->hasSel && st->caret > 0 && st->caret < st->text.size() &&
                st->text[st->caret - 1] == L'{' && st->text[st->caret] == L'}')
            {
                const int line = LineOfOffset(st, st->caret);
                const std::wstring head = LineContent(st, line);
                size_t k = 0;
                while (k < head.size() && (head[k] == L' ' || head[k] == L'\t'))
                    ++k;
                const std::wstring indent = head.substr(0, k);
                const size_t at = st->caret;
                const std::wstring repl =
                    L"\n" + indent + L"    " + L"\n" + indent;
                DoInsert(hwnd, st, at, at, repl);
                st->caret = at + 1 + indent.size() + 4;
                st->anchor = st->caret;
                st->hasSel = false;
                EnsureCaretVisible(hwnd, st);
                NotifySelChange(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            int line = LineOfOffset(st, st->caret);
            std::wstring content = LineContent(st, line);
            size_t k = 0;
            while (k < content.size() && (content[k] == L' ' || content[k] == L'\t'))
                ++k;
            std::wstring repl = L"\n" + content.substr(0, k);
            if (st->hasSel)
                DoInsert(hwnd, st, (std::min)(st->anchor, st->caret),
                         (std::max)(st->anchor, st->caret), repl);
            else
                DoInsert(hwnd, st, st->caret, st->caret, repl);
            return 0;
        }
        case VK_TAB:
            if (st->hasSel)
            {
                // 有选区时 Tab / Shift+Tab 缩进整段，而不是把选中的文字替换成
                // 空格（旧行为会直接把选中的几行内容吃掉）。
                CE_IndentLines(hwnd, shift ? -4 : 4);
                return 0;
            }
            else
            {
                int col = DispColAtOffset(st, st->caret);
                int tab = 4;
                int spaces = tab - (col % tab);
                DoInsert(hwnd, st, st->caret, st->caret, std::wstring(static_cast<size_t>(spaces), L' '));
            }
            return 0;
        }
        return 0;
    }

    case WM_LBUTTONDOWN:
    {
        EditorState *st = GetState(hwnd);
        if (!st)
            break;
        HideCompletion(hwnd, st);
        SetFocus(hwnd);
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        size_t pos = ClickCaretOffset(hwnd, st, x, y);
        st->desiredCol = -1;
        ResetCaretBlink(hwnd, st);

        // Shift+单击：从原来的锚点扩选到点击处（所有编辑器的通用行为）。
        if (GetKeyState(VK_SHIFT) & 0x8000)
        {
            SetCapture(hwnd);
            st->dragging = true;
            st->dragSelect = false;
            st->dragMove = false;
            st->caret = pos;
            st->hasSel = (st->anchor != st->caret);
            EnsureCaretVisible(hwnd, st);
            NotifySelChange(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // Alt+单击：把现在的位置留成一个额外光标，主光标落到点击处（多光标）。
        if (GetKeyState(VK_MENU) & 0x8000)
        {
            if (st->caret != pos)
                st->extraCursors.push_back(st->caret);
            st->caret = pos;
            st->anchor = pos;
            st->hasSel = false;
            EnsureCaretVisible(hwnd, st);
            NotifySelChange(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // 点行号槽：整行选中（Notepad++ / VSCode 的做法），可以继续拖动扩行。
        if (x < st->gutterW)
        {
            const int row = st->topRow + y / (std::max)(1, st->lineH);
            int line = LineOfRow(hwnd, st, row);
            if (line >= LineCount(st))
                line = LineCount(st) - 1;
            if (line < 0)
                line = 0;
            const size_t ls = LineStart(st, line);
            size_t le = ls + LineContentLen(st, line);
            if (le < st->text.size() && st->text[le] == L'\n')
                ++le;
            st->anchor = ls;
            st->caret = le;
            st->hasSel = true;
            st->dragSelect = false;
            st->dragMove = false;
            st->dragging = true;
            SetCapture(hwnd);
            EnsureCaretVisible(hwnd, st);
            NotifySelChange(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // 按在已有选区里面：先不破坏选区，等鼠标动起来再决定是"拖动移动文字"
        // 还是"只想把光标挪到这里"。
        if (st->hasSel)
        {
            const size_t a = (std::min)(st->anchor, st->caret);
            const size_t b = (std::max)(st->anchor, st->caret);
            if (pos >= a && pos <= b)
            {
                st->dragSelect = true;
                st->dragMove = false;
                st->dropShown = false;
                st->dragFrom.x = x;
                st->dragFrom.y = y;
                st->dragClickAt = pos;
                SetCapture(hwnd);
                return 0;
            }
        }

        SetCapture(hwnd);
        st->dragging = true;
        st->anchor = pos;
        st->caret = pos;
        st->hasSel = false;
        EnsureCaretVisible(hwnd, st);
        NotifySelChange(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE:
    {
        EditorState *st = GetState(hwnd);
        if (!st)
            break;
        const int x = GET_X_LPARAM(lParam);
        const int y = GET_Y_LPARAM(lParam);

        if (st->dragSelect && (wParam & MK_LBUTTON))
        {
            if (!st->dragMove)
            {
                const int dx = x - st->dragFrom.x;
                const int dy = y - st->dragFrom.y;
                if (dx * dx + dy * dy >= 25) // 5px 阈值，防手抖把选中给拖没了
                {
                    st->dragMove = true;
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                }
            }
            if (st->dragMove)
            {
                size_t pos = ClickCaretOffset(hwnd, st, x, y);
                if (!st->dropShown || pos != st->dropPos)
                {
                    st->dropPos = pos;
                    st->dropShown = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }

        if (st->dragging && (wParam & MK_LBUTTON))
        {
            // 拖到窗口上下边缘之外时自动滚动（所有编辑器都有的手感）：
            // 按超出的像素数折算成行数，滚完再把鼠标坐标夹回可视区。
            const int h = ClientHeight(hwnd);
            const int lh = (std::max)(1, st->lineH);
            int steps = 0;
            if (y < 0)
                steps = -(((-y) + lh - 1) / lh);
            else if (y >= h)
                steps = ((y - h) / lh) + 1;
            if (steps != 0)
            {
                st->topRow += steps;
                UpdateScrollbars(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            const int yc = (std::min)((std::max)(y, 0), (std::max)(0, h - 1));
            size_t pos = ClickCaretOffset(hwnd, st, x, yc);
            if (pos != st->caret)
            {
                st->caret = pos;
                st->hasSel = (st->anchor != st->caret);
                EnsureCaretVisible(hwnd, st);
                NotifySelChange(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    }
    case WM_LBUTTONUP:
    {
        EditorState *st = GetState(hwnd);
        if (st)
        {
            if (st->dragSelect)
            {
                const bool moved = st->dragMove;
                const size_t drop = st->dropPos;
                st->dragSelect = false;
                st->dragMove = false;
                st->dropShown = false;
                st->dragging = false;
                ReleaseCapture();
                if (moved)
                {
                    // 把选中的那段文字挪到松开鼠标的位置
                    const size_t a = (std::min)(st->anchor, st->caret);
                    const size_t b = (std::max)(st->anchor, st->caret);
                    if (a < b && !(drop >= a && drop <= b))
                    {
                        std::wstring movedText = st->text.substr(a, b - a);
                        DoInsert(hwnd, st, a, b, L"");
                        const size_t insPos = (drop > b) ? drop - (b - a) : drop;
                        DoInsert(hwnd, st, insPos, insPos, movedText);
                        st->anchor = insPos;
                        st->caret = insPos + movedText.size();
                        st->hasSel = (st->anchor != st->caret);
                        EnsureCaretVisible(hwnd, st);
                        NotifySelChange(hwnd);
                    }
                }
                else
                {
                    // 没拖动：当普通点击，光标落到按下的位置
                    st->anchor = st->dragClickAt;
                    st->caret = st->dragClickAt;
                    st->hasSel = false;
                    EnsureCaretVisible(hwnd, st);
                    NotifySelChange(hwnd);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            st->dragging = false;
            ReleaseCapture();
        }
        return 0;
    }
    case WM_CAPTURECHANGED:
    {
        // 拖拽途中被别的窗口抢走鼠标捕获（Alt+Tab、弹出窗口等）时要收尾，
        // 否则 dragSelect / dragging 会一直挂着，下一次移动鼠标会误触发拖放。
        EditorState *st = GetState(hwnd);
        if (st)
        {
            if (st->dragSelect && !st->dragMove)
            {
                st->anchor = st->dragClickAt;
                st->caret = st->dragClickAt;
                st->hasSel = false;
            }
            st->dragging = false;
            st->dragSelect = false;
            st->dragMove = false;
            st->dropShown = false;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK:
    {
        EditorState *st = GetState(hwnd);
        if (!st)
            break;
        HideCompletion(hwnd, st);
        SetFocus(hwnd);
        SetCapture(hwnd);
        st->dragging = true;
        st->desiredCol = -1;
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        int row = st->topRow + y / (std::max)(1, st->lineH);
        int disp = (x - st->gutterW) / (std::max)(1, st->charW);
        if (disp < 0)
            disp = 0;
        size_t pos = OffsetAt(hwnd, st, row, disp);

        // 连点三次：整行选中（连同行尾换行，粘贴/拖动时行是完整的）。
        const DWORD now = GetTickCount();
        const bool triple = (now - st->lastDblTick < 600) &&
                            abs(x - st->lastDblPt.x) <= 4 && abs(y - st->lastDblPt.y) <= 4;
        st->lastDblTick = triple ? 0 : now;
        st->lastDblPt.x = x;
        st->lastDblPt.y = y;
        if (triple)
        {
            const int line = LineOfOffset(st, pos);
            const size_t ls = LineStart(st, line);
            const size_t le = ls + LineContentLen(st, line);
            st->anchor = ls;
            st->caret = (le < st->text.size()) ? le + 1 : le;
            st->hasSel = true;
            EnsureCaretVisible(hwnd, st);
            NotifySelChange(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        size_t a = pos, b = pos;
        while (a > 0 && IsIdentifierChar(st->text[a - 1]))
            --a;
        while (b < st->text.size() && IsIdentifierChar(st->text[b]))
            ++b;
        st->anchor = a;
        st->caret = b;
        st->hasSel = (a != b);
        NotifySelChange(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_MOUSEWHEEL:
    {
        EditorState *st = GetState(hwnd);
        if (!st)
            break;
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        HideCompletion(hwnd, st);
        if (GetKeyState(VK_CONTROL) & 0x8000)
        {
            SendMessageW(GetParent(hwnd), WM_COMMAND, delta > 0 ? IDM_VIEW_ZOOMIN : IDM_VIEW_ZOOMOUT, 0);
            return 0;
        }
        if (LOWORD(wParam) & MK_SHIFT)
        {
            if (!st->wrap)
            {
                st->leftChar += (delta > 0 ? -3 : 3);
                UpdateScrollbars(hwnd, st);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        UINT lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        if (lines == static_cast<UINT>(WHEEL_PAGESCROLL))
            lines = static_cast<UINT>(VisibleRows(hwnd, st));
        int step = (delta > 0 ? -static_cast<int>(lines) : static_cast<int>(lines));
        st->topRow += step;
        UpdateScrollbars(hwnd, st);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_VSCROLL:
    {
        EditorState *st = GetState(hwnd);
        if (!st)
            break;
        int vis = VisibleRows(hwnd, st);
        int total = TotalRows(hwnd, st);
        int maxRow = (std::max)(0, total - vis);
        switch (LOWORD(wParam))
        {
        case SB_LINEUP: st->topRow -= 1; break;
        case SB_LINEDOWN: st->topRow += 1; break;
        case SB_PAGEUP: st->topRow -= vis; break;
        case SB_PAGEDOWN: st->topRow += vis; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
        {
            SCROLLINFO si = {};
            si.cbSize = sizeof(si);
            si.fMask = SIF_TRACKPOS;
            GetScrollInfo(hwnd, SB_VERT, &si);
            st->topRow = si.nTrackPos;
            break;
        }
        case SB_TOP: st->topRow = 0; break;
        case SB_BOTTOM: st->topRow = maxRow; break;
        default: return 0;
        }
        if (st->topRow < 0)
            st->topRow = 0;
        if (st->topRow > maxRow)
            st->topRow = maxRow;
        UpdateScrollbars(hwnd, st);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_HSCROLL:
    {
        EditorState *st = GetState(hwnd);
        if (!st || st->wrap)
            return 0;
        int fc = FitChars(hwnd, st);
        int maxLen = MaxLineLen(st);
        int maxChar = (std::max)(0, maxLen - fc);
        switch (LOWORD(wParam))
        {
        case SB_LINELEFT: st->leftChar -= 1; break;
        case SB_LINERIGHT: st->leftChar += 1; break;
        case SB_PAGELEFT: st->leftChar -= fc; break;
        case SB_PAGERIGHT: st->leftChar += fc; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
        {
            SCROLLINFO si = {};
            si.cbSize = sizeof(si);
            si.fMask = SIF_TRACKPOS;
            GetScrollInfo(hwnd, SB_HORZ, &si);
            st->leftChar = si.nTrackPos;
            break;
        }
        case SB_LEFT: st->leftChar = 0; break;
        case SB_RIGHT: st->leftChar = maxChar; break;
        default: return 0;
        }
        if (st->leftChar < 0)
            st->leftChar = 0;
        if (st->leftChar > maxChar)
            st->leftChar = maxChar;
        UpdateScrollbars(hwnd, st);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    // RichEdit messages used elsewhere in the app (find/replace/goto dialogs).
    case EM_GETSEL:
    {
        EditorState *st = GetState(hwnd);
        if (!st)
            break;
        if (wParam)
            *reinterpret_cast<DWORD *>(wParam) = static_cast<DWORD>((std::min)(st->anchor, st->caret));
        if (lParam)
            *reinterpret_cast<DWORD *>(lParam) = static_cast<DWORD>((std::max)(st->anchor, st->caret));
        return 0;
    }
    case EM_SETSEL:
        CE_SetSelection(hwnd, static_cast<DWORD>(wParam), static_cast<DWORD>(lParam));
        return 0;
    case EM_REPLACESEL:
        CE_ReplaceSelection(hwnd, reinterpret_cast<const wchar_t *>(lParam));
        return 0;
    case EM_SCROLLCARET:
        CE_ScrollCaret(hwnd);
        return 0;
    case EM_EXLINEFROMCHAR:
        return CE_LineFromChar(hwnd, static_cast<DWORD>(lParam));
    case EM_LINEINDEX:
        return CE_LineIndex(hwnd, static_cast<int>(wParam));
    case EM_CANUNDO:
        return CE_CanUndo(hwnd) ? 1 : 0;
    case EM_UNDO:
    case WM_UNDO:
        CE_Undo(hwnd);
        return 0;
    case EM_SETBKGNDCOLOR:
    case EM_SETCHARFORMAT:
        InvalidateRect(hwnd, nullptr, TRUE);
        return 0;

    case WM_CUT:
        DoCut(hwnd, GetState(hwnd));
        return 0;
    case WM_COPY:
        DoCopy(hwnd, GetState(hwnd));
        return 0;
    case WM_PASTE:
        DoPaste(hwnd, GetState(hwnd));
        return 0;
    case WM_CLEAR:
        DeleteSelection(hwnd, GetState(hwnd));
        return 0;

    case WM_GETTEXTLENGTH:
    {
        EditorState *st = GetState(hwnd);
        return st ? static_cast<LRESULT>(st->text.size()) : 0;
    }
    case WM_GETTEXT:
    {
        EditorState *st = GetState(hwnd);
        if (!st)
            break;
        int max = static_cast<int>(wParam);
        if (max > 1 && lParam)
        {
            std::wstring s = st->text;
            if (static_cast<int>(s.size()) >= max)
                s.resize(max - 1);
            wcscpy_s(reinterpret_cast<wchar_t *>(lParam), max, s.c_str());
            return static_cast<int>(s.size());
        }
        return 0;
    }
    case WM_SETTEXT:
        CE_SetText(hwnd, reinterpret_cast<const wchar_t *>(lParam));
        return TRUE;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ------------------------------------------------------------------ */
/*  Registration & creation                                            */
/* ------------------------------------------------------------------ */

bool RegisterCodeEditorClasses(HINSTANCE hInstance)
{
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.hInstance = hInstance;
    wc.lpfnWndProc = CodeEditorWndProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
    wc.lpszClassName = L"LegacyCodeEdit";
    if (!RegisterClassExW(&wc))
        return false;

    WNDCLASSEXW wcp = {};
    wcp.cbSize = sizeof(wcp);
    wcp.hInstance = hInstance;
    wcp.lpfnWndProc = CompletionWndProc;
    wcp.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcp.lpszClassName = kCompletionClass;
    if (!RegisterClassExW(&wcp))
        return false;
    return true;
}

HWND CreateCodeEditor(HWND parent, HMENU id, HINSTANCE hInstance)
{
    return CreateWindowExW(0, L"LegacyCodeEdit", nullptr,
                           WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL,
                           0, 0, 100, 100, parent, id, hInstance, nullptr);
}

