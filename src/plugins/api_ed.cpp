// 插件 API —— 方向五：编辑器与文档操作（50 个）
// QNP_Ed*：文本整篇/行级读写、光标与选区、查找替换、书签、缩进、注释、
// 大小写、排序、格式、换行、修改标记、语言、字号、重绘。
#include "plugin.h"
#include "codeeditor.h"
#include "editor.h"
#include "tabs.h"
#include "syntax.h"
#include "ui.h"
#include "core/globals.h"

#include <windows.h>
#include <algorithm>
#include <string>
#include <vector>

namespace
{
std::wstring GetAll()
{
    return g_hwndEditor ? CE_GetText(g_hwndEditor) : std::wstring();
}

void PutAll(const std::wstring &text, DWORD caret)
{
    if (!g_hwndEditor)
        return;
    CE_SetText(g_hwndEditor, text);
    const DWORD len = static_cast<DWORD>(text.size());
    if (caret > len)
        caret = len;
    CE_SetSelection(g_hwndEditor, caret, caret);
    CE_ScrollCaret(g_hwndEditor);
    TabsMarkActiveModified();
}

DWORD LineStartOf(const std::wstring &text, int line)
{
    DWORD pos = 0;
    int cur = 0;
    while (pos < text.size() && cur < line)
    {
        if (text[pos] == L'\n')
            ++cur;
        ++pos;
    }
    return pos;
}

int LineCountOf(const std::wstring &text)
{
    int n = 1;
    for (wchar_t c : text)
        if (c == L'\n')
            ++n;
    return n;
}

int FindText(const std::wstring &text, const std::wstring &needle, int from, bool matchCase, bool forward)
{
    if (needle.empty() || !g_hwndEditor)
        return -1;
    std::wstring hay = text;
    std::wstring pat = needle;
    if (!matchCase)
    {
        hay = text;
        pat = needle;
        CharLowerBuffW(hay.data(), static_cast<DWORD>(hay.size()));
        CharLowerBuffW(pat.data(), static_cast<DWORD>(pat.size()));
    }
    if (forward)
    {
        if (from < 0)
            from = 0;
        if (static_cast<size_t>(from) > hay.size())
            return -1;
        const size_t p = hay.find(pat, static_cast<size_t>(from));
        return p == std::wstring::npos ? -1 : static_cast<int>(p);
    }
    int at = from < 0 ? static_cast<int>(hay.size()) : from;
    if (at > static_cast<int>(hay.size()))
        at = static_cast<int>(hay.size());
    while (at >= 0)
    {
        const size_t p = hay.rfind(pat, static_cast<size_t>(at));
        if (p == std::wstring::npos)
            return -1;
        return static_cast<int>(p);
    }
    return -1;
}

int CopyOut(const std::wstring &s, wchar_t *buf, int cap)
{
    if (!buf || cap <= 0)
        return 0;
    const int n = (cap - 1 < static_cast<int>(s.size())) ? cap - 1 : static_cast<int>(s.size());
    if (n > 0)
        memcpy(buf, s.c_str(), static_cast<size_t>(n) * sizeof(wchar_t));
    buf[n > 0 ? n : 0] = 0;
    return n;
}
} // namespace

extern "C" __declspec(dllexport) int QNP_EdTextLen()
{
    return g_hwndEditor ? static_cast<int>(GetAll().size()) : 0;
}

extern "C" __declspec(dllexport) int QNP_EdGetText(wchar_t *buf, int cap)
{
    return CopyOut(GetAll(), buf, cap);
}

extern "C" __declspec(dllexport) int QNP_EdSetText(const wchar_t *text)
{
    if (!g_hwndEditor)
        return 0;
    CE_SetText(g_hwndEditor, text ? std::wstring(text) : std::wstring());
    TabsMarkActiveModified();
    return 1;
}

extern "C" __declspec(dllexport) int QNP_EdLineCount()
{
    return g_hwndEditor ? LineCountOf(GetAll()) : 0;
}

extern "C" __declspec(dllexport) int QNP_EdLineLength(int line)
{
    if (!g_hwndEditor || line < 0)
        return -1;
    const std::wstring text = GetAll();
    const DWORD s = LineStartOf(text, line);
    if (s >= text.size() && line >= LineCountOf(text))
        return -1;
    const size_t hit = text.find(L'\n', s);
    DWORD e = (hit == std::wstring::npos) ? static_cast<DWORD>(text.size()) : static_cast<DWORD>(hit);
    return static_cast<int>(e - s);
}

extern "C" __declspec(dllexport) int QNP_EdGetLine(int line, wchar_t *buf, int cap)
{
    if (!g_hwndEditor || line < 0)
        return -1;
    const std::wstring text = GetAll();
    const DWORD s = LineStartOf(text, line);
    if (s > text.size())
        return -1;
    const size_t hit = text.find(L'\n', s);
    DWORD e = (hit == std::wstring::npos) ? static_cast<DWORD>(text.size()) : static_cast<DWORD>(hit);
    return CopyOut(text.substr(s, e - s), buf, cap);
}

extern "C" __declspec(dllexport) int QNP_EdCaretLine()
{
    return g_hwndEditor ? CE_CaretLine(g_hwndEditor) : 0;
}

extern "C" __declspec(dllexport) int QNP_EdCaretPos()
{
    if (!g_hwndEditor)
        return 0;
    const std::pair<int, int> c = CE_GetCursor(g_hwndEditor);
    return c.second;
}

extern "C" __declspec(dllexport) void QNP_EdSetCaretPos(int pos)
{
    if (!g_hwndEditor)
        return;
    const DWORD p = static_cast<DWORD>(pos < 0 ? 0 : pos);
    CE_SetSelection(g_hwndEditor, p, p);
    CE_ScrollCaret(g_hwndEditor);
}

extern "C" __declspec(dllexport) int QNP_EdSelectionStart()
{
    if (!g_hwndEditor)
        return 0;
    DWORD s = 0, e = 0;
    CE_GetSelection(g_hwndEditor, &s, &e);
    return static_cast<int>(s);
}

extern "C" __declspec(dllexport) int QNP_EdSelectionEnd()
{
    if (!g_hwndEditor)
        return 0;
    DWORD s = 0, e = 0;
    CE_GetSelection(g_hwndEditor, &s, &e);
    return static_cast<int>(e);
}

extern "C" __declspec(dllexport) void QNP_EdSetSelection(int start, int end)
{
    if (!g_hwndEditor)
        return;
    const DWORD s = static_cast<DWORD>(start < 0 ? 0 : start);
    const DWORD e = static_cast<DWORD>(end < 0 ? 0 : end);
    CE_SetSelection(g_hwndEditor, s, e);
    CE_ScrollCaret(g_hwndEditor);
}

extern "C" __declspec(dllexport) int QNP_EdSelectionText(wchar_t *buf, int cap)
{
    if (!g_hwndEditor)
        return 0;
    DWORD s = 0, e = 0;
    CE_GetSelection(g_hwndEditor, &s, &e);
    const std::wstring all = GetAll();
    if (s > all.size())
        s = static_cast<DWORD>(all.size());
    if (e > all.size())
        e = static_cast<DWORD>(all.size());
    if (e <= s)
        return 0;
    return CopyOut(all.substr(s, e - s), buf, cap);
}

extern "C" __declspec(dllexport) void QNP_EdSelectAll()
{
    if (g_hwndEditor)
        CE_SelectAll(g_hwndEditor);
}

extern "C" __declspec(dllexport) void QNP_EdSelectLine(int line)
{
    if (!g_hwndEditor)
        return;
    const std::wstring text = GetAll();
    const DWORD s = LineStartOf(text, line);
    const size_t hit = text.find(L'\n', s);
    DWORD e = (hit == std::wstring::npos) ? static_cast<DWORD>(text.size()) : static_cast<DWORD>(hit);
    CE_SetSelection(g_hwndEditor, s, e);
}

extern "C" __declspec(dllexport) int QNP_EdSelectWord(const wchar_t *word)
{
    if (!g_hwndEditor || !word || !*word)
        return 0;
    const std::wstring text = GetAll();
    const std::wstring w = word;
    size_t p = text.find(w);
    if (p == std::wstring::npos)
        return 0;
    CE_SetSelection(g_hwndEditor, static_cast<DWORD>(p), static_cast<DWORD>(p + w.size()));
    CE_ScrollCaret(g_hwndEditor);
    return 1;
}

extern "C" __declspec(dllexport) void QNP_EdClearSelection()
{
    if (!g_hwndEditor)
        return;
    const std::pair<int, int> c = CE_GetCursor(g_hwndEditor);
    CE_SetSelection(g_hwndEditor, static_cast<DWORD>(c.second), static_cast<DWORD>(c.second));
    CE_ScrollCaret(g_hwndEditor);
}

extern "C" __declspec(dllexport) void QNP_EdInsertText(const wchar_t *text)
{
    if (g_hwndEditor && text)
        CE_InsertAtCaret(g_hwndEditor, text);
}

extern "C" __declspec(dllexport) int QNP_EdInsertAt(int pos, const wchar_t *text)
{
    if (!g_hwndEditor || !text)
        return -1;
    std::wstring all = GetAll();
    if (pos < 0)
        pos = 0;
    if (static_cast<size_t>(pos) > all.size())
        pos = static_cast<int>(all.size());
    all.insert(static_cast<size_t>(pos), text);
    PutAll(all, static_cast<DWORD>(pos + static_cast<int>(wcslen(text))));
    return pos;
}

extern "C" __declspec(dllexport) int QNP_EdDeleteRange(int start, int end)
{
    if (!g_hwndEditor || start < 0 || end <= start)
        return 0;
    std::wstring all = GetAll();
    if (static_cast<size_t>(start) >= all.size())
        return 0;
    if (static_cast<size_t>(end) > all.size())
        end = static_cast<int>(all.size());
    all.erase(static_cast<size_t>(start), static_cast<size_t>(end - start));
    PutAll(all, static_cast<DWORD>(start));
    return 1;
}

extern "C" __declspec(dllexport) int QNP_EdReplaceRange(int start, int end, const wchar_t *text)
{
    if (!g_hwndEditor || start < 0)
        return 0;
    std::wstring all = GetAll();
    if (static_cast<size_t>(start) > all.size())
        return 0;
    if (end < start)
        end = start;
    if (static_cast<size_t>(end) > all.size())
        end = static_cast<int>(all.size());
    const std::wstring repl = text ? text : L"";
    all.replace(static_cast<size_t>(start), static_cast<size_t>(end - start), repl);
    PutAll(all, static_cast<DWORD>(start + static_cast<int>(repl.size())));
    return 1;
}

extern "C" __declspec(dllexport) int QNP_EdReplaceAll(const wchar_t *find, const wchar_t *repl, int matchCase)
{
    if (!g_hwndEditor || !find || !*find)
        return 0;
    std::wstring all = GetAll();
    const std::wstring pat = find;
    const std::wstring rep = repl ? repl : L"";
    std::wstring hay = all;
    std::wstring low = pat;
    if (!matchCase)
        CharLowerBuffW(hay.data(), static_cast<DWORD>(hay.size()));
    if (!matchCase)
        CharLowerBuffW(low.data(), static_cast<DWORD>(low.size()));
    int count = 0;
    size_t p = 0;
    while (true)
    {
        const size_t hit = hay.find(low, p);
        if (hit == std::wstring::npos)
            break;
        all.replace(hit, low.size(), rep);
        hay.replace(hit, low.size(), rep);
        p = hit + rep.size();
        ++count;
        if (count > 100000)
            break;
    }
    if (count > 0)
        PutAll(all, 0);
    return count;
}

extern "C" __declspec(dllexport) int QNP_EdFind(const wchar_t *find, int from, int matchCase, int forward)
{
    if (!g_hwndEditor || !find)
        return -1;
    return FindText(GetAll(), find, from, matchCase != 0, forward != 0);
}

extern "C" __declspec(dllexport) int QNP_EdCount(const wchar_t *find, int matchCase)
{
    if (!find || !*find)
        return 0;
    std::wstring hay = GetAll();
    std::wstring pat = find;
    if (!matchCase)
    {
        CharLowerBuffW(hay.data(), static_cast<DWORD>(hay.size()));
        CharLowerBuffW(pat.data(), static_cast<DWORD>(pat.size()));
    }
    int n = 0;
    size_t p = 0;
    while (true)
    {
        const size_t hit = hay.find(pat, p);
        if (hit == std::wstring::npos)
            break;
        ++n;
        p = hit + pat.size();
        if (n > 1000000)
            break;
    }
    return n;
}

extern "C" __declspec(dllexport) int QNP_EdWordAtCaret(wchar_t *buf, int cap)
{
    if (!g_hwndEditor)
        return 0;
    const std::wstring all = GetAll();
    const int pos = QNP_EdCaretPos();
    size_t a = static_cast<size_t>(pos < 0 ? 0 : pos);
    if (a > all.size())
        a = all.size();
    size_t s = a, e = a;
    while (s > 0 && IsIdentifierChar(all[s - 1]))
        --s;
    while (e < all.size() && IsIdentifierChar(all[e]))
        ++e;
    if (e <= s)
    {
        if (buf && cap > 0)
            buf[0] = 0;
        return 0;
    }
    return CopyOut(all.substr(s, e - s), buf, cap);
}

extern "C" __declspec(dllexport) void QNP_EdUndo()
{
    if (g_hwndEditor)
        CE_Undo(g_hwndEditor);
}

extern "C" __declspec(dllexport) void QNP_EdRedo()
{
    if (g_hwndEditor)
        CE_Redo(g_hwndEditor);
}

extern "C" __declspec(dllexport) int QNP_EdCanUndo()
{
    return (g_hwndEditor && CE_CanUndo(g_hwndEditor)) ? 1 : 0;
}

extern "C" __declspec(dllexport) void QNP_EdToggleBookmark()
{
    if (g_hwndEditor)
        CE_ToggleBookmark(g_hwndEditor);
}

extern "C" __declspec(dllexport) int QNP_EdBookmarkCount()
{
    return g_hwndEditor ? CE_BookmarkCount(g_hwndEditor) : 0;
}

extern "C" __declspec(dllexport) int QNP_EdNextBookmark(int backward)
{
    if (!g_hwndEditor)
        return 0;
    return CE_NextBookmark(g_hwndEditor, backward != 0) ? 1 : 0;
}

extern "C" __declspec(dllexport) void QNP_EdGotoLine(int line)
{
    if (!g_hwndEditor)
        return;
    if (line < 0)
        line = 0;
    const DWORD p = LineStartOf(GetAll(), line);
    CE_SetSelection(g_hwndEditor, p, p);
    CE_ScrollCaret(g_hwndEditor);
}

extern "C" __declspec(dllexport) void QNP_EdScrollCaret()
{
    if (g_hwndEditor)
        CE_ScrollCaret(g_hwndEditor);
}

extern "C" __declspec(dllexport) int QNP_EdLineFromPos(int pos)
{
    return g_hwndEditor ? CE_LineFromChar(g_hwndEditor, static_cast<DWORD>(pos < 0 ? 0 : pos)) : 0;
}

extern "C" __declspec(dllexport) int QNP_EdPosFromLine(int line, int col)
{
    const std::wstring text = GetAll();
    const DWORD s = LineStartOf(text, line < 0 ? 0 : line);
    const size_t hit = text.find(L'\n', s);
    DWORD e = (hit == std::wstring::npos) ? static_cast<DWORD>(text.size()) : static_cast<DWORD>(hit);
    int p = static_cast<int>(s) + (col < 0 ? 0 : col);
    if (p > static_cast<int>(e))
        p = static_cast<int>(e);
    return p;
}

extern "C" __declspec(dllexport) int QNP_EdLineColFromPos(int pos, int *line, int *col)
{
    if (!g_hwndEditor || !line || !col)
        return 0;
    const std::wstring text = GetAll();
    int p = pos < 0 ? 0 : pos;
    if (static_cast<size_t>(p) > text.size())
        p = static_cast<int>(text.size());
    const int l = CE_LineFromChar(g_hwndEditor, static_cast<DWORD>(p));
    const int s = static_cast<int>(LineStartOf(text, l));
    *line = l;
    *col = p - s;
    return 1;
}

extern "C" __declspec(dllexport) void QNP_EdIndent(int delta)
{
    if (g_hwndEditor)
        CE_IndentLines(g_hwndEditor, delta);
}

extern "C" __declspec(dllexport) void QNP_EdToggleComment()
{
    if (g_hwndEditor)
        CE_ToggleComment(g_hwndEditor);
}

extern "C" __declspec(dllexport) void QNP_EdCase(int upper)
{
    if (g_hwndEditor)
        CE_ChangeCase(g_hwndEditor, upper != 0);
}

extern "C" __declspec(dllexport) void QNP_EdSortLines()
{
    if (g_hwndEditor)
        CE_SortLines(g_hwndEditor);
}

extern "C" __declspec(dllexport) void QNP_EdJoinLines()
{
    if (g_hwndEditor)
        CE_JoinLines(g_hwndEditor);
}

extern "C" __declspec(dllexport) void QNP_EdTrimTrailing()
{
    if (g_hwndEditor)
        CE_TrimTrailing(g_hwndEditor);
}

extern "C" __declspec(dllexport) void QNP_EdFormat(int selectionOnly)
{
    if (g_hwndEditor)
        CE_FormatDocument(g_hwndEditor, selectionOnly != 0);
}

extern "C" __declspec(dllexport) int QNP_EdGetWordWrap()
{
    return (g_hwndEditor && CE_GetWordWrap(g_hwndEditor)) ? 1 : 0;
}

extern "C" __declspec(dllexport) void QNP_EdSetWordWrap(int on)
{
    if (!g_hwndEditor)
        return;
    CE_SetWordWrap(g_hwndEditor, on != 0);
}

extern "C" __declspec(dllexport) int QNP_EdGetModified()
{
    return g_state.modified ? 1 : 0;
}

extern "C" __declspec(dllexport) void QNP_EdSetModified(int on)
{
    g_state.modified = on != 0;
    if (on)
        TabsMarkActiveModified();
    else
        TabsNotifySaved();
    UpdateTitle();
}

extern "C" __declspec(dllexport) int QNP_EdSetLanguage(const wchar_t *id)
{
    if (!g_hwndEditor || !id)
        return 0;
    CE_SetLanguage(g_hwndEditor, LanguageById(id));
    CE_Refresh(g_hwndEditor);
    UpdateStatus();
    return 1;
}

extern "C" __declspec(dllexport) void QNP_EdSetFontSize(int px)
{
    if (px < 6)
        px = 6;
    if (px > 500)
        px = 500;
    g_state.fontSize = px;
    ApplyFont();
    CE_Refresh(g_hwndEditor);
}

extern "C" __declspec(dllexport) void QNP_EdRefresh()
{
    if (g_hwndEditor)
        CE_Refresh(g_hwndEditor);
}
