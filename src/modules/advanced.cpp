#include "advanced.h"

#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <objbase.h>

#include <string>
#include <vector>
#include <algorithm>

#include "codeeditor.h"
#include "buildprops.h"
#include "project.h"
#include "consolewindow.h"
#include "theme.h"
#include "dialog.h"
#include "lang/lang.h"
#include "core/storage.h"

namespace
{

bool Zh()
{
    const LangID id = GetCurrentLanguage();
    return id == LangID::ZH_CN || id == LangID::ZH_TW;
}

std::wstring T(const wchar_t *zh, const wchar_t *en)
{
    return Zh() ? std::wstring(zh) : std::wstring(en);
}

HFONT UiFont()
{
    return static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
}

// 一个最小可用的「输入一行文字」模态框，避免为每个功能都写一套对话框。
const wchar_t *kInputClass = L"QingxiAdvInput";

struct InputState
{
    std::wstring title;
    std::wstring prompt;
    std::wstring text;
    bool ok = false;
    HWND edit = nullptr;
};

LRESULT CALLBACK InputProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    InputState *st = reinterpret_cast<InputState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_CREATE)
    {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = static_cast<InputState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        SetWindowTextW(hwnd, st->title.c_str());

        HWND label = CreateWindowExW(0, L"STATIC", st->prompt.c_str(), WS_CHILD | WS_VISIBLE,
                                     16, 14, 388, 34, hwnd, nullptr, nullptr, nullptr);
        st->edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", st->text.c_str(),
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                   16, 52, 388, 24, hwnd, reinterpret_cast<HMENU>(101), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", Zh() ? L"确定" : L"OK",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                        246, 92, 76, 26, hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", Zh() ? L"取消" : L"Cancel",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        328, 92, 76, 26, hwnd, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
        for (HWND c : {label, st->edit})
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE);
        SetFocus(st->edit);
        SendMessageW(st->edit, EM_SETSEL, 0, -1);
        return 0;
    }
    if (msg == WM_COMMAND)
    {
        const int id = LOWORD(wParam);
        if (id == IDOK && st)
        {
            wchar_t buf[1024] = {};
            GetWindowTextW(st->edit, buf, 1024);
            st->text = buf;
            st->ok = true;
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDCANCEL)
        {
            DestroyWindow(hwnd);
            return 0;
        }
    }
    if (msg == WM_CLOSE)
    {
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool AskText(HWND owner, const std::wstring &title, const std::wstring &prompt,
             std::wstring &value, bool password = false)
{
    static bool registered = false;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    if (!registered)
    {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = InputProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = kInputClass;
        RegisterClassExW(&wc);
        registered = true;
    }

    InputState st;
    st.title = title;
    st.prompt = prompt;
    st.text = value;

    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kInputClass, title.c_str(),
                                WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_VISIBLE,
                                CW_USEDEFAULT, CW_USEDEFAULT, 430, 160, owner, nullptr, inst, &st);
    if (!hwnd)
        return false;
    (void)password;
    EnableWindow(owner, FALSE);
    MSG msg;
    while (IsWindow(hwnd) && GetMessageW(&msg, nullptr, 0, 0))
    {
        if (!IsDialogMessageW(hwnd, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    if (st.ok)
        value = st.text;
    return st.ok;
}

/* ---------------- 代码片段管理器 ---------------- */

struct Snippet
{
    const wchar_t *name;
    const wchar_t *code;
};

const Snippet kSnippets[] = {
    {L"for 循环", L"for (int i = 0; i < n; ++i)\n{\n    \n}\n"},
    {L"if / else", L"if (cond)\n{\n    \n}\nelse\n{\n    \n}\n"},
    {L"while 循环", L"while (cond)\n{\n    \n}\n"},
    {L"switch", L"switch (value)\n{\ncase 0:\n    break;\ndefault:\n    break;\n}\n"},
    {L"class 声明", L"class Name\n{\npublic:\n    Name();\n    ~Name();\n\nprivate:\n    \n};\n"},
    {L"#pragma once", L"#pragma once\n"},
    {L"main 函数", L"int main(int argc, char **argv)\n{\n    \n    return 0;\n}\n"},
    {L"try / catch", L"try\n{\n    \n}\ncatch (...)\n{\n    \n}\n"},
};

const wchar_t *kSnippetClass = L"QingxiAdvSnippets";

struct SnippetState
{
    HWND list = nullptr;
    HWND editor = nullptr;
    bool insert = false;
};

LRESULT CALLBACK SnippetProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    SnippetState *st = reinterpret_cast<SnippetState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_CREATE)
    {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = static_cast<SnippetState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        SetWindowTextW(hwnd, T(L"代码片段管理器", L"Code Snippets Manager").c_str());
        st->list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX",
                                   nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY,
                                   16, 14, 250, 250, hwnd, reinterpret_cast<HMENU>(201), nullptr, nullptr);
        for (const Snippet &s : kSnippets)
            SendMessageW(st->list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.name));
        SendMessageW(st->list, LB_SETCURSEL, 0, 0);
        SendMessageW(st->list, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE);
        CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_HSCROLL,
                        278, 14, 250, 250, hwnd, reinterpret_cast<HMENU>(202), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", T(L"插入", L"Insert").c_str(),
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                        278, 276, 100, 28, hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", T(L"关闭", L"Close").c_str(),
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        388, 276, 100, 28, hwnd, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
        return 0;
    }
    if (msg == WM_COMMAND)
    {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);
        if (id == 201 && code == LBN_SELCHANGE && st)
        {
            const int sel = static_cast<int>(SendMessageW(st->list, LB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < static_cast<int>(_countof(kSnippets)))
                SetWindowTextW(GetDlgItem(hwnd, 202), kSnippets[sel].code);
            return 0;
        }
        if (id == IDOK && st)
        {
            const int sel = static_cast<int>(SendMessageW(st->list, LB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < static_cast<int>(_countof(kSnippets)) && st->editor)
                CE_InsertAtCaret(st->editor, kSnippets[sel].code);
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDCANCEL)
        {
            DestroyWindow(hwnd);
            return 0;
        }
    }
    if (msg == WM_CLOSE)
    {
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ---------------- 选项 ---------------- */

struct OptionsState
{
    HWND editor = nullptr;
    bool dark = false;
    bool wrap = false;
    bool ws = false;
    bool check = false;
};

LRESULT CALLBACK OptionsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    OptionsState *st = reinterpret_cast<OptionsState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_CREATE)
    {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = static_cast<OptionsState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        SetWindowTextW(hwnd, T(L"选项", L"Options").c_str());

        struct Item { const wchar_t *zh; const wchar_t *en; int id; bool on; };
        const Item items[] = {
            {L"深色主题", L"Dark theme", 301, IsDarkMode()},
            {L"自动换行", L"Word wrap", 302, st->editor ? CE_GetWordWrap(st->editor) : false},
            {L"显示空白字符", L"Show whitespace", 303, st->editor ? CE_WhitespaceVisible(st->editor) : false},
            {L"代码检查（红线/提示）", L"Code checks", 304, true},
        };
        int y = 16;
        for (const Item &it : items)
        {
            const HMENU cid = reinterpret_cast<HMENU>(static_cast<INT_PTR>(it.id));
            HWND cb = CreateWindowExW(0, L"BUTTON", T(it.zh, it.en).c_str(),
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                      18, y, 320, 24, hwnd, cid, nullptr, nullptr);
            SendMessageW(cb, BM_SETCHECK, it.on ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(cb, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE);
            y += 30;
        }
        CreateWindowExW(0, L"BUTTON", T(L"确定", L"OK").c_str(),
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                        170, y + 6, 90, 28, hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", T(L"取消", L"Cancel").c_str(),
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                        268, y + 6, 90, 28, hwnd, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
        return 0;
    }
    if (msg == WM_COMMAND)
    {
        const int id = LOWORD(wParam);
        if (id == IDOK && st)
        {
            const bool wantDark = SendDlgItemMessageW(hwnd, 301, BM_GETCHECK, 0, 0) == BST_CHECKED;
            const bool wantWrap = SendDlgItemMessageW(hwnd, 302, BM_GETCHECK, 0, 0) == BST_CHECKED;
            const bool wantWs = SendDlgItemMessageW(hwnd, 303, BM_GETCHECK, 0, 0) == BST_CHECKED;
            const bool wantCheck = SendDlgItemMessageW(hwnd, 304, BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (wantDark != IsDarkMode())
                ToggleDarkMode();
            if (st->editor)
            {
                if (wantWrap != CE_GetWordWrap(st->editor))
                    CE_SetWordWrap(st->editor, wantWrap);
                if (wantWs != CE_WhitespaceVisible(st->editor))
                    CE_ToggleWhitespace(st->editor);
            }
            StorageSetDword(L"Software\\LegacyNotepad", L"CodeCheck", wantCheck ? 1u : 0u);
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDCANCEL)
        {
            DestroyWindow(hwnd);
            return 0;
        }
    }
    if (msg == WM_CLOSE)
    {
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ---------------- 创建 GUID ---------------- */

struct GuidState
{
    HWND edit = nullptr;
    bool copied = false;
};

void MakeGuid(std::wstring &out)
{
    GUID g = {};
    if (FAILED(CoCreateGuid(&g)))
    {
        out = L"00000000-0000-0000-0000-000000000000";
        return;
    }
    wchar_t buf[64];
    StringFromGUID2(g, buf, 64);
    out.assign(buf + 1, wcslen(buf) - 2); // 去掉两侧的花括号，跟 VS 一样
}

LRESULT CALLBACK GuidProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    GuidState *st = reinterpret_cast<GuidState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_CREATE)
    {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = static_cast<GuidState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        SetWindowTextW(hwnd, T(L"创建 GUID", L"Create GUID").c_str());
        st->edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                   WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL,
                                   16, 20, 408, 26, hwnd, reinterpret_cast<HMENU>(401), nullptr, nullptr);
        SendMessageW(st->edit, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE);
        CreateWindowExW(0, L"BUTTON", T(L"重新生成", L"New GUID").c_str(),
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP, 16, 60, 110, 28, hwnd,
                        reinterpret_cast<HMENU>(402), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", T(L"复制", L"Copy").c_str(),
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP, 136, 60, 100, 28, hwnd,
                        reinterpret_cast<HMENU>(403), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", T(L"关闭", L"Close").c_str(),
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 324, 60, 100, 28, hwnd,
                        reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
        return 0;
    }
    if (msg == WM_COMMAND)
    {
        const int id = LOWORD(wParam);
        if (id == 402 && st)
        {
            std::wstring g;
            MakeGuid(g);
            SetWindowTextW(st->edit, g.c_str());
            return 0;
        }
        if (id == 403 && st)
        {
            wchar_t buf[128] = {};
            GetWindowTextW(st->edit, buf, 128);
            if (OpenClipboard(hwnd))
            {
                EmptyClipboard();
                const HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (wcslen(buf) + 1) * sizeof(wchar_t));
                if (h)
                {
                    void *p = GlobalLock(h);
                    if (p)
                    {
                        memcpy(p, buf, (wcslen(buf) + 1) * sizeof(wchar_t));
                        GlobalUnlock(h);
                        SetClipboardData(CF_UNICODETEXT, h);
                    }
                }
                CloseClipboard();
            }
            return 0;
        }
        if (id == IDCANCEL)
        {
            DestroyWindow(hwnd);
            return 0;
        }
    }
    if (msg == WM_CLOSE)
    {
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ---------------- 大纲 ---------------- */

struct OutlineState
{
    HWND list = nullptr;
    HWND editor = nullptr;
    std::vector<std::wstring> names;
    std::vector<int> lines;
};

LRESULT CALLBACK OutlineProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    OutlineState *st = reinterpret_cast<OutlineState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_CREATE)
    {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = static_cast<OutlineState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        SetWindowTextW(hwnd, T(L"大纲显示", L"Document Outline").c_str());
        st->list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY,
                                   14, 14, 340, 360, hwnd, reinterpret_cast<HMENU>(501), nullptr, nullptr);
        SendMessageW(st->list, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE);
        std::vector<std::wstring> names;
        std::vector<int> lines;
        if (st->editor)
            CE_CollectOutline(st->editor, names, lines);
        for (size_t i = 0; i < names.size() && i < lines.size(); ++i)
        {
            wchar_t buf[400];
            swprintf_s(buf, L"%5d  %s", lines[i] + 1, names[i].c_str());
            SendMessageW(st->list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(buf));
            st->names.push_back(names[i]);
            st->lines.push_back(lines[i]);
        }
        if (names.empty())
            SendMessageW(st->list, LB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(T(L"（这个文件里没找到类/函数）", L"(no classes or functions found)").c_str()));
        SendMessageW(st->list, LB_SETCURSEL, 0, 0);
        CreateWindowExW(0, L"BUTTON", T(L"转到", L"Go to").c_str(),
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                        238, 384, 116, 28, hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
        return 0;
    }
    if (msg == WM_COMMAND)
    {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);
        if (id == 501 && code == LBN_DBLCLK)
            SendMessageW(hwnd, WM_COMMAND, IDOK, 0);
        if (id == IDOK && st && st->editor)
        {
            const int sel = static_cast<int>(SendMessageW(st->list, LB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < static_cast<int>(st->lines.size()))
            {
                const int line = st->lines[sel];
                const int start = CE_LineIndex(st->editor, line);
                CE_SetSelection(st->editor, static_cast<DWORD>(start), static_cast<DWORD>(start));
                CE_ScrollCaret(st->editor);
                DestroyWindow(hwnd);
            }
            return 0;
        }
        if (id == IDCANCEL)
        {
            DestroyWindow(hwnd);
            return 0;
        }
    }
    if (msg == WM_CLOSE)
    {
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ---------------- 配置管理器 ---------------- */

struct ConfigState
{
    HWND cfg = nullptr;
    HWND plat = nullptr;
};

LRESULT CALLBACK ConfigProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    ConfigState *st = reinterpret_cast<ConfigState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_CREATE)
    {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = static_cast<ConfigState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        SetWindowTextW(hwnd, T(L"配置管理器", L"Configuration Manager").c_str());

        st->cfg = CreateWindowExW(0, L"COMBOBOX", nullptr,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                  18, 24, 160, 200, hwnd, reinterpret_cast<HMENU>(601), nullptr, nullptr);
        SendMessageW(st->cfg, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Debug"));
        SendMessageW(st->cfg, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Release"));
        st->plat = CreateWindowExW(0, L"COMBOBOX", nullptr,
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                   194, 24, 140, 200, hwnd, reinterpret_cast<HMENU>(602), nullptr, nullptr);
        SendMessageW(st->plat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"x64"));
        SendMessageW(st->plat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"x86"));

        const std::wstring cur = BuildPropsGetConfig();
        const std::wstring curPlat = BuildPropsGetPlatform();
        SendMessageW(st->cfg, CB_SELECTSTRING, static_cast<WPARAM>(-1),
                     reinterpret_cast<LPARAM>(cur.empty() ? L"Debug" : cur.c_str()));
        SendMessageW(st->plat, CB_SELECTSTRING, static_cast<WPARAM>(-1),
                     reinterpret_cast<LPARAM>(curPlat.empty() ? L"x64" : curPlat.c_str()));

        CreateWindowExW(0, L"BUTTON", T(L"确定", L"OK").c_str(),
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                        234, 76, 90, 28, hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
        CreateWindowExW(0, L"STATIC", T(L"配置 / 平台", L"Configuration / Platform").c_str(),
                        WS_CHILD | WS_VISIBLE, 18, 4, 240, 18, hwnd, nullptr, nullptr, nullptr);
        return 0;
    }
    if (msg == WM_COMMAND)
    {
        const int id = LOWORD(wParam);
        if ((id == IDOK || id == 603) && st)
        {
            wchar_t cfg[64] = {}, plat[64] = {};
            GetWindowTextW(st->cfg, cfg, 64);
            GetWindowTextW(st->plat, plat, 64);
            BuildPropsSetSelection(cfg, plat);
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDCANCEL)
        {
            DestroyWindow(hwnd);
            return 0;
        }
    }
    if (msg == WM_CLOSE)
    {
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ---------------- 通用：模态循环 ---------------- */

void RunModal(HWND hwnd, HWND owner)
{
    EnableWindow(owner, FALSE);
    MSG msg;
    while (IsWindow(hwnd) && GetMessageW(&msg, nullptr, 0, 0))
    {
        if (!IsDialogMessageW(hwnd, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
}

bool RegisterOnce(const wchar_t *cls, WNDPROC proc, const wchar_t *key, bool *flag)
{
    if (*flag)
        return true;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = cls;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    *flag = true;
    (void)key;
    return true;
}

/* ---------------- 设置导入导出 / 模板 ---------------- */

bool CopyTree(const std::wstring &from, const std::wstring &to)
{
    CreateDirectoryW(to.c_str(), nullptr);
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        const std::wstring src = from + L"\\" + fd.cFileName;
        const std::wstring dst = to + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (_wcsicmp(fd.cFileName, L"build") == 0 || _wcsicmp(fd.cFileName, L".git") == 0 ||
                _wcsicmp(fd.cFileName, L"build_v") == 0 || _wcsicmp(fd.cFileName, L"dist") == 0)
                continue;
            CopyTree(src, dst);
        }
        else
        {
            CopyFileW(src.c_str(), dst.c_str(), FALSE);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return true;
}

void RunAndWaitHidden(const std::wstring &exe, const std::wstring &args, DWORD *err = nullptr)
{
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(nullptr, const_cast<LPWSTR>(cmd.c_str()), nullptr, nullptr, FALSE,
                       CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
    {
        WaitForSingleObject(pi.hProcess, 60000);
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        if (err)
            *err = code;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    else if (err)
        *err = GetLastError();
}

std::wstring FindInProgramFiles(const wchar_t *rel)
{
    std::vector<std::wstring> roots;
    wchar_t pf[MAX_PATH] = {}, pf86[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH))
        roots.push_back(pf);
    if (GetEnvironmentVariableW(L"ProgramFiles(x86)", pf86, MAX_PATH))
        roots.push_back(pf86);
    for (const std::wstring &r : roots)
    {
        const std::wstring full = r + L"\\" + rel;
        if (GetFileAttributesW(full.c_str()) != INVALID_FILE_ATTRIBUTES)
            return full;
    }
    return std::wstring();
}

} // namespace

/* ================================================================== */

void AdvancedSnippets(HWND owner, HWND editor)
{
    static bool reg = false;
    if (!RegisterOnce(kSnippetClass, SnippetProc, L"", &reg))
        return;
    SnippetState st;
    st.editor = editor;
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, kSnippetClass, L"", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                CW_USEDEFAULT, CW_USEDEFAULT, 556, 352, owner, nullptr,
                                GetModuleHandleW(nullptr), &st);
    if (hwnd)
        RunModal(hwnd, owner);
}

void AdvancedOptions(HWND owner, HWND editor)
{
    static bool reg = false;
    if (!RegisterOnce(L"QingxiAdvOptions", OptionsProc, L"", &reg))
        return;
    OptionsState st;
    st.editor = editor;
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"QingxiAdvOptions", L"", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                CW_USEDEFAULT, CW_USEDEFAULT, 420, 260, owner, nullptr,
                                GetModuleHandleW(nullptr), &st);
    if (hwnd)
        RunModal(hwnd, owner);
    if (editor)
        InvalidateRect(editor, nullptr, TRUE);
}

void AdvancedCreateGuid(HWND owner)
{
    static bool reg = false;
    if (!RegisterOnce(L"QingxiAdvGuid", GuidProc, L"", &reg))
        return;
    GuidState st;
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"QingxiAdvGuid", L"", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                CW_USEDEFAULT, CW_USEDEFAULT, 456, 136, owner, nullptr,
                                GetModuleHandleW(nullptr), &st);
    if (!hwnd)
        return;
    std::wstring g;
    MakeGuid(g);
    SetWindowTextW(st.edit, g.c_str());
    RunModal(hwnd, owner);
}

void AdvancedOutline(HWND owner, HWND editor)
{
    static bool reg = false;
    if (!RegisterOnce(L"QingxiAdvOutline", OutlineProc, L"", &reg))
        return;
    OutlineState st;
    st.editor = editor;
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"QingxiAdvOutline", L"", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                CW_USEDEFAULT, CW_USEDEFAULT, 380, 462, owner, nullptr,
                                GetModuleHandleW(nullptr), &st);
    if (hwnd)
        RunModal(hwnd, owner);
}

void AdvancedExternalTools(HWND owner)
{
    std::wstring cmd;
    StorageGetString(L"Software\\LegacyNotepad", L"ExternalToolCmd", &cmd);
    if (!AskText(owner, T(L"外部工具", L"External Tools"),
                 T(L"输入要执行的命令行（在当前工程目录里运行）：", L"Command line to run in the project folder:"),
                 cmd))
        return;
    if (cmd.empty())
        return;
    StorageSetString(L"Software\\LegacyNotepad", L"ExternalToolCmd", cmd);
    const std::wstring root = ProjectRootPath();
    if (root.empty())
        ConsoleRunLine(cmd);
    else
        ConsoleRunLineIn(cmd, root);
}

void AdvancedNuGet(HWND owner)
{
    const std::wstring root = ProjectRootPath();
    if (root.empty())
    {
        MessageBoxW(owner, T(L"先打开一个工程，再管理包。", L"Open a project first.").c_str(),
                    T(L"NuGet 包管理器", L"NuGet Package Manager").c_str(), MB_ICONINFORMATION);
        return;
    }
    std::wstring pkg;
    if (!AskText(owner, T(L"NuGet 包管理器", L"NuGet Package Manager"),
                 T(L"要安装的包名（在工程目录里执行 nuget install）：",
                   L"Package to install (runs nuget install in the project folder):"),
                 pkg))
        return;
    if (pkg.empty())
        return;
    const std::wstring nuget = FindInProgramFiles(L"NuGet\\nuget.exe");
    if (nuget.empty())
    {
        MessageBoxW(owner,
                    T(L"本机没找到 nuget.exe。可以在「编译环境」里配置工具链，或手动执行：\n\n"
                       L"    vcpkg install <包名>\n    nuget install <包名>",
                       L"nuget.exe not found. Use vcpkg / install NuGet, or run it by hand.")
                        .c_str(),
                    T(L"NuGet 包管理器", L"NuGet Package Manager").c_str(), MB_ICONINFORMATION);
        return;
    }
    ConsoleRunLineIn(L"\"" + nuget + L"\" install " + pkg + L" -OutputDirectory packages", root);
}

void AdvancedBatchBuild(HWND owner)
{
    if (ProjectRootPath().empty())
    {
        MessageBoxW(owner, T(L"先打开一个工程。", L"Open a project first.").c_str(),
                    T(L"批生成", L"Batch Build").c_str(), MB_ICONINFORMATION);
        return;
    }
    if (MessageBoxW(owner,
                    T(L"依次生成 Debug/Release × x64/x86 四个组合？", L"Build Debug/Release × x64/x86 now?").c_str(),
                    T(L"批生成", L"Batch Build").c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    const wchar_t *cfgs[] = {L"Debug", L"Release"};
    const wchar_t *plats[] = {L"x64", L"x86"};
    for (const wchar_t *c : cfgs)
        for (const wchar_t *plat : plats)
        {
            BuildPropsSetSelection(c, plat);
            BuildPropsBuildArtifacts(owner);
        }
}

void AdvancedConfigManager(HWND owner)
{
    static bool reg = false;
    if (!RegisterOnce(L"QingxiAdvConfig", ConfigProc, L"", &reg))
        return;
    ConfigState st;
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"QingxiAdvConfig", L"", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                CW_USEDEFAULT, CW_USEDEFAULT, 348, 148, owner, nullptr,
                                GetModuleHandleW(nullptr), &st);
    if (hwnd)
        RunModal(hwnd, owner);
}

void AdvancedCodeCleanup(HWND editor)
{
    if (!editor)
        return;
    CE_FormatDocument(editor, false);
    CE_TrimTrailing(editor);
}

void AdvancedExportTemplate(HWND owner)
{
    const std::wstring root = ProjectRootPath();
    if (root.empty())
    {
        MessageBoxW(owner, T(L"先打开一个工程。", L"Open a project first.").c_str(),
                    T(L"导出模板", L"Export Template").c_str(), MB_ICONINFORMATION);
        return;
    }
    std::wstring name;
    if (!AskText(owner, T(L"导出模板", L"Export Template"),
                 T(L"模板名字（存到程序数据目录的 templates 下）：", L"Template name (goes to templates folder):"), name))
        return;
    if (name.empty())
        return;
    const std::wstring dst = StorageDataRoot() + L"templates\\" + name;
    if (CopyTree(root, dst))
        MessageBoxW(owner, (T(L"已导出到：\n", L"Exported to:\n") + dst).c_str(),
                    T(L"导出模板", L"Export Template").c_str(), MB_ICONINFORMATION);
    else
        MessageBoxW(owner, T(L"导出失败，检查目标目录权限。", L"Export failed.").c_str(),
                    T(L"导出模板", L"Export Template").c_str(), MB_ICONWARNING);
}

void AdvancedRetarget(HWND owner)
{
    const std::wstring root = ProjectRootPath();
    if (root.empty())
    {
        MessageBoxW(owner, T(L"先打开一个工程。", L"Open a project first.").c_str(),
                    T(L"重定目标", L"Retarget").c_str(), MB_ICONINFORMATION);
        return;
    }
    // .vcxproj 里把旧的 PlatformToolset（v140/v141/v142）统一提到 v143。
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((root + L"\\*.vcxproj").c_str(), &fd);
    int fixed = 0;
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            const std::wstring path = root + L"\\" + fd.cFileName;
            HANDLE f = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                   OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (f == INVALID_HANDLE_VALUE)
                continue;
            DWORD size = GetFileSize(f, nullptr);
            std::string data(size, '\0');
            DWORD read = 0;
            ReadFile(f, data.data(), size, &read, nullptr);
            CloseHandle(f);
            bool changed = false;
            for (const char *old : {"v140", "v141", "v142"})
            {
                const std::string from = std::string("<PlatformToolset>") + old + "</PlatformToolset>";
                const std::string to = "<PlatformToolset>v143</PlatformToolset>";
                size_t p = 0;
                while ((p = data.find(from, p)) != std::string::npos)
                {
                    data.replace(p, from.size(), to);
                    changed = true;
                    p += to.size();
                }
            }
            if (changed)
            {
                f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
                if (f != INVALID_HANDLE_VALUE)
                {
                    WriteFile(f, data.data(), static_cast<DWORD>(data.size()), &read, nullptr);
                    CloseHandle(f);
                    ++fixed;
                }
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    MessageBoxW(owner,
                (fixed ? T(L"已把 ", L"Retargeted ") + std::to_wstring(fixed) +
                             T(L" 个工程文件改成 v143 工具集。", L" project file(s) to v143.")
                       : T(L"没有需要改的 .vcxproj（或已经是 v143）。", L"Nothing to retarget."))
                    .c_str(),
                T(L"重定目标", L"Retarget").c_str(), MB_ICONINFORMATION);
}

void AdvancedShowProps(HWND owner)
{
    BuildPropsDetect(owner);
}

void AdvancedExportSettings(HWND owner)
{
    std::wstring path = StorageDataRoot() + L"\\settings_export.ini";
    if (!AskText(owner, T(L"导出设置", L"Export Settings"),
                 T(L"导出到文件（完整路径）：", L"Export to file (full path):"),
                 path))
        return;
    if (path.empty())
        return;
    if (!CopyFileW(StorageIniPath().c_str(), path.c_str(), FALSE))
    {
        MessageBoxW(owner, T(L"导出失败（无法写入目标文件）。", L"Export failed.").c_str(),
                    T(L"导入和导出设置", L"Import and Export Settings").c_str(), MB_ICONWARNING);
        return;
    }
    MessageBoxW(owner,
                (T(L"设置已导出到：\n", L"Settings exported to:\n") + path).c_str(),
                T(L"导入和导出设置", L"Import and Export Settings").c_str(), MB_ICONINFORMATION);
}

void AdvancedImportSettings(HWND owner)
{
    std::wstring path = StorageDataRoot() + L"\\settings_export.ini";
    if (!AskText(owner, T(L"导入设置", L"Import Settings"),
                 T(L"要导入的设置文件：", L"Settings file to import:"),
                 path))
        return;
    if (path.empty())
        return;
    if (MessageBoxW(owner, T(L"导入会覆盖当前设置，继续？", L"Importing overwrites current settings. Continue?").c_str(),
                    T(L"导入设置", L"Import Settings").c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    if (!CopyFileW(path.c_str(), StorageIniPath().c_str(), FALSE))
    {
        MessageBoxW(owner, T(L"导入失败（文件读不到或无法覆盖 settings.ini）。", L"Import failed.").c_str(),
                    T(L"导入设置", L"Import Settings").c_str(), MB_ICONWARNING);
        return;
    }
    MessageBoxW(owner, T(L"设置已导入，重启后全部生效。", L"Settings imported.").c_str(),
                T(L"导入设置", L"Import Settings").c_str(), MB_ICONINFORMATION);
}

void AdvancedRunSpy(HWND owner)
{
    std::wstring exe = FindInProgramFiles(L"Microsoft Visual Studio\\2026\\Community\\Common7\\Tools\\spyxx.exe");
    if (exe.empty())
        exe = FindInProgramFiles(L"Microsoft Visual Studio\\2022\\Community\\Common7\\Tools\\spyxx.exe");
    if (exe.empty())
    {
        MessageBoxW(owner,
                    T(L"没找到 Spy++（spyxx.exe）。它随 Visual Studio 一起安装，勾选「C++ 桌面开发」后可在 "
                       L"Common7\\Tools 下找到。",
                       L"Spy++ (spyxx.exe) was not found. It ships with Visual Studio.")
                        .c_str(),
                    T(L"Spy++", L"Spy++").c_str(), MB_ICONINFORMATION);
        return;
    }
    ShellExecuteW(owner, L"open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void AdvancedRunIldasm(HWND owner)
{
    std::wstring exe = FindInProgramFiles(L"Microsoft SDKs\\Windows\\NETFX SDK\\*");
    (void)exe;
    std::wstring found = FindInProgramFiles(L"Microsoft Visual Studio\\2026\\Community\\SDK\\Microsoft.NET\\ildasm.exe");
    if (found.empty())
        found = FindInProgramFiles(L"Microsoft Visual Studio\\2022\\Community\\SDK\\Microsoft.NET\\ildasm.exe");
    if (found.empty())
    {
        MessageBoxW(owner,
                    T(L"没找到 ildasm.exe。它属于 .NET SDK，可在 Visual Studio 安装器里加装 .NET 桌面开发。",
                       L"ildasm.exe was not found (part of the .NET SDK).")
                        .c_str(),
                    T(L"ILDasm", L"ILDasm").c_str(), MB_ICONINFORMATION);
        return;
    }
    ShellExecuteW(owner, L"open", found.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void AdvancedInfo(HWND owner, int kind)
{
    static const wchar_t *zh[] = {
        L"获取工具和功能：会在浏览器打开 Visual Studio 安装器页面；本编辑器自身的工具链请用「编译环境」管理。",
        L"管理预览功能：本版本没有预览通道开关，所有新功能默认开放。",
        L"连接到数据库 / SQL Server / Data Lake：这些是 VS 的数据库工具，本编辑器专注文本与 C++ 工程，"
        L"请在外部用 SSMS / Azure Data Studio 连接。",
        L"连接管理器 / 连接到服务器：同上，本编辑器不做远程连接。",
        L"选择工具箱项：本编辑器没有可视化设计器，因此没有工具箱。",
        L"添加模块：模块 = 工程里的额外目标；请在工程属性里改「目标」或直接编辑 CMakeLists / .sln。",
        L"刷新 / 清除浏览数据库：浏览数据库是 VS 的符号索引；本编辑器改用「大纲显示」和工程树定位符号。",
        L"连接服务：本编辑器不连接 Azure 服务。",
        L"为解决方案生成完整程序数据库 / Build Insights：属于 VS 的编译分析，本编辑器用「编译」后的输出面板查看结果。",
        L"对文件/项目运行代码分析：本编辑器用「生成」里的编译检查（红线 + 提示）代替。",
    };
    static const wchar_t *en[] = {
        L"Get tools and features opens the Visual Studio installer page; manage this editor's own toolchains in Compiler Manager.",
        L"Manage preview features: this build has no preview channel; everything is on.",
        L"Database / SQL Server / Data Lake connections belong to Visual Studio's database tooling; use SSMS or Azure Data Studio.",
        L"Connection Manager / Connect to Server: not part of this text editor.",
        L"Choose toolbox items: there is no visual designer here, so no toolbox.",
        L"Add module: add another target in the project properties or edit CMakeLists / .sln directly.",
        L"Browse database refresh/clear: this editor uses the Outline window and the project tree instead.",
        L"Connect to service: this editor does not connect to Azure services.",
        L"Full program database / Build Insights: use the compile output panel here.",
        L"Code analysis: compile-time checks (red squiggles and hints) stand in for it.",
    };
    const int n = static_cast<int>(_countof(zh));
    if (kind < 0 || kind >= n)
        kind = 0;
    MessageBoxW(owner, Zh() ? zh[kind] : en[kind], T(L"说明", L"Information").c_str(), MB_ICONINFORMATION);
}

