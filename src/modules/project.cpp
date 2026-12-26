#include "project.h"
#include "libwindow.h"
#include "core/globals.h"
#include "core/storage.h"
#include "lang/lang.h"
#include "file.h"
#include "codeeditor.h"
#include "textfit.h"
#include "theme.h"
#include "resource.h"
#include "buildprops.h"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <commdlg.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <uxtheme.h>
#pragma comment(lib, "uxtheme.lib")
#include <cwctype>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>
#include <map>
#include <algorithm>

#ifndef TVM_SETBKCOLOR
#define TVM_SETBKCOLOR (TV_FIRST + 29)
#define TVM_SETTEXTCOLOR (TV_FIRST + 30)
#endif

namespace
{

/* ------------------------------------------------------------------ */
/*  文案（跟随界面语言：中文环境用中文，其余用英文）                    */
/* ------------------------------------------------------------------ */

enum StrKey
{
    K_MenuTitle,
    K_Open,
    K_Close,
    K_NewFile,
    K_NewFolder,
    K_Rename,
    K_Delete,
    K_Refresh,
    K_Reveal,
    K_Empty,
    K_NoFolder,
    K_SearchTitle,
    K_SearchLabel,
    K_ReplaceLabel,
    K_SearchBtn,
    K_ReplaceBtn,
    K_MatchCase,
    K_ColFile,
    K_ColLine,
    K_ColText,
    K_ConfirmDelete,
    K_NoResult,
    K_Replaced,
    K_NewFileName,
    K_NewFolderName,
    K_RenameTo,
    K_Err,
    K_NeedOpen
};

bool ChineseUi()
{
    const LangID id = GetCurrentLanguage();
    return id == LangID::ZH_CN || id == LangID::ZH_TW;
}

const wchar_t *T(StrKey k)
{
    static const wchar_t *zh[] = {
        L"工程", L"打开文件夹…", L"关闭文件夹", L"新建文件", L"新建文件夹", L"重命名",
        L"删除", L"刷新", L"在资源管理器中显示", L"未打开文件夹\n\n用「工程 → 打开文件夹…」或 Ctrl+Shift+O 选择一个目录",
        L"未打开文件夹", L"工程内查找", L"查找内容", L"替换为", L"查找", L"全部替换",
        L"区分大小写", L"文件", L"行", L"内容", L"确定把「%s」移到回收站吗？",
        L"没有找到匹配的内容", L"已替换 %d 处", L"新文件名", L"新建文件夹名", L"重命名为", L"出错", L"请先打开一个文件夹"};

    static const wchar_t *en[] = {
        L"Project", L"Open Folder...", L"Close Folder", L"New File", L"New Folder", L"Rename",
        L"Delete", L"Refresh", L"Reveal in Explorer", L"No folder open\n\nUse Project -> Open Folder... or Ctrl+Shift+O",
        L"No folder open", L"Find in Project", L"Find what", L"Replace with", L"Find", L"Replace All",
        L"Match case", L"File", L"Line", L"Text", L"Move \"%s\" to the Recycle Bin?",
        L"No matches found", L"Replaced %d occurrence(s)", L"New file name", L"New folder name", L"Rename to", L"Error", L"Open a folder first"};

    const size_t idx = static_cast<size_t>(k);
    return ChineseUi() ? zh[idx] : en[idx];
}

/* ------------------------------------------------------------------ */
/*  状态                                                               */
/* ------------------------------------------------------------------ */

const wchar_t *kPanelClass = L"QingxiProjectPanel";
const wchar_t *kSearchClass = L"QingxiProjectSearch";
const wchar_t *kInputClass = L"QingxiProjectInput";

const int kPanelWidth = 320;
int g_panelW = kPanelWidth;
bool g_dragSplit = false;
const int kHeadH = 26;

const int kIdTree = 2001;
const int kIdQuery = 2011;
const int kIdReplace = 2012;
const int kIdCase = 2013;
const int kIdSearch = 2014;
const int kIdReplaceAll = 2015;
const int kIdList = 2016;
const int kIdInfo = 2017;
const int kIdGroup = 2018;
const int kIdInputEdit = 2021;

// 右键菜单命令
enum
{
    CM_NEWFILE = 7001,
    CM_NEWFOLDER,
    CM_RENAME,
    CM_DELETE,
    CM_REFRESH,
    CM_REVEAL,
    CM_NEWCLASS,
    CM_ADDITEM,
    CM_EXCLUDE,
    CM_SHOWALL,
    CM_STARTUP
};

struct Node
{
    std::wstring path;
    bool isDir = false;
    int kind = 0; // 0 目录 / 1 文件 / 2 解决方案根 / 3 项目节点
};

HWND g_panel = nullptr;
HWND g_tree = nullptr;
HIMAGELIST g_icons = nullptr;
std::wstring g_root;
std::vector<Node> g_nodes;
std::vector<char> g_filled;
bool g_visible = false;
bool g_inited = false;

// 「从项目中排除」记在注册表里，按工程根路径分开存；「显示所有文件」是全局开关。
std::vector<std::wstring> g_excluded;
bool g_showAll = false;

std::wstring ExcludeKey()
{
    unsigned int h = 2166136261u;
    for (wchar_t c : g_root)
    {
        h ^= static_cast<unsigned int>(c & 0xFFFF);
        h *= 16777619u;
    }
    wchar_t buf[32];
    swprintf_s(buf, L"Excl_%08X", h);
    return buf;
}

bool PathExcluded(const std::wstring &path)
{
    for (const std::wstring &e : g_excluded)
        if (_wcsicmp(e.c_str(), path.c_str()) == 0)
            return true;
    return false;
}

void LoadExcluded()
{
    g_excluded.clear();
    DWORD showAll = 0;
    StorageGetDword(L"Software\\LegacyNotepad", L"ShowAllFiles", &showAll);
    g_showAll = showAll != 0;
    std::wstring saved;
    if (g_root.empty() || !StorageGetString(L"Software\\LegacyNotepad", ExcludeKey().c_str(), &saved))
        return;
    size_t start = 0;
    while (start <= saved.size())
    {
        const size_t p = saved.find(L'\n', start);
        const std::wstring line = saved.substr(start, (p == std::wstring::npos) ? std::wstring::npos : p - start);
        if (!line.empty())
            g_excluded.push_back(line);
        if (p == std::wstring::npos)
            break;
        start = p + 1;
    }
}

void SaveExcluded()
{
    std::wstring joined;
    for (const std::wstring &e : g_excluded)
    {
        if (!joined.empty())
            joined += L"\n";
        joined += e;
    }
    StorageSetString(L"Software\\LegacyNotepad", ExcludeKey().c_str(), joined);
}

bool PathHidden(const std::wstring &path)
{
    if (g_showAll)
        return false;
    const DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES) && (attr & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM));
}

/* ------------------------------------------------------------------ */
/*  小工具                                                             */
/* ------------------------------------------------------------------ */

std::wstring LeafName(const std::wstring &path)
{
    const size_t p = path.find_last_of(L"\\/");
    return (p == std::wstring::npos) ? path : path.substr(p + 1);
}

std::wstring JoinPath(const std::wstring &dir, const std::wstring &name)
{
    if (dir.empty())
        return name;
    return dir + L"\\" + name;
}

bool PathExists(const std::wstring &path, bool *isDir = nullptr)
{
    const DWORD a = GetFileAttributesW(path.c_str());
    if (a == INVALID_FILE_ATTRIBUTES)
        return false;
    if (isDir)
        *isDir = (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
    return true;
}

/* ------------------------------------------------------------------ */
/*  输入框（新建 / 重命名共用一个模态小窗）                             */
/* ------------------------------------------------------------------ */

struct InputBoxState
{
    std::wstring title;
    std::wstring prompt;
    std::wstring text;
    bool ok = false;
};

InputBoxState *g_input = nullptr;
HWND g_inputDlg = nullptr;
HWND g_inputEdit = nullptr;

LRESULT CALLBACK InputProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        g_inputEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                      WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 12, 34, 260, 26, hwnd,
                                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdInputEdit)), nullptr, nullptr);
        SendMessageW(g_inputEdit, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE);
        SendMessageW(g_inputEdit, EM_SETLIMITTEXT, 250, 0);
        if (g_input)
            SetWindowTextW(g_inputEdit, g_input->text.c_str());
        return 0;
    }
    case WM_COMMAND:
    {
        const int id = LOWORD(wParam);
        if (id == IDOK)
        {
            wchar_t buf[260] = {};
            GetWindowTextW(g_inputEdit, buf, 259);
            if (g_input)
            {
                g_input->text = buf;
                g_input->ok = true;
            }
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDCANCEL)
        {
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool AskName(HWND owner, const std::wstring &title, const std::wstring &prompt,
             const std::wstring &initial, std::wstring &out)
{
    InputBoxState st;
    st.title = title;
    st.prompt = prompt;
    st.text = initial;
    g_input = &st;

    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = InputProc;
    wc.hInstance = inst;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kInputClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    HFONT f = UiFont();
    const int labelW = FitLabelWidth(f, prompt, 16);
    int w = labelW;
    if (w < 300)
        w = 300;
    const int btnH = 26;

    EnableWindow(owner, FALSE);
    HWND dlg = CreateWindowExW(0, kInputClass, title.c_str(),
                               WS_POPUP | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT, w, 120,
                               owner, nullptr, inst, nullptr);
    if (!dlg)
    {
        EnableWindow(owner, TRUE);
        g_input = nullptr;
        return false;
    }

    HWND hLabel = CreateWindowExW(0, L"STATIC", prompt.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                                  12, 10, w - 24, 20, dlg, nullptr, nullptr, nullptr);
    SendMessageW(hLabel, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);

    // 按钮在 WM_CREATE 之后才拿到尺寸，这里用 AdjustWindowRectEx 反推客户区
    RECT rc = {0, 0, w, 34 + 26 + 12 + btnH + 12};
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_STYLE));
    const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_EXSTYLE));
    AdjustWindowRectEx(&rc, style, FALSE, exStyle);
    SetWindowPos(dlg, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER);
    RECT rOwner = {};
    GetWindowRect(owner, &rOwner);
    const int x = rOwner.left + ((rOwner.right - rOwner.left) - (rc.right - rc.left)) / 2;
    const int y = rOwner.top + ((rOwner.bottom - rOwner.top) - (rc.bottom - rc.top)) / 2;
    SetWindowPos(dlg, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);

    HWND hOkBtn = CreateWindowExW(0, L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                  rc.right - rc.left - 24 - 80 - 8 - 80, 34 + 26 + 12, 80, btnH, dlg,
                                  reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
    HWND hCancelBtn = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                      rc.right - rc.left - 24 - 80, 34 + 26 + 12, 80, btnH, dlg,
                                      reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
    SendMessageW(hOkBtn, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
    SendMessageW(hCancelBtn, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);

    ShowWindow(dlg, SW_SHOW);
    SetFocus(g_inputEdit);

    MSG msg;
    while (IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        if (!IsDialogMessageW(dlg, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);

    out = st.text;
    const bool ok = st.ok && !st.text.empty();
    g_input = nullptr;
    return ok;
}

/* ------------------------------------------------------------------ */
/*  文件树                                                             */
/* ------------------------------------------------------------------ */

void EnsureIcons()
{
    if (g_icons)
        return;
    const int cx = GetSystemMetrics(SM_CXSMICON);
    HIMAGELIST il = ImageList_Create(cx, cx, ILC_COLOR32 | ILC_MASK, 4, 4);
    if (!il)
        return;

    SHFILEINFOW sfi = {};
    // 用一个确定存在的目录取文件夹图标，再用一个文本文件取通用文件图标
    wchar_t sys[MAX_PATH] = {};
    if (!GetWindowsDirectoryW(sys, MAX_PATH))
        wcscpy_s(sys, L"C:\\Windows");
    if (SHGetFileInfoW(sys, FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof(sfi), SHGFI_SMALLICON | SHGFI_ICON | SHGFI_USEFILEATTRIBUTES) &&
        sfi.hIcon)
    {
        ImageList_AddIcon(il, sfi.hIcon);
        DestroyIcon(sfi.hIcon);
    }
    SHFILEINFOW sfi2 = {};
    if (SHGetFileInfoW(L"qi.txt", FILE_ATTRIBUTE_NORMAL, &sfi2, sizeof(sfi2), SHGFI_SMALLICON | SHGFI_ICON | SHGFI_USEFILEATTRIBUTES) &&
        sfi2.hIcon)
    {
        ImageList_AddIcon(il, sfi2.hIcon);
        DestroyIcon(sfi2.hIcon);
    }
    if (ImageList_GetImageCount(il) < 2)
    {
        ImageList_Destroy(il);
        return;
    }
    g_icons = il;
}

void CollectDir(const std::wstring &dir, std::vector<std::wstring> &dirs, std::vector<std::wstring> &files)
{
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW(JoinPath(dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            dirs.push_back(fd.cFileName);
        else
            files.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);

    auto cmp = [](const std::wstring &a, const std::wstring &b)
    { return StrCmpLogicalW(a.c_str(), b.c_str()) < 0; };
    std::sort(dirs.begin(), dirs.end(), cmp);
    std::sort(files.begin(), files.end(), cmp);
}

// 解决方案 / 项目显示名：优先 .sln/.slnx，其次 CMakeLists、.vcxproj。
std::wstring FindRootProjectFile(const std::wstring &pattern)
{
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((g_root + L"\\" + pattern).c_str(), &fd);
    std::wstring found;
    if (h != INVALID_HANDLE_VALUE)
    {
        found = JoinPath(g_root, fd.cFileName);
        FindClose(h);
    }
    return found;
}

std::wstring StemOf(const std::wstring &path)
{
    std::wstring leaf = LeafName(path);
    const size_t dot = leaf.find_last_of(L'.');
    return (dot == std::wstring::npos) ? leaf : leaf.substr(0, dot);
}

std::wstring CmakeProjectName(const std::wstring &path)
{
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return std::wstring();
    std::string data;
    char buf[4096];
    DWORD read = 0;
    while (ReadFile(f, buf, sizeof(buf), &read, nullptr) && read > 0)
        data.append(buf, read);
    CloseHandle(f);

    std::string lowered = data;
    for (char &c : lowered)
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    size_t p = lowered.find("project(");
    if (p == std::string::npos)
        return std::wstring();
    p += 8;
    while (p < data.size() && (data[p] == ' ' || data[p] == '\t' || data[p] == '\r' || data[p] == '\n'))
        ++p;
    size_t e = p;
    while (e < data.size() && (isalnum(static_cast<unsigned char>(data[e])) || data[e] == '_' || data[e] == '-'))
        ++e;
    std::wstring name;
    for (size_t i = p; i < e; ++i)
        name.push_back(static_cast<wchar_t>(static_cast<unsigned char>(data[i])));
    return name;
}

std::wstring ProjectDisplayName(const std::wstring &root)
{
    const std::wstring cmake = FindRootProjectFile(L"CMakeLists.txt");
    if (!cmake.empty())
    {
        const std::wstring n = CmakeProjectName(cmake);
        if (!n.empty())
            return n;
    }
    for (const wchar_t *pat : {L"*.slnx", L"*.sln", L"*.vcxproj"})
    {
        const std::wstring f = FindRootProjectFile(pat);
        if (!f.empty())
            return StemOf(f);
    }
    return LeafName(root);
}

std::wstring SolutionDisplayName(const std::wstring &root)
{
    for (const wchar_t *pat : {L"*.slnx", L"*.sln"})
    {
        const std::wstring f = FindRootProjectFile(pat);
        if (!f.empty())
        {
            const std::wstring ext = (pat[2] == L'l' && pat[3] == L'n' && pat[4] == L'x') ? L".slnx" : L".sln";
            return StemOf(f) + L" (" + ext + L")";
        }
    }
    const std::wstring cmake = FindRootProjectFile(L"CMakeLists.txt");
    if (!cmake.empty())
        return ProjectDisplayName(root) + L" (CMake)";
    const std::wstring vcx = FindRootProjectFile(L"*.vcxproj");
    if (!vcx.empty())
        return StemOf(vcx) + L" (.vcxproj)";
    return LeafName(root);
}

std::map<std::wstring, wchar_t> g_gitMarks;

std::wstring GitRelLower(const std::wstring &full)
{
    std::wstring rel = full;
    if (!g_root.empty() && rel.size() > g_root.size() + 1)
        rel = rel.substr(g_root.size() + 1);
    for (wchar_t &c : rel)
        c = static_cast<wchar_t>(towlower(c));
    for (wchar_t &c : rel)
        if (c == L'/')
            c = L'\\';
    return rel;
}

wchar_t GitMarkOf(const std::wstring &fullPath)
{
    if (g_gitMarks.empty())
        return 0;
    auto it = g_gitMarks.find(GitRelLower(fullPath));
    return it == g_gitMarks.end() ? 0 : it->second;
}

HTREEITEM TreeInsert(HTREEITEM parent, const std::wstring &path, bool isDir,
                     const std::wstring &label = std::wstring(), int kind = 0)
{
    std::wstring text = label;
    if (text.empty())
    {
        text = LeafName(path);
        if (text.empty())
            text = path;
    }
    if (!isDir && kind == 0)
    {
        const wchar_t mk = GitMarkOf(path);
        if (mk != 0)
            text = std::wstring(L"\x25CF ") + text;
    }
    Node n;
    n.path = path;
    n.isDir = isDir;
    n.kind = kind;
    g_nodes.push_back(n);
    const INT_PTR idx = static_cast<INT_PTR>(g_nodes.size() - 1);
    g_filled.push_back(0);
    TVINSERTSTRUCTW ins = {};
    ins.hParent = parent;
    ins.hInsertAfter = TVI_LAST;
    ins.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM | TVIF_CHILDREN;
    ins.item.pszText = const_cast<LPWSTR>(text.c_str());
    ins.item.iImage = (kind == 2 || kind == 3 || isDir) ? 0 : 1;
    ins.item.iSelectedImage = ins.item.iImage;
    // 目录 / 项目节点必须声明「有子项」，否则 TreeView 当成叶子，右键箭头与双击都打不开。
    ins.item.cChildren = (kind == 2 || kind == 3 || isDir) ? 1 : 0;
    ins.item.lParam = idx;
    return TreeView_InsertItem(g_tree, &ins);
}

void FillNode(HTREEITEM item)
{
    if (!item || !g_tree)
        return;
    TVITEMW tv = {};
    tv.mask = TVIF_PARAM;
    tv.hItem = item;
    if (!TreeView_GetItem(g_tree, &tv))
        return;
    const size_t idx = static_cast<size_t>(tv.lParam);
    if (idx >= g_nodes.size())
        return;
    if (g_filled[idx])
        return;
    g_filled[idx] = 1;

    if (g_nodes[idx].kind == 2)
    {
        // 解决方案根：只挂一个「项目」节点，项目节点展开才是真正的文件夹树。
        TreeInsert(item, g_nodes[idx].path, true, ProjectDisplayName(g_root), 3);
        return;
    }
    if (!g_nodes[idx].isDir)
        return;

    std::vector<std::wstring> dirs, files;
    CollectDir(g_nodes[idx].path, dirs, files);
    for (const std::wstring &d : dirs)
    {
        const std::wstring full = JoinPath(g_nodes[idx].path, d);
        if (!PathExcluded(full))
            TreeInsert(item, full, true);
    }
    for (const std::wstring &f : files)
    {
        const std::wstring full = JoinPath(g_nodes[idx].path, f);
        if (!PathExcluded(full) && !PathHidden(full))
            TreeInsert(item, full, false);
    }
    // 空目录收回「有子项」标记，避免一直显示可展开的箭头。
    TVITEMW ch = {};
    ch.mask = TVIF_CHILDREN;
    ch.hItem = item;
    ch.cChildren = TreeView_GetChild(g_tree, item) ? 1 : 0;
    TreeView_SetItem(g_tree, &ch);
}

void ClearChildren(HTREEITEM item)
{
    HTREEITEM child = TreeView_GetChild(g_tree, item);
    while (child)
    {
        TreeView_DeleteItem(g_tree, child);
        child = TreeView_GetChild(g_tree, item);
    }
}

void RefreshGitMarks();

void RebuildTree()
{
    if (!g_tree)
        return;
    RefreshGitMarks();
    TreeView_DeleteAllItems(g_tree);
    g_nodes.clear();
    g_filled.clear();
    if (g_root.empty())
        return;
    HTREEITEM root = TreeInsert(TVI_ROOT, g_root, true, SolutionDisplayName(g_root), 2);
    if (root)
    {
        FillNode(root);
        TreeView_Expand(g_tree, root, TVE_EXPAND);
        // 默认把项目节点也展开一层，直接看到文件。
        HTREEITEM proj = TreeView_GetChild(g_tree, root);
        if (proj)
        {
            FillNode(proj);
            TreeView_Expand(g_tree, proj, TVE_EXPAND);
            TreeView_SelectItem(g_tree, proj);
        }
        else
        {
            TreeView_SelectItem(g_tree, root);
        }
    }
}

Node *NodeOf(HTREEITEM item);

void DoExclude(HWND owner, HTREEITEM item)
{
    Node *n = NodeOf(item);
    if (!n || n->path.empty())
        return;
    if (!PathExcluded(n->path))
        g_excluded.push_back(n->path);
    SaveExcluded();
    RebuildTree();
    (void)owner;
}

void DoShowAll(HWND owner, bool on)
{
    g_showAll = on;
    StorageSetDword(L"Software\\LegacyNotepad", L"ShowAllFiles", on ? 1u : 0u);
    RebuildTree();
    (void)owner;
}

void DoStartup(HWND owner)
{
    StorageSetString(L"Software\\LegacyNotepad", L"StartupProject", g_root);
    MessageBoxW(owner,
                ChineseUi() ? L"已把这个工程设为启动工程，下次启动会自动打开。"
                            : L"This project is now the startup project and will reopen on launch.",
                ChineseUi() ? L"设为启动项目" : L"Set as Startup Project", MB_ICONINFORMATION);
}

Node *NodeOf(HTREEITEM item){
    if (!item || !g_tree)
        return nullptr;
    TVITEMW tv = {};
    tv.mask = TVIF_PARAM;
    tv.hItem = item;
    if (!TreeView_GetItem(g_tree, &tv))
        return nullptr;
    const size_t idx = static_cast<size_t>(tv.lParam);
    if (idx >= g_nodes.size())
        return nullptr;
    return &g_nodes[idx];
}

void RefreshNode(HTREEITEM item)
{
    Node *n = NodeOf(item);
    if (!n || !n->isDir)
        return;
    ClearChildren(item);
    // 让 FillNode 重新枚举：把该节点的 filled 标记清掉
    TVITEMW tv = {};
    tv.mask = TVIF_PARAM;
    tv.hItem = item;
    if (TreeView_GetItem(g_tree, &tv))
    {
        const size_t idx = static_cast<size_t>(tv.lParam);
        if (idx < g_filled.size())
            g_filled[idx] = 0;
        FillNode(item);
    }
}

void OpenNode(HTREEITEM item)
{
    Node *n = NodeOf(item);
    if (!n)
        return;
    if (n->isDir)
    {
        TreeView_Expand(g_tree, item, TVE_EXPAND);
        return;
    }
    LoadFile(n->path);
}

/* ---- 单文件操作 ---- */

void DoNewFile(HWND owner, HTREEITEM parentItem)
{
    Node *n = NodeOf(parentItem);
    std::wstring dir = (n && n->isDir) ? n->path : g_root;
    std::wstring name;
    if (!AskName(owner, T(K_NewFile), T(K_NewFileName), L"untitled.txt", name))
        return;
    const std::wstring path = JoinPath(dir, name);
    if (PathExists(path))
    {
        MessageBoxW(owner, L"已存在同名文件。", T(K_Err), MB_ICONWARNING);
        return;
    }
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
        MessageBoxW(owner, L"无法创建文件。", T(K_Err), MB_ICONERROR);
        return;
    }
    CloseHandle(h);
    RefreshNode(parentItem);
}

void DoNewFolder(HWND owner, HTREEITEM parentItem)
{
    Node *n = NodeOf(parentItem);
    std::wstring dir = (n && n->isDir) ? n->path : g_root;
    std::wstring name;
    if (!AskName(owner, T(K_NewFolder), T(K_NewFolderName), L"newfolder", name))
        return;
    const std::wstring path = JoinPath(dir, name);
    if (!CreateDirectoryW(path.c_str(), nullptr))
    {
        MessageBoxW(owner, L"无法创建文件夹。", T(K_Err), MB_ICONERROR);
        return;
    }
    RefreshNode(parentItem);
}

// 写 UTF-8（带 BOM）文本文件；失败返回 false。
static bool WriteUtf8File(const std::wstring &path, const std::wstring &text)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    DWORD wrote = 0;
    WriteFile(h, bom, 3, &wrote, nullptr);
    std::string utf8;
    if (!text.empty())
    {
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                              static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        if (bytes > 0)
        {
            utf8.resize(static_cast<size_t>(bytes));
            WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                &utf8[0], bytes, nullptr, nullptr);
        }
    }
    if (!utf8.empty())
        WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &wrote, nullptr);
    CloseHandle(h);
    return true;
}

static bool IsIdentName(const std::wstring &s)
{
    if (s.empty() || !(iswalpha(s[0]) || s[0] == L'_'))
        return false;
    for (wchar_t c : s)
        if (!(iswalnum(c) || c == L'_'))
            return false;
    return true;
}

// 找到一个「该放新文件」的目录：有 src/ 就放 src/，否则放工程根。
static std::wstring SourceDir()
{
    if (g_root.empty())
        return g_root;
    const std::wstring src = JoinPath(g_root, L"src");
    DWORD attr = GetFileAttributesW(src.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
        return src;
    return g_root;
}

void AddClassImpl(HWND owner)
{
    if (g_root.empty())
        return;
    std::wstring name;
    if (!AskName(owner, ChineseUi() ? L"添加类" : L"Add Class",
                 ChineseUi() ? L"类名" : L"Class name", L"MyClass", name))
        return;
    if (!IsIdentName(name))
    {
        MessageBoxW(owner, ChineseUi() ? L"类名必须是合法标识符。" : L"Class name is not a valid identifier.",
                    ChineseUi() ? L"出错" : L"Error", MB_ICONWARNING);
        return;
    }
    const std::wstring dir = SourceDir();
    const std::wstring hPath = JoinPath(dir, name + L".h");
    const std::wstring cPath = JoinPath(dir, name + L".cpp");
    if (PathExists(hPath) || PathExists(cPath))
    {
        MessageBoxW(owner, ChineseUi() ? L"同名类文件已存在。" : L"Files with this class name already exist.",
                    ChineseUi() ? L"出错" : L"Error", MB_ICONWARNING);
        return;
    }
    std::wstring header = L"#pragma once\n\nclass " + name + L"\n{\npublic:\n    " + name +
                          L"();\n    ~" + name + L"();\n};\n";
    std::wstring source = L"#include \"" + LeafName(hPath) + L"\"\n\n" + name + L"::" + name +
                          L"()\n{\n}\n\n" + name + L"::~" + name + L"()\n{\n}\n";
    if (!WriteUtf8File(hPath, header) || !WriteUtf8File(cPath, source))
    {
        MessageBoxW(owner, ChineseUi() ? L"无法写入类文件。" : L"Could not write the class files.",
                    ChineseUi() ? L"出错" : L"Error", MB_ICONERROR);
        return;
    }
    RebuildTree();
    LoadFile(hPath);
}

void AddNewItemImpl(HWND owner)
{
    if (g_root.empty())
        return;
    std::wstring name;
    if (!AskName(owner, ChineseUi() ? L"添加新项" : L"Add New Item",
                 ChineseUi() ? L"文件名（含扩展名）" : L"File name (with extension)", L"new.cpp", name))
        return;
    if (name.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos)
    {
        MessageBoxW(owner, ChineseUi() ? L"文件名含有非法字符。" : L"Invalid characters in the file name.",
                    ChineseUi() ? L"出错" : L"Error", MB_ICONWARNING);
        return;
    }
    const std::wstring dir = SourceDir();
    const std::wstring path = JoinPath(dir, name);
    if (PathExists(path))
    {
        MessageBoxW(owner, ChineseUi() ? L"已存在同名文件。" : L"File already exists.",
                    ChineseUi() ? L"出错" : L"Error", MB_ICONWARNING);
        return;
    }
    const std::wstring ext = [&]() {
        const size_t dot = name.rfind(L'.');
        std::wstring e = (dot == std::wstring::npos) ? std::wstring() : name.substr(dot + 1);
        for (wchar_t &c : e)
            c = static_cast<wchar_t>(towlower(c));
        return e;
    }();
    const std::wstring stem = name.substr(0, name.rfind(L'.') == std::wstring::npos ? name.size() : name.rfind(L'.'));
    std::wstring body;
    if (ext == L"cpp" || ext == L"cxx" || ext == L"cc" || ext == L"c")
        body = L"#include <iostream>\n\nint main()\n{\n    std::cout << \"Hello\" << std::endl;\n    return 0;\n}\n";
    else if (ext == L"h" || ext == L"hpp")
        body = L"#pragma once\n";
    else if (ext == L"py")
        body = L"def main():\n    pass\n\n\nif __name__ == \"__main__\":\n    main()\n";
    else if (ext == L"html" || ext == L"htm")
        body = L"<!DOCTYPE html>\n<html>\n<head>\n    <meta charset=\"utf-8\">\n    <title>" + stem +
               L"</title>\n</head>\n<body>\n</body>\n</html>\n";
    else if (ext == L"js")
        body = L"\"use strict\";\n";
    else if (ext == L"md")
        body = L"# " + stem + L"\n";
    if (!WriteUtf8File(path, body))
    {
        MessageBoxW(owner, ChineseUi() ? L"无法创建文件。" : L"Could not create the file.",
                    ChineseUi() ? L"出错" : L"Error", MB_ICONERROR);
        return;
    }
    RebuildTree();
    LoadFile(path);
}

void AddExistingItemImpl(HWND owner)
{
    if (g_root.empty())
        return;
    wchar_t file[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"All files\0*.*\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn))
        return;
    const std::wstring src = file;
    std::wstring lowerRoot = g_root, lowerSrc = src;
    for (wchar_t &c : lowerRoot)
        c = static_cast<wchar_t>(towlower(c));
    for (wchar_t &c : lowerSrc)
        c = static_cast<wchar_t>(towlower(c));
    if (lowerSrc.size() >= lowerRoot.size() &&
        lowerSrc.compare(0, lowerRoot.size(), lowerRoot) == 0)
    {
        LoadFile(src); // 已经在工程里，直接打开
        return;
    }
    const std::wstring dir = SourceDir();
    const std::wstring dst = JoinPath(dir, LeafName(src));
    if (PathExists(dst) &&
        MessageBoxW(owner, ChineseUi() ? L"工程里已有同名文件，覆盖吗？" : L"A file with the same name exists. Overwrite?",
                    ChineseUi() ? L"添加现有项" : L"Add Existing Item",
                    MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    if (!CopyFileW(src.c_str(), dst.c_str(), FALSE))
    {
        MessageBoxW(owner, ChineseUi() ? L"复制文件失败。" : L"Could not copy the file.",
                    ChineseUi() ? L"出错" : L"Error", MB_ICONERROR);
        return;
    }
    RebuildTree();
    LoadFile(dst);
}

void DoRename(HWND owner, HTREEITEM item){
    Node *n = NodeOf(item);
    if (!n)
        return;
    std::wstring name = LeafName(n->path);
    if (!AskName(owner, T(K_Rename), T(K_RenameTo), name, name))
        return;
    const std::wstring parent = n->path.substr(0, n->path.size() - LeafName(n->path).size());
    const std::wstring target = JoinPath(parent, name);
    if (target == n->path)
        return;
    if (PathExists(target))
    {
        MessageBoxW(owner, L"已存在同名项。", T(K_Err), MB_ICONWARNING);
        return;
    }
    if (!MoveFileW(n->path.c_str(), target.c_str()))
    {
        MessageBoxW(owner, L"重命名失败。", T(K_Err), MB_ICONERROR);
        return;
    }
    HTREEITEM parentItem = TreeView_GetParent(g_tree, item);
    if (parentItem)
        RefreshNode(parentItem);
}

void DoDelete(HWND owner, HTREEITEM item)
{
    Node *n = NodeOf(item);
    if (!n)
        return;
    wchar_t q[512] = {};
    const std::wstring leaf = LeafName(n->path);
    _snwprintf_s(q, _countof(q), _TRUNCATE, T(K_ConfirmDelete), leaf.c_str());
    if (MessageBoxW(owner, q, T(K_Delete), MB_YESNO | MB_ICONWARNING) != IDYES)
        return;

    const std::wstring full = n->path;
    // 双 null 结尾的路径列表，走回收站（可撤销）
    std::wstring from = full;
    from.push_back(L'\0');
    from.push_back(L'\0');
    SHFILEOPSTRUCTW op = {};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    SHFileOperationW(&op);

    HTREEITEM parentItem = TreeView_GetParent(g_tree, item);
    if (parentItem)
        RefreshNode(parentItem);
    else
        RebuildTree();
}

void DoReveal(HWND owner, HTREEITEM item)
{
    Node *n = NodeOf(item);
    if (!n)
        return;
    std::wstring arg = L"/select,\"" + n->path + L"\"";
    if (n->isDir)
        arg = L"\"" + n->path + L"\"";
    ShellExecuteW(owner, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
}

/* ------------------------------------------------------------------ */
/*  面板窗口                                                           */
/* ------------------------------------------------------------------ */

void ApplyTreeColors()
{
    if (!g_tree)
        return;
    if (IsDarkMode())
    {
        TreeView_SetBkColor(g_tree, RGB(37, 38, 41));
        TreeView_SetTextColor(g_tree, RGB(226, 228, 232));
        SetWindowTheme(g_tree, L"DarkMode_Explorer", nullptr);
    }
    else
    {
        TreeView_SetBkColor(g_tree, RGB(255, 255, 255));
        TreeView_SetTextColor(g_tree, RGB(32, 34, 38));
        SetWindowTheme(g_tree, L"Explorer", nullptr);
    }
    InvalidateRect(g_tree, nullptr, TRUE);
}

/* ------------------------------------------------------------------ */
/*  Git 工具条 + 一键补充工程文件                                       */
/* ------------------------------------------------------------------ */

// 9 个 Git/工具按钮按 4 列排成 3 行，每行 27px，必须留够 3 行：
// 原来只留 58px（两行），第三行的「开发库」按钮压到文件树上。
const int kGitBarH = 3 * 27 + 3;
const int kGitSup = 3301;
const int kGitInit = 3302;
const int kGitStatus = 3303;
const int kGitLog = 3304;
const int kGitCommit = 3305;
const int kGitPush = 3306;
const int kGitPull = 3307;
const int kGitBind = 3308;
const int kGitLib = 3309;

HWND g_gitBtns[9] = {};

std::wstring FindGitExe()
{
    std::wstring p;
    if (StorageGetString(L"Software\\LegacyNotepad", L"GitPath", &p) &&
        GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES)
        return p;
    const wchar_t *cands[] = {
        L"E:\\tools\\MinGit\\cmd\\git.exe",
        L"C:\\Program Files\\Git\\cmd\\git.exe",
        L"C:\\Program Files (x86)\\Git\\cmd\\git.exe",
        L"C:\\Program Files (x86)\\Microsoft Visual Studio\\2019\\BuildTools\\Common7\\IDE\\CommonExtensions\\Microsoft\\TeamFoundation\\Team Explorer\\Git\\cmd\\git.exe",
    };
    for (const wchar_t *c : cands)
        if (GetFileAttributesW(c) != INVALID_FILE_ATTRIBUTES)
            return c;
    wchar_t buf[MAX_PATH] = {};
    if (SearchPathW(nullptr, L"git.exe", nullptr, MAX_PATH, buf, nullptr) > 0)
        return buf;
    return std::wstring();
}

bool CaptureCmd(const std::wstring &cmdLine, std::wstring &out)
{
    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0))
        return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wr;
    si.hStdError = wr;
    PROCESS_INFORMATION pi = {};
    std::wstring line = cmdLine;
    std::vector<wchar_t> buf(line.begin(), line.end());
    buf.push_back(0);
    const BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wr);
    if (!ok)
    {
        CloseHandle(rd);
        return false;
    }
    out.clear();
    char tmp[4096];
    DWORD got = 0;
    while (ReadFile(rd, tmp, sizeof(tmp), &got, nullptr) && got > 0)
    {
        int n = MultiByteToWideChar(CP_UTF8, 0, tmp, static_cast<int>(got), nullptr, 0);
        if (n <= 0)
            n = MultiByteToWideChar(CP_ACP, 0, tmp, static_cast<int>(got), nullptr, 0);
        if (n > 0)
        {
            std::wstring w(static_cast<size_t>(n), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, tmp, static_cast<int>(got), w.data(), n);
            out += w;
        }
    }
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code == 0;
}

std::wstring GitRun(const std::wstring &root, const std::wstring &args, bool *okOut = nullptr)
{
    const std::wstring git = FindGitExe();
    if (git.empty())
    {
        if (okOut)
            *okOut = false;
        return L"没找到 git.exe：请安装 Git，或在 data\\settings.ini 的 [LegacyNotepad] 段加一行 GitPath=<git.exe 路径>。";
    }
    std::wstring cmd = L"\"" + git + L"\" -C \"" + root + L"\" " + args;
    std::wstring out;
    const bool ok = CaptureCmd(cmd, out);
    if (okOut)
        *okOut = ok;
    if (out.empty())
        out = ok ? L"(完成，无输出)" : L"(命令失败，无输出)";
    return out;
}

bool IsGitRepo(const std::wstring &root)
{
    return GetFileAttributesW((root + L"\\.git").c_str()) != INVALID_FILE_ATTRIBUTES;
}

// git status --porcelain → 相对路径（小写、反斜杠）→ 首字符状态。
void RefreshGitMarks()
{
    g_gitMarks.clear();
    if (g_root.empty() || !IsGitRepo(g_root))
        return;
    bool ok = false;
    std::wstring out = GitRun(g_root, L"status --porcelain -uall", &ok);
    if (!ok || out.empty())
        return;
    size_t pos = 0;
    while (pos < out.size())
    {
        size_t eol = out.find(L'\n', pos);
        if (eol == std::wstring::npos)
            eol = out.size();
        std::wstring line = out.substr(pos, eol - pos);
        pos = eol + 1;
        while (!line.empty() && (line.back() == L'\r' || line.back() == L' '))
            line.pop_back();
        if (line.size() < 4)
            continue;
        wchar_t code = line[0];
        if (code == L' ')
            code = line[1];
        std::wstring rel = line.substr(3);
        if (!rel.empty() && rel.front() == L'"' && rel.back() == L'"')
            rel = rel.substr(1, rel.size() - 2);
        for (wchar_t &c : rel)
            if (c == L'/')
                c = L'\\';
        for (wchar_t &c : rel)
            c = static_cast<wchar_t>(towlower(c));
        if (rel.empty())
            continue;
        g_gitMarks[rel] = code;
    }
}

void ShowGitOut(HWND hwnd, const std::wstring &title, const std::wstring &text)
{
    std::wstring t = text;
    if (t.size() > 3000)
        t = t.substr(0, 3000) + L"\r\n…";
    MessageBoxW(hwnd, t.c_str(), title.c_str(), MB_ICONINFORMATION);
}

std::wstring ReadAllTextW(const std::wstring &path)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return std::wstring();
    std::string data;
    char tmp[8192];
    DWORD got = 0;
    while (ReadFile(h, tmp, sizeof(tmp), &got, nullptr) && got > 0)
        data.append(tmp, got);
    CloseHandle(h);
    if (data.empty())
        return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(),
                                static_cast<int>(data.size()), nullptr, 0);
    if (n <= 0)
        n = MultiByteToWideChar(CP_ACP, 0, data.data(), static_cast<int>(data.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(n > 0 && data.size() > 3 ? CP_UTF8 : CP_ACP, 0, data.data(),
                        static_cast<int>(data.size()), w.data(), n);
    return w;
}

bool WriteAllTextW(const std::wstring &path, const std::wstring &text)
{
    std::string utf8;
    int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                nullptr, 0, nullptr, nullptr);
    if (n > 0)
    {
        utf8.resize(static_cast<size_t>(n));
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                            utf8.data(), n, nullptr, nullptr);
    }
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD wrote = 0;
    const bool ok = WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &wrote, nullptr) != 0;
    CloseHandle(h);
    return ok;
}

void CollectSources(const std::wstring &dir, const std::wstring &rel,
                    std::vector<std::wstring> &out)
{
    WIN32_FIND_DATAW fd = {};
    const std::wstring all = dir + L"\\*";
    HANDLE h = FindFirstFileW(all.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        const std::wstring name = fd.cFileName;
        if (name == L".git" || name == L"build" || name == L"out" || name == L".vs" ||
            name == L"bin" || name == L"obj")
            continue;
        const std::wstring full = dir + L"\\" + name;
        const std::wstring r = rel.empty() ? name : rel + L"\\" + name;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            CollectSources(full, r, out);
            continue;
        }
        const size_t dot = name.find_last_of(L'.');
        if (dot == std::wstring::npos)
            continue;
        std::wstring ext = name.substr(dot);
        for (wchar_t &c : ext)
            c = static_cast<wchar_t>(towlower(c));
        if (ext == L".cpp" || ext == L".c" || ext == L".cc" || ext == L".cxx" ||
            ext == L".h" || ext == L".hpp" || ext == L".hxx")
            out.push_back(r);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

void SupplementProjectFiles(HWND hwnd)
{
    if (g_root.empty())
        return;
    const std::wstring cmake = g_root;
    std::wstring file = cmake;
    file += L"\\CMakeLists.txt";
    if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        MessageBoxW(hwnd, L"这个工程没有 CMakeLists.txt。\n（*.slnx / *.vcxproj 的工程文件由 VS 维护，这里不动。）",
                    L"一键补充项目文件", MB_ICONINFORMATION);
        return;
    }
    std::wstring text = ReadAllTextW(file);
    if (text.empty())
    {
        MessageBoxW(hwnd, L"读不出 CMakeLists.txt。", L"一键补充项目文件", MB_ICONERROR);
        return;
    }
    if (text.find(L"GLOB") != std::wstring::npos || text.find(L"CONFIGURE_DEPENDS") != std::wstring::npos)
    {
        MessageBoxW(hwnd, L"CMakeLists.txt 已经用 file(GLOB ... CONFIGURE_DEPENDS) 自动收集源码，\n"
                          L"新增文件不用改它，重新 configure 就自动生效。",
                    L"一键补充项目文件", MB_ICONINFORMATION);
        return;
    }
    size_t pos = text.find(L"add_executable(");
    if (pos == std::wstring::npos)
        pos = text.find(L"add_library(");
    if (pos == std::wstring::npos)
    {
        MessageBoxW(hwnd, L"没找到 add_executable(...) 或 add_library(...)，无法自动补文件。",
                    L"一键补充项目文件", MB_ICONINFORMATION);
        return;
    }
    const size_t close = text.find(L')', pos);
    if (close == std::wstring::npos)
        return;
    std::wstring body = text.substr(pos, close - pos);
    std::vector<std::wstring> files;
    CollectSources(g_root, L"", files);
    int added = 0;
    std::wstring ins;
    for (const std::wstring &f : files)
    {
        std::wstring rel = f;
        for (wchar_t &ch : rel)
            if (ch == L'\\')
                ch = L'/';
        for (wchar_t &ch : body)
            if (ch == L'\\')
                ch = L'/';
        if (body.find(rel) != std::wstring::npos)
            continue;
        ins += L"    " + rel + L"\r\n";
        ++added;
    }
    if (added == 0)
    {
        MessageBoxW(hwnd, L"没有缺失的源码文件，CMakeLists.txt 已经是最新。",
                    L"一键补充项目文件", MB_ICONINFORMATION);
        return;
    }
    // 尽量把新条目插到那一行 ")" 之前，保持右括号单独成行
    size_t lineStart = text.rfind(L'\n', close);
    bool ownLine = false;
    if (lineStart != std::wstring::npos)
    {
        ownLine = true;
        for (size_t i = lineStart + 1; i < close; ++i)
            if (text[i] != L' ' && text[i] != L'\t')
                ownLine = false;
    }
    if (ownLine)
        text.insert(lineStart + 1, ins);
    else
        text.insert(close, L"\r\n" + ins);
    if (!WriteAllTextW(file, text))
    {
        MessageBoxW(hwnd, L"写入 CMakeLists.txt 失败。", L"一键补充项目文件", MB_ICONERROR);
        return;
    }
    wchar_t msg[256] = {};
    _snwprintf_s(msg, _countof(msg), _TRUNCATE, L"已把 %d 个文件补进 CMakeLists.txt。\n重新构建时会自动用上。", added);
    MessageBoxW(hwnd, msg, L"一键补充项目文件", MB_ICONINFORMATION);
}

void AddGitButtons(HWND panel)
{
    struct Item
    {
        int id;
        const wchar_t *text;
    } items[9] = {
        {kGitSup, L"补充文件"}, {kGitInit, L"初始化"}, {kGitStatus, L"状态"}, {kGitLog, L"日志"},
        {kGitCommit, L"提交"}, {kGitPush, L"推送"}, {kGitPull, L"拉取"}, {kGitBind, L"绑定账号"},
        {kGitLib, L"开发库"},
    };
    HFONT f = UiFont();
    for (int i = 0; i < 9; ++i)
    {
        int row = i / 4;
        int col = i % 4;
        g_gitBtns[i] = CreateWindowExW(0, L"BUTTON", items[i].text, WS_CHILD | WS_VISIBLE,
                                      6 + col * 72, kHeadH + 30 + row * 27, 68, 24, panel,
                                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(items[i].id)),
                                      nullptr, nullptr);
        SendMessageW(g_gitBtns[i], WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
    }
}

void LayoutGitButtons(HWND, int width, int top)
{
    const int bw = (std::max)(40, (width - 12) / 4 - 2);
    for (int i = 0; i < 9; ++i)
    {
        if (!g_gitBtns[i])
            continue;
        int row = i / 4, col = i % 4;
        MoveWindow(g_gitBtns[i], 4 + col * (bw + 2), top + 1 + row * 27, bw, 24, TRUE);
    }
}

bool GitToolCommand(HWND hwnd, int id)
{
    if (id < kGitSup || id > kGitLib)
        return false;
    if (g_root.empty())
        return true;
    const std::wstring root = g_root;
    if (id == kGitLib)
    {
        ShowLibraryWindow(GetAncestor(hwnd, GA_ROOT));
        return true;
    }
    if (id == kGitSup)
    {
        SupplementProjectFiles(hwnd);
        return true;
    }
    if (id == kGitBind)
    {
        std::wstring name, email, token, url;
        StorageGetString(L"Software\\LegacyNotepad", L"GitUser", &name);
        StorageGetString(L"Software\\LegacyNotepad", L"GitEmail", &email);
        if (!AskName(hwnd, L"绑定 Git 账号 · 1/4", L"user.name", name, name))
            return true;
        if (!AskName(hwnd, L"绑定 Git 账号 · 2/4", L"user.email", email, email))
            return true;
        std::wstring remote;
        bool ok = false;
        remote = GitRun(root, L"remote get-url origin", &ok);
        while (!remote.empty() && (remote.back() == L'\r' || remote.back() == L'\n'))
            remote.pop_back();
        if (!ok)
            remote.clear();
        if (!AskName(hwnd, L"绑定 Git 账号 · 3/4", L"仓库地址（https://...）", remote, url))
            return true;
        if (!AskName(hwnd, L"绑定 Git 账号 · 4/4", L"访问令牌（留空则用已存的凭据）", L"", token))
            return true;
        StorageSetString(L"Software\\LegacyNotepad", L"GitUser", name);
        StorageSetString(L"Software\\LegacyNotepad", L"GitEmail", email);
        std::wstring msg;
        if (!name.empty())
            msg += GitRun(root, L"config user.name \"" + name + L"\"") + L"\r\n";
        if (!email.empty())
            msg += GitRun(root, L"config user.email \"" + email + L"\"") + L"\r\n";
        if (!url.empty())
        {
            std::wstring u = url;
            if (!token.empty() && u.find(L"https://") == 0)
            {
                std::wstring hostPart = u.substr(8);
                u = L"https://x-access-token:" + token + L"@" + hostPart;
                StorageSetString(L"Software\\LegacyNotepad", L"GitToken", token);
            }
            bool setOk = false;
            std::wstring r = GitRun(root, L"remote set-url origin \"" + u + L"\"", &setOk);
            if (!setOk)
                r = GitRun(root, L"remote add origin \"" + u + L"\"");
            msg += r;
            StorageSetString(L"Software\\LegacyNotepad", L"GitRemote", url);
        }
        ShowGitOut(hwnd, L"绑定 Git 账号", msg);
        return true;
    }
    if (id == kGitInit)
    {
        bool okInit = false;
        if (IsGitRepo(root))
            MessageBoxW(hwnd, L"已经是 Git 仓库了。", L"Git 工具", MB_ICONINFORMATION);
        else
            ShowGitOut(hwnd, L"Git 初始化", GitRun(root, L"init", &okInit));
        return true;
    }
    if (!IsGitRepo(root))
    {
        MessageBoxW(hwnd, L"这个工程还不是 Git 仓库，先点「初始化」。", L"Git 工具", MB_ICONINFORMATION);
        return true;
    }
    bool ok = false;
    std::wstring out;
    switch (id)
    {
    case kGitStatus:
        out = GitRun(root, L"status --porcelain -b", &ok);
        ShowGitOut(hwnd, ok ? L"Git 状态" : L"Git 状态（失败）", out);
        return true;
    case kGitLog:
        out = GitRun(root, L"log --oneline -10", &ok);
        ShowGitOut(hwnd, L"最近提交", out);
        return true;
    case kGitCommit:
    {
        std::wstring msg = L"update";
        if (!AskName(hwnd, L"提交", L"提交说明", msg, msg))
            return true;
        out = GitRun(root, L"add -A", &ok);
        out += GitRun(root, L"commit -m \"" + msg + L"\"", &ok);
        ShowGitOut(hwnd, L"提交", out);
        return true;
    }
    case kGitPush:
        out = GitRun(root, L"push -u origin HEAD", &ok);
        ShowGitOut(hwnd, ok ? L"推送完成" : L"推送失败", out);
        return true;
    case kGitPull:
        out = GitRun(root, L"pull --ff-only", &ok);
        ShowGitOut(hwnd, ok ? L"拉取完成" : L"拉取失败", out);
        return true;
    }
    return true;
}

void PaintPanel(HWND hwnd)
{
    PAINTSTRUCT ps = {};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc = {};
    GetClientRect(hwnd, &rc);

    const COLORREF bg = IsDarkMode() ? RGB(30, 31, 34) : RGB(247, 248, 250);
    HBRUSH b = CreateSolidBrush(bg);
    FillRect(dc, &rc, b);
    DeleteObject(b);

    // 顶栏：工程名
    RECT head = {0, 0, rc.right, kHeadH};
    const COLORREF headBg = IsDarkMode() ? RGB(38, 39, 43) : RGB(234, 237, 242);
    HBRUSH hb = CreateSolidBrush(headBg);
    FillRect(dc, &head, hb);
    DeleteObject(hb);

    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, UiFont());
    SetTextColor(dc, IsDarkMode() ? RGB(210, 214, 220) : RGB(70, 76, 88));
    RECT tr = {10, 0, rc.right - 8, kHeadH};
    std::wstring name = g_root.empty() ? std::wstring(T(K_NoFolder)) : LeafName(g_root);
    DrawTextW(dc, name.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    // 顶部「一键构建产物」条的底色 + 下方一条分隔线（只有工程模式才有）
    const int barH = g_root.empty() ? 0 : BuildPropsBarHeight();
    if (barH > 0)
    {
        RECT bar = {0, kHeadH, rc.right, kHeadH + barH};
        HBRUSH bb = CreateSolidBrush(IsDarkMode() ? RGB(34, 35, 39) : RGB(241, 243, 247));
        FillRect(dc, &bar, bb);
        DeleteObject(bb);
        HBRUSH sb2 = CreateSolidBrush(IsDarkMode() ? RGB(52, 54, 60) : RGB(222, 226, 234));
        RECT sr2 = {0, kHeadH + barH - 1, rc.right, kHeadH + barH};
        FillRect(dc, &sr2, sb2);
        DeleteObject(sb2);

        // Git 工具条底色
        RECT git = {0, kHeadH + barH, rc.right, kHeadH + barH + kGitBarH};
        HBRUSH gb = CreateSolidBrush(IsDarkMode() ? RGB(33, 34, 38) : RGB(238, 241, 246));
        FillRect(dc, &git, gb);
        DeleteObject(gb);
        HBRUSH gs = CreateSolidBrush(IsDarkMode() ? RGB(52, 54, 60) : RGB(222, 226, 234));
        RECT gr = {0, kHeadH + barH + kGitBarH - 1, rc.right, kHeadH + barH + kGitBarH};
        FillRect(dc, &gr, gs);
        DeleteObject(gs);
    }

    // 属性区上方一条分隔线（只有工程模式才有属性区）
    const int propsH = g_root.empty() ? 0 : BuildPropsHeight(static_cast<int>(rc.bottom));
    const int splitY = static_cast<int>(rc.bottom) - propsH;
    if (splitY > kHeadH)
    {
        HBRUSH sb = CreateSolidBrush(IsDarkMode() ? RGB(52, 54, 60) : RGB(222, 226, 234));
        RECT sr = {0, splitY - 1, rc.right, splitY};
        FillRect(dc, &sr, sb);
        DeleteObject(sb);
    }

    // 右侧 1 像素竖线
    HPEN pen = CreatePen(PS_SOLID, 1, IsDarkMode() ? RGB(58, 60, 66) : RGB(214, 218, 226));
    HGDIOBJ old = SelectObject(dc, pen);
    MoveToEx(dc, rc.right - 1, 0, nullptr);
    LineTo(dc, rc.right - 1, rc.bottom);
    SelectObject(dc, old);
    DeleteObject(pen);

    // 可拖拽的分割条（面板右边 5px，中间三个小点提示）
    {
        HBRUSH db = CreateSolidBrush(IsDarkMode() ? RGB(42, 44, 49) : RGB(236, 239, 245));
        RECT drr = {rc.right - 5, kHeadH, rc.right, rc.bottom};
        FillRect(dc, &drr, db);
        DeleteObject(db);
        if (!g_dragSplit)
        {
            const COLORREF dot = IsDarkMode() ? RGB(88, 92, 101) : RGB(168, 174, 186);
            HBRUSH bd = CreateSolidBrush(dot);
            const int cy = kHeadH + 60;
            for (int i = 0; i < 3; ++i)
            {
                RECT dotR = {rc.right - 4, cy + i * 9, rc.right - 1, cy + i * 9 + 4};
                FillRect(dc, &dotR, bd);
            }
            DeleteObject(bd);
        }
    }

    if (g_root.empty())
    {
        RECT er = rc;
        er.top = kHeadH + 20;
        er.bottom = splitY - 8;
        SetTextColor(dc, IsDarkMode() ? RGB(140, 144, 152) : RGB(130, 136, 148));
        DrawTextW(dc, T(K_Empty), -1, &er, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
    }
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK PanelProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        EnsureIcons();
        g_tree = CreateWindowExW(0, WC_TREEVIEWW, L"",
                                 WS_CHILD | WS_VISIBLE | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT |
                                     TVS_SHOWSELALWAYS | TVS_INFOTIP | TVS_EDITLABELS,
                                 0, kHeadH, 240, 400, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdTree)),
                                 GetModuleHandleW(nullptr), nullptr);
        if (g_icons)
            TreeView_SetImageList(g_tree, g_icons, TVSIL_NORMAL);
        SendMessageW(g_tree, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE);
        ApplyTreeColors();
        RebuildTree();
        BuildPropsCreate(hwnd);
        AddGitButtons(hwnd);
        return 0;
    }
    case WM_COMMAND:
        if (GitToolCommand(hwnd, static_cast<int>(LOWORD(wParam))))
        {
            RebuildTree();
            return 0;
        }
        if (BuildPropsCommand(hwnd, wParam))
            return 0;
        break;
    case WM_SETCURSOR:
    {
        POINT pt = {};
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        RECT rc = {};
        GetClientRect(hwnd, &rc);
        if (pt.x >= rc.right - 6 && pt.y > kHeadH)
        {
            SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
            return TRUE;
        }
        break;
    }
    case WM_MOUSEMOVE:
        if (g_dragSplit)
        {
            POINT pt = {};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            int w = static_cast<int>(pt.x);
            if (w < 180)
                w = 180;
            if (w > 760)
                w = 760;
            if (w != g_panelW)
            {
                g_panelW = w;
                if (g_hwndMain)
                    SendMessageW(g_hwndMain, WM_SIZE, 0, 0);
            }
            return 0;
        }
        break;
    case WM_LBUTTONUP:
        if (g_dragSplit)
        {
            g_dragSplit = false;
            ReleaseCapture();
            StorageSetDword(L"Software\\LegacyNotepad", L"PanelWidth", static_cast<DWORD>(g_panelW));
            return 0;
        }
        break;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
    {
        HBRUSH brush = nullptr;
        if (BuildPropsCtlColor(reinterpret_cast<HWND>(lParam), reinterpret_cast<HDC>(wParam), &brush))
        {
            if (WM_CTLCOLORSTATIC == msg)
                SetBkMode(reinterpret_cast<HDC>(wParam), OPAQUE);
            return reinterpret_cast<LRESULT>(brush);
        }
        break;
    }
    case WM_PAINT:
        PaintPanel(hwnd);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
    {
        RECT rc = {};
        GetClientRect(hwnd, &rc);
        const int h = static_cast<int>(rc.bottom);
        const bool hasProject = !g_root.empty();
        const int propsH = hasProject ? BuildPropsHeight(h) : 0;
        const int barH = hasProject ? BuildPropsBarHeight() : 0;
        if (g_tree)
            MoveWindow(g_tree, 0, kHeadH + barH + (hasProject ? kGitBarH : 0), rc.right,
                       (std::max)(1, h - kHeadH - barH - (hasProject ? kGitBarH : 0) - propsH), TRUE);
        LayoutGitButtons(hwnd, static_cast<int>(rc.right), kHeadH + barH);
        for (HWND gb : g_gitBtns)
            if (gb)
                ShowWindow(gb, hasProject ? SW_SHOW : SW_HIDE);
        if (hasProject)
        {
            BuildPropsBarLayout(static_cast<int>(rc.right), kHeadH);
            BuildPropsLayout(static_cast<int>(rc.right), h);
            BuildPropsShow(true);
        }
        else
        {
            BuildPropsShow(false);
        }
        return 0;
    }
    case WM_NOTIFY:
    {
        LPNMHDR hdr = reinterpret_cast<LPNMHDR>(lParam);
        if (hdr && hdr->hwndFrom == g_tree && hdr->code == NM_CUSTOMDRAW)
        {
            LPNMTVCUSTOMDRAW cd = reinterpret_cast<LPNMTVCUSTOMDRAW>(lParam);
            if (cd->nmcd.dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
            {
                const size_t idx = static_cast<size_t>(cd->nmcd.lItemlParam);
                if (idx < g_nodes.size())
                {
                    const wchar_t mk = GitMarkOf(g_nodes[idx].path);
                    if (mk != 0)
                    {
                        COLORREF c = RGB(200, 120, 40);
                        if (mk == L'A')
                            c = RGB(60, 160, 80);
                        else if (mk == L'D')
                            c = RGB(190, 70, 70);
                        else if (mk == L'?')
                            c = IsDarkMode() ? RGB(150, 156, 168) : RGB(120, 126, 138);
                        else if (IsDarkMode())
                            c = RGB(230, 170, 70);
                        cd->clrText = c;
                        return CDRF_NEWFONT;
                    }
                }
                return CDRF_DODEFAULT;
            }
            return CDRF_DODEFAULT;
        }
        if (!hdr || hdr->hwndFrom != g_tree)
            break;

        if (hdr->code == TVN_ITEMEXPANDINGW)
        {
            const NMTREEVIEWW *tv = reinterpret_cast<const NMTREEVIEWW *>(lParam);
            if (tv->action == TVE_EXPAND)
                FillNode(tv->itemNew.hItem);
            return 0;
        }
        if (hdr->code == NM_DBLCLK || hdr->code == NM_RETURN)
        {
            HTREEITEM target = nullptr;
            if (hdr->code == NM_DBLCLK)
            {
                const NMTREEVIEWW *tv = reinterpret_cast<const NMTREEVIEWW *>(lParam);
                target = tv->itemNew.hItem;
            }
            if (!target)
                target = TreeView_GetSelection(g_tree);
            if (target)
                OpenNode(target);
            return 0;
        }
        if (hdr->code == NM_RCLICK)
        {
            HTREEITEM hit = nullptr;
            POINT pt = {};
            GetCursorPos(&pt);
            POINT client = pt;
            ScreenToClient(g_tree, &client);
            TVHITTESTINFO ht = {};
            ht.pt = client;
            hit = TreeView_HitTest(g_tree, &ht);
            if (hit && (ht.flags & TVHT_ONITEM))
                TreeView_SelectItem(g_tree, hit);
            else
                hit = TreeView_GetSelection(g_tree);

            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, CM_NEWFILE, T(K_NewFile));
            AppendMenuW(menu, MF_STRING, CM_NEWFOLDER, T(K_NewFolder));
            AppendMenuW(menu, MF_STRING, CM_NEWCLASS, ChineseUi() ? L"添加类…" : L"Add Class...");
            AppendMenuW(menu, MF_STRING, CM_ADDITEM, ChineseUi() ? L"添加新项…" : L"Add New Item...");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, CM_RENAME, T(K_Rename));
            AppendMenuW(menu, MF_STRING, CM_DELETE, T(K_Delete));
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, CM_REFRESH, T(K_Refresh));
            AppendMenuW(menu, MF_STRING, CM_REVEAL, T(K_Reveal));
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, CM_EXCLUDE, ChineseUi() ? L"从项目中排除" : L"Exclude From Project");
            AppendMenuW(menu, MF_STRING | (g_showAll ? MF_CHECKED : 0), CM_SHOWALL,
                        ChineseUi() ? L"显示所有文件" : L"Show All Files");
            AppendMenuW(menu, MF_STRING, CM_STARTUP, ChineseUi() ? L"设为启动项目" : L"Set as Startup Project");
            if (!hit)
            {
                EnableMenuItem(menu, CM_RENAME, MF_BYCOMMAND | MF_GRAYED);
                EnableMenuItem(menu, CM_DELETE, MF_BYCOMMAND | MF_GRAYED);
                EnableMenuItem(menu, CM_REVEAL, MF_BYCOMMAND | MF_GRAYED);
            }
            const UINT cmd = static_cast<UINT>(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                                              pt.x, pt.y, 0, hwnd, nullptr));
            DestroyMenu(menu);

            switch (cmd)
            {
            case CM_NEWFILE: DoNewFile(hwnd, hit); break;
            case CM_NEWCLASS: ProjectAddClass(hwnd); break;
            case CM_ADDITEM: ProjectAddNewItem(hwnd); break;
            case CM_NEWFOLDER: DoNewFolder(hwnd, hit); break;
            case CM_RENAME: DoRename(hwnd, hit); break;
            case CM_DELETE: DoDelete(hwnd, hit); break;
            case CM_REFRESH: RefreshNode(hit ? hit : TreeView_GetRoot(g_tree)); break;
            case CM_REVEAL: DoReveal(hwnd, hit); break;
            case CM_EXCLUDE: DoExclude(hwnd, hit); break;
            case CM_SHOWALL: DoShowAll(hwnd, !g_showAll); break;
            case CM_STARTUP: DoStartup(hwnd); break;
            default: break;
            }
            return 0;
        }
        if (hdr->code == TVN_KEYDOWN)
        {
            const NMTVKEYDOWN *kd = reinterpret_cast<const NMTVKEYDOWN *>(lParam);
            if (kd->wVKey == VK_DELETE)
            {
                DoDelete(hwnd, TreeView_GetSelection(g_tree));
                return 0;
            }
            if (kd->wVKey == VK_F2)
            {
                DoRename(hwnd, TreeView_GetSelection(g_tree));
                return 0;
            }
            if (kd->wVKey == VK_F5)
            {
                RefreshNode(TreeView_GetSelection(g_tree));
                return 0;
            }
        }
        break;
    }
    case WM_LBUTTONDOWN:
    {
        RECT rc = {};
        GetClientRect(hwnd, &rc);
        const int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
        const int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
        if (mx >= rc.right - 6 && my > kHeadH)
        {
            g_dragSplit = true;
            SetCapture(hwnd);
            return 0;
        }
        SetFocus(g_tree);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ------------------------------------------------------------------ */
/*  全局查找                                                           */
/* ------------------------------------------------------------------ */

struct Result
{
    std::wstring path;
    int line = 0;
    std::wstring text;
};

std::vector<Result> g_results;
std::vector<int> g_groupOf;
bool g_groupByFile = false;
HWND g_searchDlg = nullptr;
std::wstring g_jumpPath;
int g_jumpLine = 0;

bool SkipDirName(const std::wstring &name)
{
    static const wchar_t *skip[] = {L".git", L".svn", L"node_modules", L"$RECYCLE.BIN",
                                    L"System Volume Information", L".vs", L"build", L"out"};
    for (const wchar_t *s : skip)
        if (_wcsicmp(name.c_str(), s) == 0)
            return true;
    return false;
}

bool BinaryExtension(const std::wstring &name)
{
    static const wchar_t *ext[] = {
        L".exe", L".dll", L".sys", L".obj", L".lib", L".pdb", L".ilk", L".res", L".class", L".jar",
        L".pyc", L".o", L".a", L".so", L".png", L".jpg", L".jpeg", L".gif", L".bmp", L".ico", L".webp",
        L".zip", L".7z", L".rar", L".gz", L".xz", L".bz2", L".pdf", L".ttf", L".otf", L".woff", L".woff2",
        L".mp3", L".mp4", L".wav", L".flac", L".mkv", L".avi", L".mov", L".db", L".sqlite", L".bin", L".dat"};
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos)
        return false;
    const std::wstring extLow = [&]()
    {
        std::wstring s = name.substr(dot);
        for (wchar_t &c : s)
            c = static_cast<wchar_t>(towlower(c));
        return s;
    }();
    for (const wchar_t *e : ext)
        if (extLow == e)
            return true;
    return false;
}

void WalkFiles(const std::wstring &dir, std::vector<std::wstring> &out, int depth)
{
    if (depth > 24)
        return;
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW(JoinPath(dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        const std::wstring full = JoinPath(dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (!SkipDirName(fd.cFileName))
                WalkFiles(full, out, depth + 1);
        }
        else
        {
            if (BinaryExtension(fd.cFileName))
                continue;
            if (fd.nFileSizeLow > 8u * 1024u * 1024u)
                continue;
            out.push_back(full);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

bool ReadAllBytes(const std::wstring &path, std::vector<BYTE> &out)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER sz = {};
    bool ok = false;
    if (GetFileSizeEx(h, &sz) && sz.QuadPart >= 0 && sz.QuadPart < 16 * 1024 * 1024)
    {
        out.resize(static_cast<size_t>(sz.QuadPart));
        DWORD got = 0;
        ok = out.empty() ? true : (ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) != 0);
        if (ok && got < out.size())
            out.resize(got);
    }
    CloseHandle(h);
    return ok;
}

bool LooksBinary(const std::vector<BYTE> &data)
{
    const size_t n = (std::min)(data.size(), static_cast<size_t>(2048));
    for (size_t i = 0; i < n; ++i)
        if (data[i] == 0)
            return true;
    return false;
}

std::wstring Lower(const std::wstring &s)
{
    std::wstring r = s;
    for (wchar_t &c : r)
        c = static_cast<wchar_t>(towlower(c));
    return r;
}

// 按行扫描（\r\n / \n / \r 都算换行），行号从 1 开始
int ScanText(const std::wstring &path, const std::wstring &text, const std::wstring &needle,
             bool matchCase, std::vector<Result> &out)
{
    if (needle.empty())
        return 0;
    const std::wstring hay = matchCase ? text : Lower(text);
    const std::wstring q = matchCase ? needle : Lower(needle);
    int found = 0;
    int line = 1;
    size_t pos = 0;
    while (pos <= text.size())
    {
        size_t eol = pos;
        while (eol < text.size() && text[eol] != L'\n' && text[eol] != L'\r')
            ++eol;
        const size_t lineEnd = eol;
        const size_t hit = hay.find(q, pos);
        if (hit != std::wstring::npos && hit < lineEnd)
        {
            Result r;
            r.path = path;
            r.line = line;
            r.text = text.substr(pos, (std::min)(lineEnd - pos, static_cast<size_t>(240)));
            out.push_back(r);
            ++found;
        }
        // 跳过换行
        if (eol >= text.size())
            break;
        if (text[eol] == L'\r' && eol + 1 < text.size() && text[eol + 1] == L'\n')
            ++eol;
        pos = eol + 1;
        ++line;
    }
    return found;
}

void BuildResultGroups(HWND list)
{
    g_groupOf.assign(g_results.size(), -1);
    if (!list)
        return;
    ListView_EnableGroupView(list, g_groupByFile);
    if (!g_groupByFile)
        return;
    std::vector<std::wstring> order;
    for (const Result &r : g_results)
    {
        bool seen = false;
        for (const std::wstring &p : order)
            if (p == r.path)
            {
                seen = true;
                break;
            }
        if (seen)
            continue;
        order.push_back(r.path);
        LVGROUP grp = {};
        grp.mask = LVGF_HEADER | LVGF_GROUPID | LVGF_ALIGN;
        grp.uAlign = LVGA_HEADER_LEFT;
        grp.iGroupId = static_cast<int>(order.size()) - 1;
        std::wstring head = LeafName(r.path) + L"  —  " + r.path;
        grp.pszHeader = const_cast<LPWSTR>(head.c_str());
        grp.cchHeader = static_cast<int>(head.size());
        ListView_InsertGroup(list, -1, &grp);
    }
    std::map<std::wstring, int> ids;
    for (size_t i = 0; i < order.size(); ++i)
        ids[order[i]] = static_cast<int>(i);
    for (size_t i = 0; i < g_results.size(); ++i)
        g_groupOf[i] = ids[g_results[i].path];
}

void DoSearch(HWND dlg, bool matchCase)
{
    g_results.clear();
    HWND list = GetDlgItem(dlg, kIdList);
    if (list)
        ListView_DeleteAllItems(list);
    if (g_root.empty())
    {
        SetDlgItemTextW(dlg, kIdInfo, T(K_NeedOpen));
        return;
    }
    wchar_t qbuf[512] = {};
    GetDlgItemTextW(dlg, kIdQuery, qbuf, 511);
    const std::wstring query = qbuf;
    if (query.empty())
        return;

    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    std::vector<std::wstring> files;
    WalkFiles(g_root, files, 0);

    const size_t kMaxResults = 10000;
    for (const std::wstring &f : files)
    {
        if (g_results.size() >= kMaxResults)
            break;
        std::vector<BYTE> data;
        if (!ReadAllBytes(f, data) || data.empty() || LooksBinary(data))
            continue;
        const auto enc = DetectEncoding(data);
        const std::wstring text = DecodeText(data, enc.first);
        ScanText(f, text, query, matchCase, g_results);
    }
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));

    BuildResultGroups(list);
    if (list)
    {
        ListView_SetItemCount(list, static_cast<int>(g_results.size()));
    }
    wchar_t info[128] = {};
    _snwprintf_s(info, _countof(info), _TRUNCATE, ChineseUi() ? L"共 %d 处匹配" : L"%d match(es)",
                 static_cast<int>(g_results.size()));
    SetDlgItemTextW(dlg, kIdInfo, info);

    // 列表是虚拟的，按需取行，几千条结果也不卡
    if (list && !g_results.empty())
        ListView_SetItemState(list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

int ReplaceAllInText(std::wstring &text, const std::wstring &needle, const std::wstring &repl,
                     bool matchCase, int &count)
{
    if (needle.empty())
        return 0;
    int n = 0;
    const std::wstring q = matchCase ? needle : Lower(needle);
    const std::wstring hay = matchCase ? text : Lower(text); // 只算一遍小写，避免循环里反复整段转换
    size_t pos = 0;
    std::wstring out;
    while (pos < text.size())
    {
        const size_t hit = hay.find(q, pos);
        if (hit == std::wstring::npos)
        {
            out.append(text, pos, std::wstring::npos);
            break;
        }
        out.append(text, pos, hit - pos);
        out.append(repl);
        pos = hit + needle.size();
        ++n;
    }
    if (n)
        text = out;
    count = n;
    return n;
}

void DoReplaceAll(HWND dlg, bool matchCase)
{
    wchar_t qbuf[512] = {};
    wchar_t rbuf[512] = {};
    GetDlgItemTextW(dlg, kIdQuery, qbuf, 511);
    GetDlgItemTextW(dlg, kIdReplace, rbuf, 511);
    const std::wstring query = qbuf;
    const std::wstring repl = rbuf;
    if (query.empty())
        return;

    if (MessageBoxW(dlg, ChineseUi() ? L"将修改工程内所有文本文件，确定继续吗？" : L"Modify all text files in the project?",
                    T(K_ReplaceBtn), MB_YESNO | MB_ICONWARNING) != IDYES)
        return;

    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    std::vector<std::wstring> files;
    WalkFiles(g_root, files, 0);
    int total = 0;
    for (const std::wstring &f : files)
    {
        std::vector<BYTE> data;
        if (!ReadAllBytes(f, data) || data.empty() || LooksBinary(data))
            continue;
        const auto enc = DetectEncoding(data);
        std::wstring text = DecodeText(data, enc.first);
        int n = 0;
        std::wstring work = text;
        ReplaceAllInText(work, query, repl, matchCase, n);
        if (n == 0)
            continue;
        const std::vector<BYTE> outBytes = EncodeText(work, enc.first, enc.second);
        HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        DWORD wrote = 0;
        if (outBytes.empty() || WriteFile(h, outBytes.data(), static_cast<DWORD>(outBytes.size()), &wrote, nullptr))
            total += n;
        CloseHandle(h);
    }
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));

    wchar_t info[160] = {};
    _snwprintf_s(info, _countof(info), _TRUNCATE, T(K_Replaced), total);
    SetDlgItemTextW(dlg, kIdInfo, info);
    DoSearch(dlg, matchCase);
}

// 虚拟列表：只在需要时填行
void OnListGetDispInfo(LPNMLVDISPINFOW di)
{
    if (!di || !(di->item.mask & LVIF_TEXT))
        return;
    const int idx = di->item.iItem;
    if (idx < 0 || idx >= static_cast<int>(g_results.size()))
        return;
    if (g_groupByFile && (di->item.mask & LVIF_GROUPID))
        di->item.iGroupId = idx < static_cast<int>(g_groupOf.size()) ? g_groupOf[idx] : -1;
    const Result &r = g_results[static_cast<size_t>(idx)];
    static std::wstring buf;
    switch (di->item.iSubItem)
    {
    case 0:
        buf = LeafName(r.path);
        break;
    case 1:
    {
        wchar_t ln[16] = {};
        _snwprintf_s(ln, _countof(ln), _TRUNCATE, L"%d", r.line);
        buf = ln;
        break;
    }
    default:
    {
        buf = r.text;
        for (wchar_t &c : buf)
            if (c == L'\t')
                c = L' ';
        break;
    }
    }
    di->item.pszText = const_cast<LPWSTR>(buf.c_str());
}

void JumpToSelection(HWND dlg)
{
    HWND list = GetDlgItem(dlg, kIdList);
    if (!list)
        return;
    const int sel = ListView_GetNextItem(list, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= static_cast<int>(g_results.size()))
        return;
    g_jumpPath = g_results[static_cast<size_t>(sel)].path;
    g_jumpLine = g_results[static_cast<size_t>(sel)].line;
    DestroyWindow(dlg);
}

LRESULT CALLBACK SearchProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        HFONT f = UiFont();
        HWND hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                     WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                                         LVS_NOSORTHEADER | LVS_OWNERDATA,
                                     12, 96, 620, 300, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdList)),
                                     GetModuleHandleW(nullptr), nullptr);
        ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        LVCOLUMNW col = {};
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        col.fmt = LVCFMT_LEFT;
        col.cx = 150;
        col.pszText = const_cast<LPWSTR>(T(K_ColFile));
        ListView_InsertColumn(hList, 0, &col);
        col.cx = 50;
        col.fmt = LVCFMT_RIGHT;
        col.pszText = const_cast<LPWSTR>(T(K_ColLine));
        ListView_InsertColumn(hList, 1, &col);
        col.cx = 420;
        col.fmt = LVCFMT_LEFT;
        col.pszText = const_cast<LPWSTR>(T(K_ColText));
        ListView_InsertColumn(hList, 2, &col);
        SendMessageW(hList, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);

        HWND hQ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                  WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 12, 32, 300, 24, hwnd,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdQuery)), nullptr, nullptr);
        HWND hCase = CreateWindowExW(0, L"BUTTON", T(K_MatchCase), WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                     324, 33, 160, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdCase)), nullptr, nullptr);
        HWND hGroup = CreateWindowExW(0, L"BUTTON", ChineseUi() ? L"按文件分组" : L"Group by file",
                                      WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 492, 33, 120, 22, hwnd,
                                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdGroup)), nullptr, nullptr);
        if (g_groupByFile)
            SendMessageW(hGroup, BM_SETCHECK, BST_CHECKED, 0);
        HWND hR = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                  WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 12, 62, 470, 24, hwnd,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdReplace)), nullptr, nullptr);
        HWND hFind = CreateWindowExW(0, L"BUTTON", T(K_SearchBtn), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                     490, 61, 90, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSearch)), nullptr, nullptr);
        HWND hRep = CreateWindowExW(0, L"BUTTON", T(K_ReplaceBtn), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                    586, 61, 100, 26, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdReplaceAll)), nullptr, nullptr);
        HWND hInfo = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                                     12, 404, 660, 20, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdInfo)), nullptr, nullptr);
        for (HWND h : {hQ, hCase, hGroup, hR, hFind, hRep, hInfo})
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
        SetFocus(hQ);
        return 0;
    }
    case WM_COMMAND:
    {
        const int id = LOWORD(wParam);
        if (id == IDCANCEL)
        {
            DestroyWindow(hwnd);
            return 0;
        }
        const bool matchCase = SendDlgItemMessageW(hwnd, kIdCase, BM_GETCHECK, 0, 0) == BST_CHECKED;
        if (id == kIdSearch)
        {
            DoSearch(hwnd, matchCase);
            return 0;
        }
        if (id == kIdReplaceAll)
        {
            DoReplaceAll(hwnd, matchCase);
            return 0;
        }
        if (id == kIdGroup)
        {
            g_groupByFile = SendDlgItemMessageW(hwnd, kIdGroup, BM_GETCHECK, 0, 0) == BST_CHECKED;
            HWND list = GetDlgItem(hwnd, kIdList);
            BuildResultGroups(list);
            if (list)
            {
                ListView_DeleteAllItems(list);
                ListView_SetItemCount(list, static_cast<int>(g_results.size()));
            }
            return 0;
        }
        break;
    }
    case WM_NOTIFY:
    {
        LPNMHDR hdr = reinterpret_cast<LPNMHDR>(lParam);
        if (!hdr || hdr->idFrom != kIdList)
            break;
        if (hdr->code == LVN_GETDISPINFOW)
        {
            OnListGetDispInfo(reinterpret_cast<LPNMLVDISPINFOW>(lParam));
            return 0;
        }
        if (hdr->code == NM_DBLCLK || hdr->code == LVN_ITEMACTIVATE)
        {
            JumpToSelection(hwnd);
            return 0;
        }
        if (hdr->code == LVN_KEYDOWN)
        {
            const NMLVKEYDOWN *kd = reinterpret_cast<const NMLVKEYDOWN *>(lParam);
            if (kd->wVKey == VK_RETURN)
            {
                JumpToSelection(hwnd);
                return 0;
            }
        }
        break;
    }
    case WM_SIZE:
    {
        RECT rc = {};
        GetClientRect(hwnd, &rc);
        if (HWND l = GetDlgItem(hwnd, kIdList))
            MoveWindow(l, 12, 96, rc.right - 24, (std::max)(1, static_cast<int>(rc.bottom) - 128), TRUE);
        if (HWND i = GetDlgItem(hwnd, kIdInfo))
            MoveWindow(i, 12, rc.bottom - 26, rc.right - 24, 20, TRUE);
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

/* ------------------------------------------------------------------ */
/*  对外接口                                                           */
/* ------------------------------------------------------------------ */

void ProjectAddClass(HWND owner)
{
    AddClassImpl(owner);
}

void ProjectAddNewItem(HWND owner)
{
    AddNewItemImpl(owner);
}

void ProjectAddExistingItem(HWND owner)
{
    AddExistingItemImpl(owner);
}

std::wstring ProjectRootPath()
{
    return g_root;
}

void ProjectExcludeSelected(HWND owner)
{
    if (!g_tree)
        return;
    DoExclude(owner, TreeView_GetSelection(g_tree));
}

void ProjectToggleShowAll(HWND owner)
{
    DoShowAll(owner, !g_showAll);
}

void ProjectSetStartup(HWND owner)
{
    if (g_root.empty())
        return;
    DoStartup(owner);
}

bool ProjectVisible()
{
    return g_visible && g_panel && !g_root.empty();
}

int ProjectWidth()
{
    return g_panelW;
}

void ProjectLayout(int x, int y, int w, int h)
{
    if (!g_panel)
        return;
    if (!ProjectVisible())
    {
        ShowWindow(g_panel, SW_HIDE);
        return;
    }
    ShowWindow(g_panel, SW_SHOW);
    MoveWindow(g_panel, x, y, w, h, TRUE);
}

void ProjectApplyTheme()
{
    if (g_panel)
        InvalidateRect(g_panel, nullptr, TRUE);
    ApplyTreeColors();
    BuildPropsApplyTheme();
}

void ProjectSetModeVisible(bool vis)
{
    if (!vis)
    {
        g_visible = false;
        if (g_panel)
            ShowWindow(g_panel, SW_HIDE);
    }
    else if (!g_root.empty())
    {
        g_visible = true;
        if (g_panel)
            ShowWindow(g_panel, SW_SHOW);
    }
    if (g_hwndMain)
    {
        RECT rc;
        GetClientRect(g_hwndMain, &rc);
        SendMessage(g_hwndMain, WM_SIZE, SIZE_RESTORED, MAKELPARAM(rc.right, rc.bottom));
    }
}

void ProjectCloseFolder()
{
    g_root.clear();
    g_visible = false;
    g_jumpPath.clear();
    BuildPropsClear();
    if (g_tree)
    {
        TreeView_DeleteAllItems(g_tree);
        g_nodes.clear();
        g_filled.clear();
    }
    if (g_panel)
    {
        InvalidateRect(g_panel, nullptr, TRUE);
        ShowWindow(g_panel, SW_HIDE);
    }
    StorageSetString(L"Software\\LegacyNotepad", L"ProjectRoot", std::wstring());
    if (g_hwndMain)
    {
        SendMessageW(g_hwndMain, WM_SIZE, 0, 0);
        InvalidateRect(g_hwndMain, nullptr, TRUE);
    }
}

static void SetRoot(const std::wstring &path)
{
    bool isDir = false;
    if (!PathExists(path, &isDir) || !isDir)
        return;
    g_root = path;
    g_visible = true;
    LoadExcluded();
    DWORD pw = 0;
    if (StorageGetDword(L"Software\\LegacyNotepad", L"PanelWidth", &pw) && pw >= 180 && pw <= 760)
        g_panelW = static_cast<int>(pw);
    StorageSetString(L"Software\\LegacyNotepad", L"ProjectRoot", g_root);
    if (!g_panel)
    {
        HINSTANCE inst = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = PanelProc;
        wc.hInstance = inst;
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kPanelClass;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassExW(&wc);
        g_panel = CreateWindowExW(0, kPanelClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                                  0, 0, kPanelWidth, 400, g_hwndMain, nullptr, inst, nullptr);
    }
    if (g_tree)
        RebuildTree();
    BuildPropsSetRoot(g_root);
    if (g_panel)
    {
        InvalidateRect(g_panel, nullptr, TRUE);
        ShowWindow(g_panel, SW_SHOW);
    }
    if (g_hwndMain)
        SendMessageW(g_hwndMain, WM_SIZE, 0, 0);
}

void ProjectOpenProjectFile(HWND owner)
{
    wchar_t file[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.hwndOwner = owner;
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = ChineseUi() ? L"打开项目（选 .sln / .slnx / CMakeLists.txt / .vcxproj）"
                                 : L"Open project (.sln / .slnx / CMakeLists.txt / .vcxproj)";
    ofn.lpstrFilter = L"项目文件 (*.sln;*.slnx;*.vcxproj;CMakeLists.txt)\0*.sln;*.slnx;*.vcxproj;CMakeLists.txt\0"
                      L"解决方案 (*.sln;*.slnx)\0*.sln;*.slnx\0"
                      L"CMake (*.txt)\0CMakeLists.txt\0"
                      L"Visual Studio 工程 (*.vcxproj)\0*.vcxproj\0"
                      L"所有文件 (*.*)\0*.*\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn))
        return;

    std::wstring dir(file);
    const size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos)
        dir.resize(slash);
    if (!dir.empty())
        SetRoot(dir);
}

void ProjectOpenPath(const std::wstring &path)
{
    SetRoot(path);
}

void ProjectOpenFolderDialog(HWND owner)
{
    BROWSEINFOW bi = {};
    bi.hwndOwner = owner;
    bi.lpszTitle = T(K_Open);
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX | BIF_USENEWUI;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl)
        return;
    wchar_t path[MAX_PATH] = {};
    const bool ok = SHGetPathFromIDListW(pidl, path);
    CoTaskMemFree(pidl);
    if (ok && path[0])
        SetRoot(path);
}

void ProjectGlobalSearch(HWND owner)
{
    if (g_searchDlg)
    {
        SetForegroundWindow(g_searchDlg);
        return;
    }
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SearchProc;
    wc.hInstance = inst;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kSearchClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    RECT ro = {};
    GetWindowRect(owner, &ro);
    const int w = 700;
    const int h = 470;
    const int x = ro.left + ((ro.right - ro.left) - w) / 2;
    const int y = ro.top + ((ro.bottom - ro.top) - h) / 2;

    EnableWindow(owner, FALSE);
    g_searchDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, kSearchClass, T(K_SearchTitle),
                                  WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                                  x, y, w, h, owner, nullptr, inst, nullptr);
    if (!g_searchDlg)
    {
        EnableWindow(owner, TRUE);
        return;
    }
    ShowWindow(g_searchDlg, SW_SHOW);
    g_jumpPath.clear();

    MSG msg;
    while (IsWindow(g_searchDlg) && GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        if (!IsDialogMessageW(g_searchDlg, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    g_searchDlg = nullptr;
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);

    if (!g_jumpPath.empty())
    {
        LoadFile(g_jumpPath);
        if (g_jumpLine > 0)
        {
            const int start = CE_LineIndex(g_hwndEditor, g_jumpLine - 1);
            if (start >= 0)
            {
                CE_SetSelection(g_hwndEditor, static_cast<DWORD>(start), static_cast<DWORD>(start));
                CE_ScrollCaret(g_hwndEditor);
                SetFocus(g_hwndEditor);
            }
        }
    }
}

void ProjectUpdateMenuText()
{
    HMENU menu = GetMenu(g_hwndMain);
    if (!menu)
        return;
    HMENU sub = nullptr;
    const int count = GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i)
    {
        const UINT id = GetMenuItemID(menu, static_cast<UINT>(i));
        (void)id;
        // 顶层 POPUP 的 GetMenuItemID 返回 -1，改按子菜单里的命令找
        HMENU s = GetSubMenu(menu, static_cast<UINT>(i));
        if (!s)
            continue;
        if (GetMenuItemID(s, 0) == IDM_PROJECT_OPEN)
        {
            sub = s;
            ModifyMenuW(menu, static_cast<UINT>(i), MF_BYPOSITION | MF_STRING | MF_POPUP,
                        reinterpret_cast<UINT_PTR>(s), T(K_MenuTitle));
            break;
        }
    }
    if (!sub)
        return;
    ModifyMenuW(sub, IDM_PROJECT_OPEN, MF_BYCOMMAND | MF_STRING, IDM_PROJECT_OPEN, T(K_Open));
    ModifyMenuW(sub, IDM_PROJECT_CLOSE, MF_BYCOMMAND | MF_STRING, IDM_PROJECT_CLOSE, T(K_Close));
    ModifyMenuW(sub, IDM_PROJECT_SEARCH, MF_BYCOMMAND | MF_STRING, IDM_PROJECT_SEARCH, T(K_SearchTitle));
    EnableMenuItem(sub, IDM_PROJECT_CLOSE, MF_BYCOMMAND | (g_root.empty() ? MF_GRAYED : MF_ENABLED));

    const std::wstring buildText = ChineseUi() ? L"构建项目\tCtrl+Shift+B" : L"Build Project\tCtrl+Shift+B";
    const std::wstring cleanText = ChineseUi() ? L"清理项目" : L"Clean Project";
    const std::wstring detectText = ChineseUi() ? L"重新检测工程属性" : L"Re-detect Project";
    ModifyMenuW(sub, IDM_PROJECT_BUILD, MF_BYCOMMAND | MF_STRING, IDM_PROJECT_BUILD, buildText.c_str());
    ModifyMenuW(sub, IDM_PROJECT_CLEAN, MF_BYCOMMAND | MF_STRING, IDM_PROJECT_CLEAN, cleanText.c_str());
    ModifyMenuW(sub, IDM_PROJECT_DETECT, MF_BYCOMMAND | MF_STRING, IDM_PROJECT_DETECT, detectText.c_str());
    EnableMenuItem(sub, IDM_PROJECT_BUILD, MF_BYCOMMAND | (g_root.empty() ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(sub, IDM_PROJECT_CLEAN, MF_BYCOMMAND | (g_root.empty() ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(sub, IDM_PROJECT_DETECT, MF_BYCOMMAND | (g_root.empty() ? MF_GRAYED : MF_ENABLED));

    // 「添加类 / 添加新项 / 添加现有项」
    ModifyMenuW(sub, IDM_PROJECT_NEWCLASS, MF_BYCOMMAND | MF_STRING, IDM_PROJECT_NEWCLASS,
                ChineseUi() ? L"添加类(&C)…" : L"Add &Class...");
    ModifyMenuW(sub, IDM_PROJECT_NEWITEM, MF_BYCOMMAND | MF_STRING, IDM_PROJECT_NEWITEM,
                ChineseUi() ? L"添加新项(&I)…\tCtrl+Shift+A" : L"Add New &Item...\tCtrl+Shift+A");
    ModifyMenuW(sub, IDM_PROJECT_ADDEXIST, MF_BYCOMMAND | MF_STRING, IDM_PROJECT_ADDEXIST,
                ChineseUi() ? L"添加现有项(&X)…" : L"Add E&xisting Item...");
    EnableMenuItem(sub, IDM_PROJECT_NEWCLASS, MF_BYCOMMAND | (g_root.empty() ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(sub, IDM_PROJECT_NEWITEM, MF_BYCOMMAND | (g_root.empty() ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(sub, IDM_PROJECT_ADDEXIST, MF_BYCOMMAND | (g_root.empty() ? MF_GRAYED : MF_ENABLED));

    // 文件菜单里的「打开项目 / 新建项目」跟着界面语言走
    HMENU fileMenu = nullptr;
    for (int i = 0; i < count; ++i)
    {
        HMENU s = GetSubMenu(menu, static_cast<UINT>(i));
        if (s && GetMenuItemID(s, 0) == IDM_FILE_NEW)
        {
            fileMenu = s;
            break;
        }
    }
    if (fileMenu)
    {
        const std::wstring openProj = ChineseUi() ? L"打开项目…" : L"Open Project...";
        const std::wstring closeProj = ChineseUi() ? L"关闭项目" : L"Close Project";
        const std::wstring newProj = ChineseUi() ? L"新建项目（模板）…\tCtrl+Alt+N" : L"New Project (Templates)...\tCtrl+Alt+N";
        ModifyMenuW(fileMenu, IDM_FILE_OPENPROJ, MF_BYCOMMAND | MF_STRING, IDM_FILE_OPENPROJ, openProj.c_str());
        ModifyMenuW(fileMenu, IDM_FILE_CLOSEPROJ, MF_BYCOMMAND | MF_STRING, IDM_FILE_CLOSEPROJ, closeProj.c_str());
        ModifyMenuW(fileMenu, IDM_FILE_NEWPROJ, MF_BYCOMMAND | MF_STRING, IDM_FILE_NEWPROJ, newProj.c_str());
        EnableMenuItem(fileMenu, IDM_FILE_CLOSEPROJ, MF_BYCOMMAND | (g_root.empty() ? MF_GRAYED : MF_ENABLED));
    }
}

void ProjectInit(HWND main)
{
    if (g_inited)
        return;
    g_inited = true;
    (void)main;
    // 不再自动恢复上次的工程：普通打开软件就是纯文本编辑模式，
    // 要工程/文件树就走「文件 → 打开项目…」自己选。
}

void ProjectShutdown()
{
    if (g_panel)
    {
        BuildPropsDestroy();
        DestroyWindow(g_panel);
        g_panel = nullptr;
        g_tree = nullptr;
    }
    if (g_icons)
    {
        ImageList_Destroy(g_icons);
        g_icons = nullptr;
    }
    g_nodes.clear();
    g_filled.clear();
}
