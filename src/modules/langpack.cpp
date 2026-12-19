#include "langpack.h"
#include "core/globals.h"
#include "core/storage.h"
#include "lang/lang.h"
#include "toolchains.h"
#include "toolchainui.h"

#include <windows.h>
#include <commctrl.h>
#include <cwctype>
#include <cstdio>
#include <string>
#include <vector>
#include <algorithm>

namespace
{
/* ================= 语言包注册表 ================= */

struct PackEntry
{
    std::wstring name;
    std::wstring file;
    HMODULE mod;
    std::vector<std::wstring> strings;
};

std::vector<PackEntry> g_packs;
LangStrings g_packCopy; // 语言包字符串的宿主副本：插件被卸载后界面也不会用到野指针
std::wstring g_activeName;

const wchar_t *kLangSection = L"Language";
const wchar_t *kPackValue = L"Pack";

bool UiZh()
{
    const LangID id = GetCurrentLanguage();
    return id == LangID::ZH_CN || id == LangID::ZH_TW;
}

std::wstring ReadPackChoice()
{
    std::wstring v;
    if (!StorageGetString(kLangSection, kPackValue, &v))
        return std::wstring();
    return v;
}

PackEntry *FindByName(const std::wstring &name)
{
    for (PackEntry &p : g_packs)
        if (p.name == name)
            return &p;
    return nullptr;
}

std::wstring SanitizeCode(const std::wstring &in)
{
    std::wstring out;
    for (wchar_t c : in)
    {
        if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'_' ||
            c == L'-')
            out.push_back(c);
    }
    if (out.empty())
        out = L"lang";
    return out;
}

/* ================= 语言菜单 ================= */

void RemovePackMenuItems(HMENU m)
{
    for (int i = GetMenuItemCount(m) - 1; i >= 0; --i)
    {
        const UINT id = GetMenuItemID(m, i);
        if (id != static_cast<UINT>(-1) && id >= static_cast<UINT>(LANGPACK_CMD_BASE) &&
            id < static_cast<UINT>(LANGPACK_CMD_LAST))
            DeleteMenu(m, static_cast<UINT>(i), MF_BYPOSITION);
    }
}

/* ================= 制作窗口 ================= */

const int IDC_LP_ROWSPANE = 2100;
const int IDC_LP_NAME = 2101;
const int IDC_LP_CODE = 2102;
const int IDC_LP_SRCLANG = 2103;
const int IDC_LP_GEN = 2104;
const int IDC_LP_CLOSE = 2105;
const int IDC_LP_NAME_EDIT = 2106;
const int IDC_LP_CODE_EDIT = 2107;
const int IDC_LP_HINT = 2108;
const int IDC_LP_OPENCP = 2109;

const int kRowH = 26;
const int kRowGap = 2;

struct RowCtl
{
    HWND label;
    HWND edit;
};

struct Maker
{
    HWND hwnd = nullptr;
    HWND rows = nullptr;
    HWND nameEdit = nullptr;
    HWND codeEdit = nullptr;
    HWND srcCombo = nullptr;
    HWND hint = nullptr;
    std::vector<RowCtl> rowCtl;
    std::vector<std::wstring> src;   // 当前原文语言的全部字符串
    std::vector<std::wstring> tr[static_cast<int>(LangID::COUNT)]; // 每种原文语言各自的译文缓存
    int srcLang = 0;
    int scroll = 0;
    int contentH = 0;
    int viewH = 0;
};

Maker g_m;
bool g_makerRegistered = false;

void SaveCurrentTranslations()
{
    if (g_m.src.empty())
        return;
    std::vector<std::wstring> &dst = g_m.tr[g_m.srcLang];
    dst.clear();
    dst.reserve(g_m.rowCtl.size());
    for (const RowCtl &r : g_m.rowCtl)
    {
        std::wstring t;
        const int len = GetWindowTextLengthW(r.edit);
        if (len > 0)
        {
            t.resize(static_cast<size_t>(len) + 1);
            GetWindowTextW(r.edit, t.data(), len + 1);
            t.resize(static_cast<size_t>(len));
        }
        dst.push_back(t);
    }
}

void ClampScroll()
{
    const int maxScroll = (std::max)(0, g_m.contentH - g_m.viewH);
    if (g_m.scroll < 0)
        g_m.scroll = 0;
    if (g_m.scroll > maxScroll)
        g_m.scroll = maxScroll;
}

void ScrollRowsTo(int pos)
{
    if (!g_m.rows)
        return;
    g_m.scroll = pos;
    ClampScroll();
    SetScrollPos(g_m.rows, SB_VERT, g_m.scroll, TRUE);
    for (int i = 0; i < static_cast<int>(g_m.rowCtl.size()); ++i)
    {
        RECT rc = {};
        GetClientRect(g_m.rows, &rc);
        const int w = static_cast<int>(rc.right - rc.left);
        const int labelW = (std::max)(220, w * 46 / 100);
        const int y = 4 + i * kRowH - g_m.scroll;
        MoveWindow(g_m.rowCtl[static_cast<size_t>(i)].label, 6, y, labelW - 12, 22, TRUE);
        MoveWindow(g_m.rowCtl[static_cast<size_t>(i)].edit, labelW, y, (std::max)(120, w - labelW - 22), 22, TRUE);
    }
    InvalidateRect(g_m.rows, nullptr, TRUE);
}

void LayoutRows()
{
    if (!g_m.rows)
        return;
    RECT rc = {};
    GetClientRect(g_m.rows, &rc);
    g_m.viewH = rc.bottom - rc.top;
    g_m.contentH = 8 + static_cast<int>(g_m.rowCtl.size()) * kRowH;
    SCROLLINFO si = {};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = (std::max)(0, g_m.contentH - 1);
    si.nPage = static_cast<UINT>((std::max)(1, g_m.viewH));
    si.nPos = g_m.scroll;
    SetScrollInfo(g_m.rows, SB_VERT, &si, TRUE);
    ScrollRowsTo(g_m.scroll);
}

void RebuildRows()
{
    if (!g_m.rows)
        return;
    for (RowCtl &r : g_m.rowCtl)
    {
        DestroyWindow(r.label);
        DestroyWindow(r.edit);
    }
    g_m.rowCtl.clear();
    g_m.scroll = 0;

    const LangStrings *base = LangStringsFor(static_cast<LangID>(g_m.srcLang));
    if (!base)
        base = LangStringsFor(LangID::EN);
    g_m.src = LangStringsToVector(*base);

    std::vector<std::wstring> &trs = g_m.tr[g_m.srcLang];
    if (trs.size() != g_m.src.size())
        trs.resize(g_m.src.size());
    for (int i = 0; i < static_cast<int>(g_m.src.size()); ++i)
    {
        RowCtl rc;
        rc.label = CreateWindowExW(0, L"STATIC", g_m.src[static_cast<size_t>(i)].c_str(),
                                   WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS | SS_CENTERIMAGE, 0, 0, 10, 10,
                                   g_m.rows, nullptr, GetModuleHandleW(nullptr), nullptr);
        rc.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", trs[static_cast<size_t>(i)].c_str(),
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, g_m.rows,
                                  reinterpret_cast<HMENU>(static_cast<UINT_PTR>(2200 + i)), GetModuleHandleW(nullptr),
                                  nullptr);
        SendMessageW(rc.label, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        SendMessageW(rc.edit, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        g_m.rowCtl.push_back(rc);
    }
    g_m.contentH = 8 + static_cast<int>(g_m.rowCtl.size()) * kRowH;
    LayoutRows();
}

LRESULT CALLBACK RowsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_VSCROLL:
    {
        int pos = g_m.scroll;
        switch (LOWORD(wParam))
        {
        case SB_LINEUP: pos -= kRowH; break;
        case SB_LINEDOWN: pos += kRowH; break;
        case SB_PAGEUP: pos -= (std::max)(kRowH, g_m.viewH - kRowH); break;
        case SB_PAGEDOWN: pos += (std::max)(kRowH, g_m.viewH - kRowH); break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: pos = HIWORD(wParam); break;
        case SB_TOP: pos = 0; break;
        case SB_BOTTOM: pos = g_m.contentH; break;
        default: break;
        }
        ScrollRowsTo(pos);
        return 0;
    }
    case WM_MOUSEWHEEL:
    {
        const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        ScrollRowsTo(g_m.scroll - delta * kRowH * 2 / WHEEL_DELTA);
        return 0;
    }
    case WM_COMMAND:
    case WM_NOTIFY:
        // 行内 EDIT 的输入通知直接交给上层窗口处理
        return SendMessageW(GetParent(hwnd), msg, wParam, lParam);
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ---------- 缓存 ---------- */

const wchar_t *kCacheSection = L"LangPackCache";

void SaveCache();

// 译文缓存按「原文语言 + 行号」存：以前只存当前语言，切换过原文语言再关闭，
// 其它语言的译文全部丢失。旧版本的 "<行号>" 键仍然兼容读取。
void StoreRowValue(int lang, int i, const std::wstring &v)
{
    wchar_t name[24] = {};
    _snwprintf_s(name, _countof(name), _TRUNCATE, L"%d_%d", lang, i);
    StorageSetString(kCacheSection, name, v);
}

std::wstring LoadRowValue(int lang, int i)
{
    wchar_t name[24] = {};
    _snwprintf_s(name, _countof(name), _TRUNCATE, L"%d_%d", lang, i);
    std::wstring v;
    StorageGetString(kCacheSection, name, &v);
    return v;
}

std::wstring LoadRowValueLegacy(int i)
{
    wchar_t name[16] = {};
    _snwprintf_s(name, _countof(name), _TRUNCATE, L"%d", i);
    std::wstring v;
    StorageGetString(kCacheSection, name, &v);
    return v;
}

void SaveCache()
{
    if (!g_m.hwnd)
        return;
    std::wstring name;
    {
        const int len = GetWindowTextLengthW(g_m.nameEdit);
        if (len > 0)
        {
            name.resize(static_cast<size_t>(len) + 1);
            GetWindowTextW(g_m.nameEdit, name.data(), len + 1);
            name.resize(static_cast<size_t>(len));
        }
    }
    std::wstring code;
    {
        const int len = GetWindowTextLengthW(g_m.codeEdit);
        if (len > 0)
        {
            code.resize(static_cast<size_t>(len) + 1);
            GetWindowTextW(g_m.codeEdit, code.data(), len + 1);
            code.resize(static_cast<size_t>(len));
        }
    }
    StorageSetString(kCacheSection, L"Name", name);
    StorageSetString(kCacheSection, L"Code", code);
    StorageSetDword(kCacheSection, L"Source", static_cast<DWORD>(g_m.srcLang));
    SaveCurrentTranslations(); // 把界面上正在编辑的这一列先落回内存表
    for (int lang = 0; lang < static_cast<int>(LangID::COUNT); ++lang)
    {
        const std::vector<std::wstring> &trs = g_m.tr[lang];
        for (int i = 0; i < static_cast<int>(trs.size()); ++i)
        {
            StoreRowValue(lang, i, trs[static_cast<size_t>(i)]);
            // 当前语言的旧键仍然写一份，老版本程序读缓存时还能用
            if (lang == g_m.srcLang)
            {
                wchar_t oldName[16] = {};
                _snwprintf_s(oldName, _countof(oldName), _TRUNCATE, L"%d", i);
                StorageSetString(kCacheSection, oldName, trs[static_cast<size_t>(i)]);
            }
        }
    }
}

bool LoadCache()
{
    std::wstring name, code;
    if (!StorageGetString(kCacheSection, L"Name", &name) || name.empty())
        return false;
    StorageGetString(kCacheSection, L"Code", &code);
    DWORD src = 0;
    if (!StorageGetDword(kCacheSection, L"Source", &src) || src >= static_cast<DWORD>(LangID::COUNT))
        src = 0;
    g_m.srcLang = static_cast<int>(src);
    SetWindowTextW(g_m.nameEdit, name.c_str());
    SetWindowTextW(g_m.codeEdit, code.c_str());
    SendMessageW(g_m.srcCombo, CB_SETCURSEL, static_cast<WPARAM>(g_m.srcLang), 0);

    const LangStrings *base = LangStringsFor(static_cast<LangID>(g_m.srcLang));
    const std::vector<std::wstring> srclist = LangStringsToVector(*base);
    // 每种原文语言的译文各读一份，保证切换过原文语言再重启也不丢
    for (int lang = 0; lang < static_cast<int>(LangID::COUNT); ++lang)
    {
        const LangStrings *srcBase = LangStringsFor(static_cast<LangID>(lang));
        if (!srcBase)
            continue;
        std::vector<std::wstring> trs = LangStringsToVector(*srcBase);
        int nonEmpty = 0;
        for (int i = 0; i < static_cast<int>(trs.size()); ++i)
        {
            std::wstring v = LoadRowValue(lang, i);
            if (v.empty() && lang == g_m.srcLang)
                v = LoadRowValueLegacy(i); // 老格式缓存只有当前语言
            trs[static_cast<size_t>(i)] = v;
            if (!v.empty())
                ++nonEmpty;
        }
        if (nonEmpty > 0 || lang == g_m.srcLang)
            g_m.tr[lang] = std::move(trs);
    }
    g_m.tr[g_m.srcLang].resize(srclist.size());
    return true;
}

/* ---------- 生成 ---------- */

std::wstring EscapeW(const std::wstring &s)
{
    std::wstring out;
    out.reserve(s.size() * 6 + 4);
    for (wchar_t c : s)
    {
        if (c == L'\\')
            out += L"\\\\";
        else if (c == L'"')
            out += L"\\\"";
        else if (c >= 0x20 && c < 0x7F)
            out.push_back(c);
        else
        {
            wchar_t buf[8] = {};
            _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"\\u%04X", static_cast<unsigned>(c & 0xFFFF));
            out += buf;
        }
    }
    return out;
}

bool GetTranslations(std::vector<std::wstring> *out)
{
    out->clear();
    for (int i = 0; i < static_cast<int>(g_m.rowCtl.size()); ++i)
    {
        std::wstring t;
        const int len = GetWindowTextLengthW(g_m.rowCtl[static_cast<size_t>(i)].edit);
        if (len > 0)
        {
            t.resize(static_cast<size_t>(len) + 1);
            GetWindowTextW(g_m.rowCtl[static_cast<size_t>(i)].edit, t.data(), len + 1);
            t.resize(static_cast<size_t>(len));
        }
        if (t.empty() && i < static_cast<int>(g_m.src.size()))
            t = g_m.src[static_cast<size_t>(i)];
        out->push_back(t);
    }
    return !out->empty();
}

bool WritePackSource(const std::wstring &path, const std::wstring &name, const std::vector<std::wstring> &strs,
                     std::wstring &err)
{
    std::wstring src;
    src += L"/* language pack generated by Qingxi Notepad */\n";
    src += L"typedef wchar_t W;\n";
    src += L"extern \"C\" __declspec(dllexport) int QNP_PluginInit() { return 1; }\n";
    src += L"extern \"C\" __declspec(dllexport) int QNP_LangPackVersion() { return ";
    {
        wchar_t buf[16] = {};
        _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%d", LangFieldCount());
        src += buf;
    }
    src += L"; }\n";
    src += L"extern \"C\" __declspec(dllexport) int QNP_LangPackCount() { return ";
    {
        wchar_t buf[16] = {};
        _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%d", static_cast<int>(strs.size()));
        src += buf;
    }
    src += L"; }\n";
    src += L"static const W g_name[] = L\"" + EscapeW(name) + L"\";\n";
    src += L"extern \"C\" __declspec(dllexport) const W *QNP_LangPackName() { return g_name; }\n";
    src += L"static const W *g_str[] = {\n";
    for (const std::wstring &s : strs)
        src += L"    L\"" + EscapeW(s) + L"\",\n";
    src += L"};\n";
    src += L"extern \"C\" __declspec(dllexport) const W *QNP_LangPackString(int i) {\n";
    src += L"    if (i < 0 || i >= (int)(sizeof(g_str) / sizeof(g_str[0]))) return L\"\";\n";
    src += L"    return g_str[i];\n";
    src += L"}\n";

    const std::string utf8 = [&]() {
        std::string o;
        for (wchar_t c : src)
            o.push_back(static_cast<char>(c)); // 生成内容是纯 ASCII（非 ASCII 已转 \uXXXX）
        return o;
    }();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
        err = L"无法写入临时源文件：" + path;
        return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(h, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    CloseHandle(h);
    if (!ok || written != utf8.size())
    {
        err = L"写入临时源文件失败。";
        return false;
    }
    return true;
}

struct CppBuilder
{
    std::wstring exe;
    bool msvc = false;
};

std::wstring LowerLeafOf(const std::wstring &path)
{
    const size_t slash = path.find_last_of(L"\\/");
    std::wstring leaf = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
    for (wchar_t &c : leaf)
        c = static_cast<wchar_t>(towlower(c));
    return leaf;
}

std::wstring DirOfPath(const std::wstring &path)
{
    const size_t slash = path.find_last_of(L"\\/");
    return (slash == std::wstring::npos) ? std::wstring() : path.substr(0, slash);
}

bool FileExistsAt(const std::wstring &p)
{
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool FindCppBuilder(CppBuilder &b)
{
    std::wstring exe, ver;
    if (ToolchainDetectMsvc(exe, ver) && FileExistsAt(exe))
    {
        b.exe = exe;
        b.msvc = true;
        return true;
    }
    for (const ToolchainEntry &e : ToolchainScan())
    {
        if (e.lang != L"cpp" || e.exe.empty() || !FileExistsAt(e.exe))
            continue;
        const std::wstring leaf = LowerLeafOf(e.exe);
        if (leaf.find(L"g++") != std::wstring::npos || leaf.find(L"clang++") != std::wstring::npos ||
            leaf.find(L"clang-cl") != std::wstring::npos)
        {
            b.exe = e.exe;
            b.msvc = (leaf.find(L"clang-cl") != std::wstring::npos);
            return true;
        }
    }
    return false;
}

std::wstring Quote(const std::wstring &s)
{
    return L"\"" + s + L"\"";
}

bool RunCompiler(const CppBuilder &b, const std::wstring &cpp, const std::wstring &dll, const std::wstring &log,
                 std::wstring &out)
{
    std::wstring args;
    if (b.msvc)
        args = L"/nologo /utf-8 /EHsc /O2 /MT /LD /Fe:" + Quote(dll) + L" " + Quote(cpp);
    else
        args = L"-std=c++17 -O2 -shared -static -o " + Quote(dll) + L" " + Quote(cpp);

    std::wstring head;
    if (b.msvc)
    {
        std::wstring dir = DirOfPath(b.exe);
        std::wstring vcvars;
        for (int i = 0; i < 9 && !dir.empty(); ++i)
        {
            const std::wstring probe = dir + L"\\VC\\Auxiliary\\Build\\vcvars64.bat";
            if (FileExistsAt(probe))
            {
                vcvars = probe;
                break;
            }
            dir = DirOfPath(dir);
        }
        if (!vcvars.empty())
            head = L"call " + Quote(vcvars) + L" >nul && ";
    }
    const std::wstring cmd = L"cmd.exe /c \"" + head + Quote(b.exe) + L" " + args + L" > " + Quote(log) + L" 2>&1\"";

    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(0);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    const BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                   &si, &pi);
    if (!ok)
    {
        out = L"无法启动编译器进程（错误 " + std::to_wstring(GetLastError()) + L"）";
        return false;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    HANDLE h = CreateFileW(log.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (h != INVALID_HANDLE_VALUE)
    {
        LARGE_INTEGER sz = {};
        GetFileSizeEx(h, &sz);
        std::string text(static_cast<size_t>(sz.QuadPart), '\0');
        DWORD got = 0;
        ReadFile(h, text.data(), static_cast<DWORD>(text.size()), &got, nullptr);
        text.resize(got);
        CloseHandle(h);
        // cl / g++ 的输出是 ANSI 代码页，按 ACP 转成宽字符
        const int wlen = MultiByteToWideChar(CP_ACP, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        if (wlen > 0)
        {
            std::wstring wide(static_cast<size_t>(wlen), L'\0');
            MultiByteToWideChar(CP_ACP, 0, text.data(), static_cast<int>(text.size()), wide.data(), wlen);
            out = wide;
        }
        if (out.size() > 1400)
            out = out.substr(out.size() - 1400);
    }
    return code == 0 && FileExistsAt(dll);
}

void EnsureDir(const std::wstring &dir)
{
    CreateDirectoryW(dir.c_str(), nullptr);
}

std::wstring DataDir()
{
    return StorageDataRoot();
}

std::wstring PluginsDir()
{
    return StorageExeDir() + L"\\plugins";
}

void MakerGenerate(HWND hwnd)
{
    std::wstring name;
    {
        const int len = GetWindowTextLengthW(g_m.nameEdit);
        if (len > 0)
        {
            name.resize(static_cast<size_t>(len) + 1);
            GetWindowTextW(g_m.nameEdit, name.data(), len + 1);
            name.resize(static_cast<size_t>(len));
        }
    }
    if (name.empty())
    {
        MessageBoxW(hwnd, UiZh() ? L"请先填写语言包名称。" : L"Please enter a language pack name.",
                    UiZh() ? L"语言包" : L"Language pack", MB_OK | MB_ICONWARNING);
        return;
    }
    std::wstring code;
    {
        const int len = GetWindowTextLengthW(g_m.codeEdit);
        if (len > 0)
        {
            code.resize(static_cast<size_t>(len) + 1);
            GetWindowTextW(g_m.codeEdit, code.data(), len + 1);
            code.resize(static_cast<size_t>(len));
        }
    }
    code = SanitizeCode(code);

    std::vector<std::wstring> strs;
    if (!GetTranslations(&strs))
        return;
    SaveCache();

    CppBuilder b;
    if (!FindCppBuilder(b))
    {
        const int r = MessageBoxW(hwnd,
                                  UiZh() ? L"没有检测到 C++ 编译器。\n\n本次填写的译文已缓存，"
                                           L"请先下载 C++ 编译器（编译 → 编译环境 → C++ → MSVC / MinGW-w64），"
                                           L"下载完再点一次“生成 DLL 插件”即可继续。\n\n现在就打开编译环境吗？"
                                         : L"No C++ compiler found.\n\nYour translations are cached. Download a C++ "
                                           L"toolchain (Build -> Compilers -> C++), then press Generate again.\n\n"
                                           L"Open the compiler manager now?",
                                  UiZh() ? L"缺少 C++ 编译器" : L"C++ compiler missing",
                                  MB_YESNO | MB_ICONQUESTION);
        if (r == IDYES)
        {
            ShowToolchainWindow(hwnd);
            if (FindCppBuilder(b))
            {
                // 下载完继续走生成流程
            }
            else
            {
                MessageBoxW(hwnd, UiZh() ? L"还没有可用的 C++ 编译器，译文已缓存，下载后重新点生成即可。" : L"Still no C++ compiler. Translations are cached.",
                            UiZh() ? L"语言包" : L"Language pack", MB_OK | MB_ICONINFORMATION);
                return;
            }
        }
        else
        {
            return;
        }
    }

    const std::wstring packRoot = DataDir() + L"\\langpack\\" + code;
    EnsureDir(DataDir() + L"\\langpack");
    EnsureDir(packRoot);
    const std::wstring cpp = packRoot + L"\\pack.cpp";
    const std::wstring log = packRoot + L"\\build.log";
    const std::wstring tempDll = packRoot + L"\\qnp_lang_" + code + L".dll";
    EnsureDir(PluginsDir());
    const std::wstring finalDll = PluginsDir() + L"\\qnp_lang_" + code + L".dll";

    std::wstring err;
    if (!WritePackSource(cpp, name, strs, err))
    {
        MessageBoxW(hwnd, err.c_str(), UiZh() ? L"语言包" : L"Language pack", MB_OK | MB_ICONERROR);
        return;
    }

    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    std::wstring out;
    const bool ok = RunCompiler(b, cpp, tempDll, log, out);
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));

    if (!ok)
    {
        std::wstring msg = UiZh() ? L"编译失败。生成的源码和日志在这里：\n" + packRoot + L"\n\n" + out
                                  : L"Build failed. Source and log:\n" + packRoot + L"\n\n" + out;
        MessageBoxW(hwnd, msg.c_str(), UiZh() ? L"语言包" : L"Language pack", MB_OK | MB_ICONERROR);
        return;
    }
    DeleteFileW(finalDll.c_str());
    if (!MoveFileW(tempDll.c_str(), finalDll.c_str()))
    {
        CopyFileW(tempDll.c_str(), finalDll.c_str(), FALSE);
    }
    if (!FileExistsAt(finalDll))
    {
        MessageBoxW(hwnd, UiZh() ? L"编译成功但没能把 DLL 放进 plugins 文件夹。" : L"Build succeeded but the DLL could not be moved to plugins.",
                    UiZh() ? L"语言包" : L"Language pack", MB_OK | MB_ICONERROR);
        return;
    }
    const std::wstring done = (UiZh() ? L"已生成语言包插件：\n" : L"Language pack plugin generated:\n") + finalDll +
                              (UiZh() ? L"\n\n重启程序后，在「语言」菜单里选择它。" : L"\n\nRestart and pick it in the Language menu.");
    MessageBoxW(hwnd, done.c_str(), UiZh() ? L"生成完成" : L"Done", MB_OK | MB_ICONINFORMATION);
}

LRESULT CALLBACK MakerProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        g_m.hwnd = hwnd;
        HINSTANCE inst = GetModuleHandleW(nullptr);

        CreateWindowExW(0, L"STATIC", UiZh() ? L"语言包名称：" : L"Pack name:", WS_CHILD | WS_VISIBLE | SS_LEFT,
                        12, 12, 96, 20, hwnd, nullptr, inst, nullptr);
        g_m.nameEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"我的语言包",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 108, 10, 220, 24, hwnd,
                                       reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_LP_NAME_EDIT)), inst, nullptr);
        CreateWindowExW(0, L"STATIC", UiZh() ? L"代码：" : L"Code:", WS_CHILD | WS_VISIBLE | SS_LEFT, 344, 12, 48,
                        20, hwnd, nullptr, inst, nullptr);
        g_m.codeEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"xx",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 392, 10, 72, 24, hwnd,
                                       reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_LP_CODE_EDIT)), inst, nullptr);
        CreateWindowExW(0, L"STATIC", UiZh() ? L"原文语言：" : L"Source language:", WS_CHILD | WS_VISIBLE | SS_LEFT,
                        480, 12, 84, 20, hwnd, nullptr, inst, nullptr);
        g_m.srcCombo = CreateWindowExW(0, WC_COMBOBOXW, nullptr,
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                                       566, 10, 180, 200, hwnd,
                                       reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_LP_SRCLANG)), inst, nullptr);

        static const wchar_t *kNames[] = {L"English", L"日本語", L"简体中文", L"Русский", L"Español", L"繁體中文",
                                          L"한국어", L"Français", L"Deutsch", L"Português", L"العربية", L"हिन्दी",
                                          L"Italiano", L"Nederlands", L"Türkçe"};
        for (const wchar_t *n : kNames)
            SendMessageW(g_m.srcCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(n));

        CreateWindowExW(0, L"BUTTON", UiZh() ? L"生成 DLL 插件" : L"Generate DLL plugin",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 12, 46, 156, 28, hwnd,
                        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_LP_GEN)), inst, nullptr);
        CreateWindowExW(0, L"BUTTON", UiZh() ? L"关闭" : L"Close",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 178, 46, 88, 28, hwnd,
                        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_LP_CLOSE)), inst, nullptr);
        g_m.hint = CreateWindowExW(0, L"STATIC",
                                   UiZh() ? L"左边是原文，右边填译文；留空表示沿用原文。译文会自动缓存。"
                                          : L"Source on the left, translation on the right; empty = keep source.",
                                   WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS, 276, 52, 500, 20, hwnd, nullptr,
                                   inst, nullptr);

        g_m.rows = CreateWindowExW(WS_EX_CLIENTEDGE, L"QnpLangPackRows", nullptr,
                                   WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN, 12, 82, 10, 10, hwnd,
                                   reinterpret_cast<HMENU>(static_cast<UINT_PTR>(IDC_LP_ROWSPANE)), inst, nullptr);

        const HFONT f = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        EnumChildWindows(hwnd, [](HWND child, LPARAM lp) -> BOOL {
            SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
            return TRUE;
        }, reinterpret_cast<LPARAM>(f));

        if (!LoadCache())
            SendMessageW(g_m.srcCombo, CB_SETCURSEL, 0, 0);
        g_m.srcLang = static_cast<int>(SendMessageW(g_m.srcCombo, CB_GETCURSEL, 0, 0));
        if (g_m.srcLang < 0)
            g_m.srcLang = 0;
        RebuildRows();
        return 0;
    }
    case WM_SIZE:
    {
        RECT rc = {};
        GetClientRect(hwnd, &rc);
        if (g_m.rows)
            MoveWindow(g_m.rows, 12, 82, static_cast<int>(rc.right) - 24,
                       (std::max)(80, static_cast<int>(rc.bottom) - 94), TRUE);
        LayoutRows();
        return 0;
    }
    case WM_COMMAND:
    {
        const WORD id = LOWORD(wParam);
        const WORD code = HIWORD(wParam);
        if (id == IDC_LP_SRCLANG && code == CBN_SELCHANGE)
        {
            const int sel = static_cast<int>(SendMessageW(g_m.srcCombo, CB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel != g_m.srcLang)
            {
                SaveCurrentTranslations();
                g_m.srcLang = sel;
                RebuildRows();
            }
            return 0;
        }
        if (id == IDC_LP_GEN)
        {
            MakerGenerate(hwnd);
            return 0;
        }
        if (id == IDC_LP_CLOSE)
        {
            SendMessageW(hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        SaveCache();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_m.hwnd = nullptr;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RegisterMakerClasses()
{
    if (g_makerRegistered)
        return;
    g_makerRegistered = true;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MakerProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"QnpLangPackMaker";
    RegisterClassExW(&wc);

    WNDCLASSEXW rc = {};
    rc.cbSize = sizeof(rc);
    rc.style = CS_HREDRAW | CS_VREDRAW;
    rc.lpfnWndProc = RowsProc;
    rc.hInstance = GetModuleHandleW(nullptr);
    rc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    rc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    rc.lpszClassName = L"QnpLangPackRows";
    RegisterClassExW(&rc);
}
} // namespace

/* ================= 对外接口 ================= */

void LangPackRegister(HMODULE mod, const std::wstring &file)
{
    if (!mod)
        return;
    typedef int (*VerFn)();
    typedef int (*CountFn)();
    typedef const wchar_t *(*NameFn)();
    typedef const wchar_t *(*StrFn)(int);
    VerFn ver = reinterpret_cast<VerFn>(GetProcAddress(mod, "QNP_LangPackVersion"));
    CountFn count = reinterpret_cast<CountFn>(GetProcAddress(mod, "QNP_LangPackCount"));
    NameFn name = reinterpret_cast<NameFn>(GetProcAddress(mod, "QNP_LangPackName"));
    StrFn str = reinterpret_cast<StrFn>(GetProcAddress(mod, "QNP_LangPackString"));
    if (!ver || !count || !name || !str)
        return;
    int expected = LangFieldCount();
    const int verVal = ver();
    if (verVal != expected)
        return;
    const int cnt = count();
    if (cnt < expected)
        return;

    PackEntry p;
    p.file = file;
    p.mod = mod;
    const wchar_t *n = name();
    p.name = (n && *n) ? n : file;
    p.strings.resize(static_cast<size_t>(expected));
    for (int i = 0; i < expected; ++i)
    {
        const wchar_t *s = str(i);
        if (s)
            p.strings[static_cast<size_t>(i)] = s;
    }
    for (size_t i = g_packs.size(); i > 0; --i)
    {
        if (g_packs[i - 1].mod == mod)
            g_packs.erase(g_packs.begin() + static_cast<long long>(i - 1));
    }
    g_packs.push_back(p);
}

void LangPackUnregister(HMODULE mod)
{
    if (!mod)
        return;
    for (size_t i = g_packs.size(); i > 0; --i)
    {
        if (g_packs[i - 1].mod == mod)
            g_packs.erase(g_packs.begin() + static_cast<long long>(i - 1));
    }
}

int LangPackCount()
{
    return static_cast<int>(g_packs.size());
}

std::wstring LangPackName(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(g_packs.size()))
        return std::wstring();
    return g_packs[static_cast<size_t>(idx)].name;
}

bool LangPackApply(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(g_packs.size()))
        return false;
    const PackEntry &p = g_packs[static_cast<size_t>(idx)];
    if (!LangStringsFromVector(p.strings, &g_packCopy))
        return false;
    SetLanguageExternal(&g_packCopy);
    g_activeName = p.name;
    LangPackSaveChoice(p.name);
    return true;
}

bool LangPackActiveIs(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(g_packs.size()))
        return false;
    return g_packs[static_cast<size_t>(idx)].name == g_activeName && LanguageIsPack();
}

bool LangPackApplySaved()
{
    const std::wstring want = ReadPackChoice();
    if (want.empty())
        return false;
    for (size_t i = 0; i < g_packs.size(); ++i)
    {
        if (g_packs[i].name == want)
            return LangPackApply(static_cast<int>(i));
    }
    return false;
}

void LangPackSaveChoice(const std::wstring &name)
{
    StorageSetString(kLangSection, kPackValue, name);
}

void LangPackClearChoice()
{
    StorageSetString(kLangSection, kPackValue, L"");
    g_activeName.clear();
}

void LangPackUpdateMenu(HMENU langMenu)
{
    if (!langMenu)
        return;
    RemovePackMenuItems(langMenu);
    for (int i = 0; i < static_cast<int>(g_packs.size()); ++i)
    {
        UINT flags = MF_STRING;
        if (LangPackActiveIs(i))
            flags |= MF_CHECKED;
        AppendMenuW(langMenu, flags, static_cast<UINT>(LANGPACK_CMD_BASE + i),
                    (L"◆ " + g_packs[static_cast<size_t>(i)].name).c_str());
    }
}

bool LangPackHandleCommand(UINT cmd)
{
    if (cmd < static_cast<UINT>(LANGPACK_CMD_BASE) || cmd >= static_cast<UINT>(LANGPACK_CMD_LAST))
        return false;
    const int idx = static_cast<int>(cmd) - LANGPACK_CMD_BASE;
    if (idx < static_cast<int>(g_packs.size()))
        LangPackApply(idx);
    return true;
}

void ShowLangPackMaker(HWND owner)
{
    if (g_m.hwnd && IsWindow(g_m.hwnd))
    {
        SetForegroundWindow(g_m.hwnd);
        return;
    }
    RegisterMakerClasses();
    const int dw = 960;
    const int dh = 640;
    RECT prc = {};
    if (owner)
        GetWindowRect(owner, &prc);
    const int x = prc.left + ((prc.right - prc.left) - dw) / 2;
    const int y = prc.top + ((prc.bottom - prc.top) - dh) / 2;
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"QnpLangPackMaker",
                                UiZh() ? L"语言包插件制作" : L"Language pack maker",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, dw, dh, owner, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!hwnd)
        return;
    const BOOL wasEnabled = owner ? EnableWindow(owner, FALSE) : TRUE;
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg = {};
    while (IsWindow(hwnd) && GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (owner)
        EnableWindow(owner, wasEnabled);
    if (owner)
        SetForegroundWindow(owner);
}
