/*
   ▄████████  ▄██████▄     ▄████████  ▄█        ▄██████▄   ▄██████▄     ▄███████▄
  ███    ███ ███    ███   ███    ███ ███       ███    ███ ███    ███   ███    ███
  ███    █▀  ███    ███   ███    ███ ███       ███    ███ ███    ███   ███    ███
 ▄███▄▄▄     ███    ███  ▄███▄▄▄▄██▀ ███       ███    ███ ███    ███   ███    ███
▀▀███▀▀▀     ███    ███ ▀▀███▀▀▀▀▀   ███       ███    ███ ███    ███ ▀█████████▀
  ███        ███    ███ ▀███████████ ███       ███    ███ ███    ███   ███
  ███        ███    ███   ███    ███ ███▌    ▄ ███    ███ ███    ███   ███
  ███         ▀██████▀    ███    ███ █████▄▄██  ▀██████▀   ▀██████▀   ▄████▀

  A custom, fully self-drawn code editor control.
  Owns its own text model, caret, selection, scrolling, undo/redo, clipboard,
  real-time syntax highlighting and code completion. Replaces the RichEdit
  control ("abandon the rich-text approach"). Handles the standard edit
  messages used elsewhere in the app (EM_GETSEL / EM_SETSEL / EM_REPLACESEL /
  EM_SCROLLCARET / EM_EXLINEFROMCHAR / EM_LINEINDEX / EM_CANUNDO / EM_UNDO /
  WM_CUT / WM_COPY / WM_PASTE / WM_CLEAR) so find/replace/goto keep working.
*/

#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <utility>

bool RegisterCodeEditorClasses(HINSTANCE hInstance);
HWND CreateCodeEditor(HWND parent, HMENU id, HINSTANCE hInstance);

// --- text / selection --------------------------------------------------
std::wstring CE_GetText(HWND hwnd);
void CE_SetText(HWND hwnd, const std::wstring &text);
void CE_GetSelection(HWND hwnd, DWORD *start, DWORD *end);
void CE_SetSelection(HWND hwnd, DWORD start, DWORD end);
void CE_ReplaceSelection(HWND hwnd, const wchar_t *text);
int CE_LineFromChar(HWND hwnd, DWORD pos);
int CE_LineIndex(HWND hwnd, int line);
void CE_ScrollCaret(HWND hwnd);
std::pair<int, int> CE_GetCursor(HWND hwnd);

// --- editing -----------------------------------------------------------
void CE_Undo(HWND hwnd);
void CE_Redo(HWND hwnd);
bool CE_CanUndo(HWND hwnd);
void CE_SelectAll(HWND hwnd);
void CE_InsertAtCaret(HWND hwnd, const std::wstring &s);

// --- appearance / language ---------------------------------------------
void CE_SetFont(HWND hwnd, HFONT font);
void CE_SetWordWrap(HWND hwnd, bool wrap);
bool CE_GetWordWrap(HWND hwnd);
bool CE_WhitespaceVisible(HWND hwnd);
void CE_Refresh(HWND hwnd);
// Code-check toggle: drop the red diagnostic lines / pending popup when it is
// switched off, rescan the document when it is switched back on.
void CE_SetCodeCheck(HWND hwnd);
void CE_SetLanguage(HWND hwnd, const struct LanguageDef *lang);
// Remember the current file's path so semantic scanning can resolve and
// follow the document's local #include "..." headers.
void CE_SetFilePath(HWND hwnd, const std::wstring &path);

// --- bookmarks / line editing ------------------------------------------
int CE_CaretLine(HWND hwnd);
void CE_ToggleBookmark(HWND hwnd);
bool CE_NextBookmark(HWND hwnd, bool backward);
int CE_BookmarkCount(HWND hwnd);
void CE_ClearFileBookmarks(HWND hwnd);
void CE_ClearAllBookmarks();
// 注释/取消注释选中行（按当前语言的行注释符）。
void CE_ToggleComment(HWND hwnd);
// 选中内容转大写/小写；无选中时作用于整篇。
void CE_ChangeCase(HWND hwnd, bool upper);

// --- 行级编辑 / 大纲 / 多光标 -------------------------------------------
void CE_IndentLines(HWND hwnd, int delta);      // +4 / -4 空格
void CE_MoveLines(HWND hwnd, int dir);          // -1 上移, +1 下移
void CE_DuplicateLines(HWND hwnd);              // Ctrl+D：当前行/选中行复制一份
void CE_DeleteLines(HWND hwnd);                 // Ctrl+Shift+K：删除当前行/选中行
void CE_SelectLines(HWND hwnd);                 // Ctrl+L：选中当前行/选中行
void CE_SortLines(HWND hwnd);
void CE_JoinLines(HWND hwnd);
void CE_TrimTrailing(HWND hwnd);
void CE_ConvertIndent(HWND hwnd, bool toTabs);  // 空格 → 制表符 / 反向
void CE_FormatDocument(HWND hwnd, bool selectionOnly);
void CE_ToggleBlockComment(HWND hwnd);
void CE_ExpandSelection(HWND hwnd, int mode);   // 0 行 1 词 2 包含块
void CE_ShrinkSelection(HWND hwnd);
void CE_ToggleWhitespace(HWND hwnd);
void CE_GotoMethod(HWND hwnd, bool next);
void CE_CollectOutline(HWND hwnd, std::vector<std::wstring> &names, std::vector<int> &lines);
void CE_MoveSubword(HWND hwnd, bool forward);
void CE_ClearExtraCursors(HWND hwnd);
int CE_ExtraCursorCount(HWND hwnd);

// "Force compile": cancel any pending code-check popup (debounced WM_TIMER)
// so the build can proceed without the checker nagging.
void CE_SuppressPendingCheck(HWND hwnd);

// --- code completion ---------------------------------------------------
void CE_RequestCompletion(HWND hwnd);
void CE_CommitCompletion(HWND hwnd);

LRESULT CALLBACK CodeEditorWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
