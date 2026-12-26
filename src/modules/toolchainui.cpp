/*
  「编译环境」对话框：列出 ./cp 下已安装的编译器，按需拉取各语言的最新发行版，
  指定某个编译器为当前语言的编译命令，或者手动指定任意编译器 exe。
*/

#include "toolchainui.h"
#include "toolchains.h"
#include "compiler.h"
#include "textfit.h"

#include <windows.h>
#include <shlobj.h>
#include <commdlg.h>
#include <string>
#include <vector>

#define IDC_TC_ROOT 6001
#define IDC_TC_ROOT_BTN 6002
#define IDC_TC_OPEN 6003
#define IDC_TC_LANG 6004
#define IDC_TC_VENDOR 6005
#define IDC_TC_FETCH 6006
#define IDC_TC_LIST 6007
#define IDC_TC_APPLY 6008
#define IDC_TC_DELETE 6009
#define IDC_TC_CUSTOM 6010
#define IDC_TC_REFRESH 6011
#define IDC_TC_STATUS 6012
#define IDC_TC_BAR 6013
#define IDC_TC_PICKEXE 6014
#define IDC_TC_SPECIFY 6015
#define IDC_TC_CMD 6016

#define WM_TC_PROGRESS (WM_APP + 20)
#define WM_TC_DONE (WM_APP + 21)

static const wchar_t *kTcClass = L"QingxiToolchainDlg";

static HWND g_tcDlg = nullptr;
static HWND g_tcRoot = nullptr;
static HWND g_tcLang = nullptr;
static HWND g_tcVendor = nullptr;
static HWND g_tcList = nullptr;
static HWND g_tcStatus = nullptr;
static HWND g_tcBar = nullptr;
static std::vector<ToolchainEntry> g_tcEntries;
static std::vector<std::wstring> g_tcLangs;
static std::wstring g_tcActiveLang;

struct TcJob
{
    HWND hwnd;
    std::wstring lang;
    std::wstring vendor;
};

struct TcProgressMsg
{
    int percent;
    std::wstring stage;
};

static void SetStatus(const std::wstring &text)
{
    if (g_tcStatus)
        SetWindowTextW(g_tcStatus, text.c_str());
}

// 进度条：percent<0 表示总长度未知，改成来回滚动的跑马灯
static void SetBar(int percent)
{
    if (!g_tcBar)
        return;
    if (percent < 0)
    {
        SendMessageW(g_tcBar, PBM_SETMARQUEE, TRUE, 40);
        return;
    }
    SendMessageW(g_tcBar, PBM_SETMARQUEE, FALSE, 0);
    SendMessageW(g_tcBar, PBM_SETPOS, static_cast<WPARAM>(percent), 0);
}

static void EnableButtons(BOOL on)
{
    HWND ids[] = {GetDlgItem(g_tcDlg, IDC_TC_FETCH), GetDlgItem(g_tcDlg, IDC_TC_DELETE),
                  GetDlgItem(g_tcDlg, IDC_TC_APPLY), GetDlgItem(g_tcDlg, IDC_TC_CUSTOM),
                  GetDlgItem(g_tcDlg, IDC_TC_PICKEXE), GetDlgItem(g_tcDlg, IDC_TC_SPECIFY),
                  GetDlgItem(g_tcDlg, IDC_TC_ROOT_BTN), GetDlgItem(g_tcDlg, IDC_TC_REFRESH),
                  GetDlgItem(g_tcDlg, IDC_TC_LANG), GetDlgItem(g_tcDlg, IDC_TC_VENDOR)};
    for (HWND h : ids)
        if (h)
            EnableWindow(h, on);
}

static void RefreshList()
{
    g_tcEntries = ToolchainScan();
    SendMessageW(g_tcList, LB_RESETCONTENT, 0, 0);
    for (const ToolchainEntry &e : g_tcEntries)
    {
        std::wstring line = e.lang;
        line += L"  ·  ";
        line += e.vendor;
        if (!e.version.empty())
        {
            line += L"  ·  ";
            line += e.version;
        }
        else
        {
            // 手动指定的编译器没有版本号，直接显示所在目录，方便认出来
            line += L"  ·  ";
            line += e.root;
        }
        if (e.exe.empty())
        {
            line += L"  ·  （未找到编译器）";
        }
        else
        {
            const size_t slash = e.exe.find_last_of(L"\\/");
            line += L"  ·  ";
            line += (slash == std::wstring::npos) ? e.exe : e.exe.substr(slash + 1);
        }
        SendMessageW(g_tcList, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line.c_str()));
    }
    if (!g_tcEntries.empty())
        SendMessageW(g_tcList, LB_SETCURSEL, 0, 0);
    std::wstring info = L"已安装 " + std::to_wstring(g_tcEntries.size()) + L" 个编译器";
    SetStatus(info);
}

static int SelectedEntry()
{
    const int sel = static_cast<int>(SendMessageW(g_tcList, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(g_tcEntries.size()))
        return -1;
    return sel;
}

static void FillVendors()
{
    if (!g_tcVendor || !g_tcLang)
        return;
    const int idx = static_cast<int>(SendMessageW(g_tcLang, CB_GETCURSEL, 0, 0));
    SendMessageW(g_tcVendor, CB_RESETCONTENT, 0, 0);
    if (idx < 0 || idx >= static_cast<int>(g_tcLangs.size()))
        return;
    const std::wstring lang = g_tcLangs[static_cast<size_t>(idx)];
    const std::vector<ToolVendor> all = ToolchainVendorList();
    int n = 0;
    for (const ToolVendor &v : all)
    {
        if (v.lang != lang)
            continue;
        SendMessageW(g_tcVendor, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(v.vendor.c_str()));
        ++n;
    }
    if (n > 0)
        SendMessageW(g_tcVendor, CB_SETCURSEL, 0, 0);
}

static std::string WideToUtf8(const std::wstring &s)
{
    if (s.empty())
        return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0,
                                      nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n, nullptr,
                        nullptr);
    return out;
}

static std::wstring Utf8ToWide(const std::string &s)
{
    if (s.empty())
        return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

// ---- 提权拉取 ---------------------------------------------------------
// 目标目录写不进去（比如装在 C:\Program Files）时，用 runas 再拉一个自己，
// 那个进程只做下载解压，把结果写进一个临时文件，这边等它结束再读。

struct ElevJob
{
    HWND hwnd;
    HANDLE proc;
    std::wstring resultFile;
};

static DWORD WINAPI ElevWaitThread(LPVOID param)
{
    ElevJob *job = static_cast<ElevJob *>(param);
    WaitForSingleObject(job->proc, INFINITE);
    CloseHandle(job->proc);

    std::wstring err;
    bool ok = false;
    HANDLE h = CreateFileW(job->resultFile.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE)
    {
        LARGE_INTEGER size = {};
        GetFileSizeEx(h, &size);
        std::string buf(static_cast<size_t>(size.QuadPart), '\0');
        DWORD got = 0;
        if (size.QuadPart > 0 && ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr))
            buf.resize(got);
        CloseHandle(h);
        const size_t nl = buf.find('\n');
        if (nl != std::string::npos)
        {
            ok = buf[0] == '1';
            err = Utf8ToWide(buf.substr(nl + 1));
            while (!err.empty() && (err.back() == L'\n' || err.back() == L'\r'))
                err.pop_back();
        }
        else
        {
            err = L"提权进程没有回报结果。";
        }
    }
    else
    {
        err = L"提权进程被取消或没有留下结果。";
    }
    DeleteFileW(job->resultFile.c_str());

    std::wstring *payload = new std::wstring(ok ? L"" : err);
    if (!PostMessageW(job->hwnd, WM_TC_DONE, ok ? 1 : 0, reinterpret_cast<LPARAM>(payload)))
        delete payload;
    delete job;
    return 0;
}

static void StartElevatedFetch(const std::wstring &lang, const std::wstring &vendor,
                               const std::wstring &root)
{
    wchar_t exe[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, exe, sizeof(exe) / sizeof(exe[0]));
    wchar_t tempDir[MAX_PATH * 2] = {};
    GetTempPathW(sizeof(tempDir) / sizeof(tempDir[0]), tempDir);
    const std::wstring resultFile = std::wstring(tempDir) + L"qingxi_tc_" +
                                    std::to_wstring(GetCurrentProcessId()) + L"_" +
                                    std::to_wstring(GetTickCount64()) + L".res";
    const std::wstring args = L"\"" + std::wstring(exe) + L"\" --tc-fetch-elevated \"" + lang +
                              L"\" \"" + vendor + L"\" \"" + resultFile + L"\"";

    SHELLEXECUTEINFOW sei = {};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = L"runas";
    sei.lpFile = exe;
    sei.lpParameters = args.c_str() + wcslen(exe) + 3; // 跳过 "<exe> "
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei) || !sei.hProcess)
    {
        const DWORD e = GetLastError();
        EnableButtons(TRUE);
        SetBar(0);
        std::wstring msg = L"写入 " + root + L" 需要管理员权限，但提权没有成功。";
        if (e == ERROR_CANCELLED)
            msg += L"\n\n你取消了管理员授权。可以在「更改…」里把编译器目录换到别的可写位置。";
        else
            msg += L"\n\n错误码：" + std::to_wstring(e);
        SetStatus(L"需要管理员权限。");
        MessageBoxW(g_tcDlg, msg.c_str(), L"需要管理员权限", MB_OK | MB_ICONWARNING);
        return;
    }

    ElevJob *job = new ElevJob();
    job->hwnd = g_tcDlg;
    job->proc = sei.hProcess;
    job->resultFile = resultFile;
    HANDLE t = CreateThread(nullptr, 0, ElevWaitThread, job, 0, nullptr);
    if (t)
        CloseHandle(t);
    else
    {
        delete job;
        CloseHandle(sei.hProcess);
        EnableButtons(TRUE);
        SetStatus(L"无法创建提权等待线程。");
    }
}

static DWORD WINAPI FetchThread(LPVOID param)
{
    TcJob *job = static_cast<TcJob *>(param);

    struct Ctx
    {
        HWND hwnd;
    } ctx{job->hwnd};

    auto progress = [](void *raw, int percent, const std::wstring &stage) {
        Ctx *c = static_cast<Ctx *>(raw);
        TcProgressMsg *m = new TcProgressMsg();
        m->percent = percent;
        m->stage = stage;
        if (!PostMessageW(c->hwnd, WM_TC_PROGRESS, 0, reinterpret_cast<LPARAM>(m)))
            delete m;
    };

    ToolchainEntry entry;
    std::wstring err;
    const bool ok = ToolchainFetch(job->lang, job->vendor, entry, err, progress, &ctx);

    std::wstring *payload = new std::wstring(ok ? L"" : err);
    if (!PostMessageW(job->hwnd, WM_TC_DONE, ok ? 1 : 0, reinterpret_cast<LPARAM>(payload)))
        delete payload;
    delete job;
    return 0;
}

static void DoFetch()
{
    const int li = static_cast<int>(SendMessageW(g_tcLang, CB_GETCURSEL, 0, 0));
    const int vi = static_cast<int>(SendMessageW(g_tcVendor, CB_GETCURSEL, 0, 0));
    if (li < 0 || li >= static_cast<int>(g_tcLangs.size()) || vi < 0)
    {
        MessageBoxW(g_tcDlg, L"请先选择语言和发行方。", L"编译环境", MB_OK | MB_ICONINFORMATION);
        return;
    }
    wchar_t vendorBuf[128] = {};
    SendMessageW(g_tcVendor, CB_GETLBTEXT, static_cast<WPARAM>(vi), reinterpret_cast<LPARAM>(vendorBuf));

    TcJob *job = new TcJob();
    job->hwnd = g_tcDlg;
    job->lang = g_tcLangs[static_cast<size_t>(li)];
    job->vendor = vendorBuf;

    EnableButtons(FALSE);
    SetStatus(L"正在查询 " + ToolchainLanguageName(job->lang) + L" / " + job->vendor + L" 的最新版本…");
    SetBar(-1);

    // 装在 C:\Program Files 这类位置时普通权限写不进去，直接申请管理员权限重来一遍
    const std::wstring root = ToolchainRoot();
    std::wstring werr;
    if (!ToolchainDirWritable(root, werr))
    {
        SetStatus(L"目录不可写，正在申请管理员权限…");
        const std::wstring lang = job->lang;
        const std::wstring vendor = job->vendor;
        delete job;
        StartElevatedFetch(lang, vendor, root);
        return;
    }

    HANDLE h = CreateThread(nullptr, 0, FetchThread, job, 0, nullptr);
    if (!h)
    {
        delete job;
        EnableButtons(TRUE);
        SetStatus(L"无法创建下载线程。");
        SetBar(0);
        return;
    }
    CloseHandle(h);
}

static void DoApply()
{
    const int sel = SelectedEntry();
    if (sel < 0)
    {
        MessageBoxW(g_tcDlg, L"请先在列表里选中一个编译器。", L"编译环境", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const ToolchainEntry &e = g_tcEntries[static_cast<size_t>(sel)];
    if (e.exe.empty())
    {
        MessageBoxW(g_tcDlg, L"这个目录里没有找到该语言的编译器可执行文件。", L"编译环境",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    const std::wstring cmd = ToolchainCommandFor(e.lang, e.exe);
    if (cmd.empty())
    {
        MessageBoxW(g_tcDlg, L"该语言还没有内置的命令模板，请用「自定义…」自己填命令。",
                    L"编译环境", MB_OK | MB_ICONINFORMATION);
        return;
    }
    SetCompilerCommand(e.lang, cmd);
    std::wstring msg = L"已把 " + ToolchainLanguageName(e.lang) + L" 的编译命令设为：\n\n" + cmd;
    MessageBoxW(g_tcDlg, msg.c_str(), L"编译环境", MB_OK | MB_ICONINFORMATION);
}

static void DoDelete()
{
    const int sel = SelectedEntry();
    if (sel < 0)
    {
        MessageBoxW(g_tcDlg, L"请先在列表里选中要删除的编译器。", L"编译环境", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const ToolchainEntry e = g_tcEntries[static_cast<size_t>(sel)];
    if (ToolchainIsCustomRoot(e.root))
    {
        // 手动指定的编译器是用户自己的目录，只从列表移除，绝不删盘
        std::wstring msg = L"这个编译器是手动指定的：\n\n" + e.root +
                           L"\n\n只把它从列表里移除（不会删除磁盘上的目录），继续吗？";
        if (MessageBoxW(g_tcDlg, msg.c_str(), L"从列表移除", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        ToolchainRemoveCustom(e.root);
        RefreshList();
        SetStatus(L"已从列表移除：" + e.root);
        return;
    }
    std::wstring msg = L"确定删除下面这个编译器吗？\n\n" + e.root + L"\n\n整个目录会被移除，不能撤销。";
    if (MessageBoxW(g_tcDlg, msg.c_str(), L"删除编译器", MB_YESNO | MB_ICONWARNING) != IDYES)
        return;

    std::wstring err;
    if (!ToolchainDelete(e.root, err))
    {
        MessageBoxW(g_tcDlg, err.c_str(), L"删除失败", MB_OK | MB_ICONERROR);
        return;
    }
    // 被删掉的正是当前命令指向的编译器时，把命令恢复成默认值
    std::wstring saved = CompilerCommandFor(e.lang);
    if (!saved.empty() && saved.find(e.root) != std::wstring::npos)
        SetCompilerCommand(e.lang, L"");
    RefreshList();
    SetStatus(L"已删除：" + e.root);
}

// 取文件所在目录（不带结尾斜杠）
static std::wstring DirOfFile(const std::wstring &path)
{
    const size_t slash = path.find_last_of(L"\\/");
    std::wstring dir = (slash == std::wstring::npos) ? std::wstring() : path.substr(0, slash);
    while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/'))
        dir.pop_back();
    return dir;
}

// 把某个 exe 落成该语言的编译命令：extraArgs 是用户额外写在 exe 后面的参数。
static void ApplyExeAsCompiler(const std::wstring &lang, const std::wstring &exePath,
                               const std::wstring &extraArgs = L"")
{
    std::wstring cmd = ToolchainCommandFor(lang, exePath);
    if (cmd.empty())
    {
        MessageBoxW(g_tcDlg,
                    L"该语言还没有内置的命令模板，请到菜单 编译 → 编译器命令设置… 里自己写整条命令。",
                    L"编译环境", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!extraArgs.empty())
    {
        const std::wstring quoted = L"\"" + exePath + L"\"";
        const size_t at = cmd.find(quoted);
        if (at != std::wstring::npos)
            cmd.insert(at + quoted.size(), L" " + extraArgs);
    }
    SetCompilerCommand(lang, cmd);
    // 手动选中的编译器目录也记进列表，下次打开「编译环境」时直接能看到、能复用
    ToolchainAddCustom(lang, DirOfFile(exePath), exePath);
    RefreshList();
    const std::wstring msg = L"已把 " + ToolchainLanguageName(lang) + L" 的编译命令设为：\n\n" + cmd +
                             L"\n\n该编译器所在目录已加入列表。";
    MessageBoxW(g_tcDlg, msg.c_str(), L"编译环境", MB_OK | MB_ICONINFORMATION);
}

// 把「可执行文件 + 可选参数」拆开：带引号的取引号内，否则取第一个空格前。
static void SplitExeAndArgs(const std::wstring &line, std::wstring &exe, std::wstring &args)
{
    size_t a = 0;
    while (a < line.size() && line[a] == L' ')
        ++a;
    if (a < line.size() && line[a] == L'"')
    {
        const size_t b = line.find(L'"', a + 1);
        if (b == std::wstring::npos)
        {
            exe = line.substr(a + 1);
            args.clear();
            return;
        }
        exe = line.substr(a + 1, b - a - 1);
        args = line.substr(b + 1);
    }
    else
    {
        const size_t sp = line.find(L' ', a);
        exe = line.substr(a, (sp == std::wstring::npos ? line.size() : sp) - a);
        args = (sp == std::wstring::npos) ? std::wstring() : line.substr(sp + 1);
    }
    size_t s = 0;
    while (s < args.size() && args[s] == L' ')
        ++s;
    args = args.substr(s);
}

static std::wstring Trimmed(const std::wstring &s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t'))
        ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t'))
        --b;
    return s.substr(a, b - a);
}

// 从已有命令里取出 exe，预填到「指定编译器」对话框
static std::wstring CurrentExeOf(const std::wstring &lang)
{
    std::wstring exe, args;
    SplitExeAndArgs(CompilerCommandFor(lang), exe, args);
    return exe;
}

// 可编辑的路径输入框（带「浏览…」），用于「指定编译器」。
struct PathPrompt
{
    HWND dlg = nullptr;
    HWND edit = nullptr;
    std::wstring value;
    bool ok = false;
};

static LRESULT CALLBACK PathPromptProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    PathPrompt *pp = reinterpret_cast<PathPrompt *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg)
    {
    case WM_CREATE:
    {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        pp = static_cast<PathPrompt *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pp));
        pp->dlg = hwnd;
        HFONT hFont = UiFont();
        const std::wstring hint = L"编译器可执行文件（可以直接粘贴路径，也可以只写 exe 名让系统在 PATH 里找）";
        int hintW = FitLabelWidth(hFont, hint, 8);
        if (hintW < 470)
            hintW = 470;
        const int contentW = hintW;
        CreateWindowExW(0, L"STATIC", hint.c_str(),
                        WS_CHILD | WS_VISIBLE, 14, 14, contentW, 18, hwnd, nullptr, nullptr, nullptr);
        pp->edit = CreateWindowExW(0, L"EDIT", pp->value.c_str(),
                                   WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 14, 38, contentW,
                                   24, hwnd, reinterpret_cast<HMENU>(101), nullptr, nullptr);
        const int browseW = FitButtonWidth(hFont, L"浏览…", 30, 80);
        const int okW = FitButtonWidth(hFont, L"确定", 30, 70);
        const int cancelW = FitButtonWidth(hFont, L"取消", 30, 70);
        const int okX = 14 + contentW - cancelW - 8 - okW;
        CreateWindowExW(0, L"BUTTON", L"浏览…", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 14, 74, browseW, 26,
                        hwnd, reinterpret_cast<HMENU>(102), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"确定", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, okX, 74, okW,
                        26, hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 14 + contentW - cancelW, 74, cancelW, 26,
                        hwnd, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
        if ((contentW + 28) + 16 > 590)
        {
            RECT rcWin = {};
            GetWindowRect(hwnd, &rcWin);
            SetWindowPos(hwnd, nullptr, 0, 0, contentW + 28 + 16, rcWin.bottom - rcWin.top,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        EnumChildWindows(hwnd, [](HWND h, LPARAM lp) -> BOOL
                         {
                             SendMessageW(h, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
                             return TRUE;
                         },
                         reinterpret_cast<LPARAM>(hFont));
        SetFocus(pp->edit);
        return 0;
    }
    case WM_COMMAND:
    {
        const WORD id = LOWORD(wParam);
        if (id == 102)
        {
            wchar_t file[MAX_PATH * 2] = {};
            OPENFILENAMEW ofn = {};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"可执行文件\0*.exe;*.bat;*.cmd;*.com\0所有文件\0*.*\0";
            ofn.lpstrFile = file;
            ofn.nMaxFile = sizeof(file) / sizeof(file[0]);
            ofn.lpstrTitle = L"选择编译器可执行文件";
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&ofn))
                SetWindowTextW(pp->edit, file);
            return 0;
        }
        if (id == IDOK)
        {
            const int len = GetWindowTextLengthW(pp->edit);
            std::wstring s(static_cast<size_t>(len), L'\0');
            GetWindowTextW(pp->edit, &s[0], len + 1);
            pp->value = Trimmed(s);
            if (!pp->value.empty())
            {
                pp->ok = true;
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            return 0;
        }
        if (id == IDCANCEL)
        {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static bool PromptCompilerPath(HWND owner, const std::wstring &title, const std::wstring &initial,
                               std::wstring &out)
{
    static const wchar_t *kCls = L"QingxiCompilerPathDlg";
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PathPromptProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kCls;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    PathPrompt pp;
    pp.value = initial;
    RECT rcOwner = {};
    GetWindowRect(owner, &rcOwner);
    const int w = 590, h = 150;
    const int x = rcOwner.left + ((rcOwner.right - rcOwner.left) - w) / 2;
    const int y = rcOwner.top + ((rcOwner.bottom - rcOwner.top) - h) / 2;
    HWND dlg = CreateWindowExW(0, kCls, title.c_str(),
                               WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, x, y, w, h,
                               owner, nullptr, wc.hInstance, &pp);
    if (!dlg)
        return false;
    EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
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
    if (pp.ok)
        out = pp.value;
    return pp.ok;
}

// 当前语言下拉选中的语言 id（没有选中返回空）
static std::wstring ComboLang()
{
    const int li = static_cast<int>(SendMessageW(g_tcLang, CB_GETCURSEL, 0, 0));
    if (li < 0 || li >= static_cast<int>(g_tcLangs.size()))
        return L"";
    return g_tcLangs[static_cast<size_t>(li)];
}

// 「选包内 exe…」：在下载下来的那个版本目录里翻，挑具体的 python.exe /
// clang++.exe / g++.exe 之类，而不是让程序自动挑第一个。
static void DoPickInPackage()
{
    const int sel = SelectedEntry();
    if (sel < 0)
    {
        MessageBoxW(g_tcDlg, L"请先在列表里选中一个编译器（也就是那个下载下来的包）。", L"编译环境",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    const ToolchainEntry e = g_tcEntries[static_cast<size_t>(sel)];

    wchar_t file[MAX_PATH * 2] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_tcDlg;
    ofn.lpstrFilter = L"可执行文件\0*.exe;*.bat;*.cmd;*.com\0所有文件\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof(file) / sizeof(file[0]);
    ofn.lpstrTitle = L"在这个编译器包里选择要用的 exe";
    ofn.lpstrInitialDir = e.root.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn))
        return;

    const std::wstring picked = file;
    if (_wcsnicmp(picked.c_str(), e.root.c_str(), e.root.size()) != 0)
    {
        std::wstring msg = L"选的文件不在 " + e.root +
                           L" 里面。\n\n还要按它设置 " + ToolchainLanguageName(e.lang) +
                           L" 的编译器吗？";
        if (MessageBoxW(g_tcDlg, msg.c_str(), L"不在该包内", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
    }
    ApplyExeAsCompiler(e.lang, picked);
}

// 「指定编译器…」：手输 / 浏览任意位置的编译器，写不写在 cp 里都行。
static void DoSpecifyCompiler()
{
    std::wstring lang = ComboLang();
    if (lang.empty())
    {
        const int sel = SelectedEntry();
        if (sel >= 0)
            lang = g_tcEntries[static_cast<size_t>(sel)].lang;
    }
    if (lang.empty())
    {
        MessageBoxW(g_tcDlg, L"请先在上面的「语言」里选中要设置的语言。", L"编译环境",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }

    std::wstring value;
    const std::wstring title = L"指定编译器 - " + ToolchainLanguageName(lang);
    if (!PromptCompilerPath(g_tcDlg, title, CurrentExeOf(lang), value))
        return;

    std::wstring exe, args;
    // 路径本身带空格（C:\Program Files\...）时不能按空格硬切：整条就是 exe
    const std::wstring whole = Trimmed(value);
    const DWORD attr = GetFileAttributesW(whole.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0)
        exe = whole;
    else
        SplitExeAndArgs(value, exe, args);
    if (exe.empty())
        return;
    ApplyExeAsCompiler(lang, exe, args);
}

static void DoCustom()
{
    const std::wstring lang = ComboLang();
    if (lang.empty())
        return;

    wchar_t file[MAX_PATH * 2] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_tcDlg;
    ofn.lpstrFilter = L"可执行文件\0*.exe;*.bat;*.cmd\0所有文件\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof(file) / sizeof(file[0]);
    ofn.lpstrTitle = L"选择该语言要使用的编译器";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn))
        return;
    ApplyExeAsCompiler(lang, file);
}

static void DoChangeRoot()
{
    BROWSEINFOW bi = {};
    bi.hwndOwner = g_tcDlg;
    bi.lpszTitle = L"选择编译器存放目录（默认是程序目录下的 cp）";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl)
        return;
    wchar_t path[MAX_PATH] = {};
    if (SHGetPathFromIDListW(pidl, path))
    {
        ToolchainSetRoot(path);
        SetWindowTextW(g_tcRoot, ToolchainRoot().c_str());
        RefreshList();
    }
    CoTaskMemFree(pidl);
}

static void OpenRootFolder()
{
    std::wstring root = ToolchainRoot();
    CreateDirectoryW(root.c_str(), nullptr);
    ShellExecuteW(g_tcDlg, L"open", root.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static LRESULT CALLBACK TcDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        HFONT hFont = UiFont();
        const std::wstring sRoot = L"编译器根目录";
        const std::wstring sChange = L"更改…";
        const std::wstring sOpen = L"打开";
        const std::wstring sLang = L"语言";
        const std::wstring sVendor = L"发行方";
        const std::wstring sFetch = L"拉取最新版";
        const std::wstring sApply = L"设为该语言的编译器";
        const std::wstring sPick = L"选包内 exe…";
        const std::wstring sSpec = L"指定编译器…";
        const std::wstring sDel = L"删除";
        const std::wstring sRef = L"刷新";
        const std::wstring sCmd = L"编译命令…";
        const std::wstring sClose = L"关闭";

        const int rootLblW = FitLabelWidth(hFont, sRoot, 8);
        const int changeW = FitButtonWidth(hFont, sChange, 26);
        const int openW = FitButtonWidth(hFont, sOpen, 26);
        const int langLblW = FitLabelWidth(hFont, sLang, 8);
        const int vendorLblW = FitLabelWidth(hFont, sVendor, 8);
        const int fetchW = FitButtonWidth(hFont, sFetch, 26);
        const int applyW = FitButtonWidth(hFont, sApply, 26);
        const int pickW = FitButtonWidth(hFont, sPick, 26);
        const int specW = FitButtonWidth(hFont, sSpec, 26);
        const int delW = FitButtonWidth(hFont, sDel, 26);
        const int refW = FitButtonWidth(hFont, sRef, 26);
        const int cmdW = FitButtonWidth(hFont, sCmd, 26);
        const int closeW = FitButtonWidth(hFont, sClose, 26);

        const int barW = 14 + langLblW + 8 + 210 + 16 + vendorLblW + 8 + 200 + 8 + fetchW + 14;
        const int btnRowW = 14 + applyW + 8 + pickW + 8 + specW + 8 + delW + 8 + refW + 8 + cmdW + 8 + closeW + 14;
        int contentW = 706;
        if (barW > contentW)
            contentW = barW;
        if (btnRowW > contentW)
            contentW = btnRowW;
        // 行1 的编辑框吃掉剩余宽度，保证“更改…/打开”不被挤出窗口
        int rootEditW = contentW - 14 - rootLblW - 8 - 8 - changeW - 8 - openW - 14;
        if (rootEditW < 200)
            rootEditW = 200;
        const int langComboW = 210 + (contentW > 706 ? contentW - 706 : 0);

        RECT rcWin = {};
        GetWindowRect(hwnd, &rcWin);
        if (contentW + 16 > rcWin.right - rcWin.left)
            SetWindowPos(hwnd, nullptr, 0, 0, contentW + 16, rcWin.bottom - rcWin.top,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

        CreateWindowExW(0, L"STATIC", sRoot.c_str(), WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
                        14, 16, rootLblW, 20, hwnd, nullptr, nullptr, nullptr);
        g_tcRoot = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | ES_READONLY,
                                   14 + rootLblW + 8, 16, rootEditW, 22, hwnd, reinterpret_cast<HMENU>(IDC_TC_ROOT), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", sChange.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        14 + rootLblW + 8 + rootEditW + 8, 15, changeW, 24, hwnd, reinterpret_cast<HMENU>(IDC_TC_ROOT_BTN), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", sOpen.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        14 + rootLblW + 8 + rootEditW + 8 + changeW + 8, 15, openW, 24, hwnd, reinterpret_cast<HMENU>(IDC_TC_OPEN), nullptr, nullptr);

        CreateWindowExW(0, L"STATIC", sLang.c_str(), WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
                        14, 50, langLblW, 20, hwnd, nullptr, nullptr, nullptr);
        g_tcLang = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                   14 + langLblW + 8, 48, langComboW, 300, hwnd, reinterpret_cast<HMENU>(IDC_TC_LANG), nullptr, nullptr);
        const int vendorX = 14 + langLblW + 8 + langComboW + 16;
        CreateWindowExW(0, L"STATIC", sVendor.c_str(), WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
                        vendorX, 50, vendorLblW, 20, hwnd, nullptr, nullptr, nullptr);
        g_tcVendor = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                     vendorX + vendorLblW + 8, 48, 200, 300, hwnd, reinterpret_cast<HMENU>(IDC_TC_VENDOR), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", sFetch.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        vendorX + vendorLblW + 8 + 200 + 8, 47, fetchW, 26, hwnd, reinterpret_cast<HMENU>(IDC_TC_FETCH), nullptr, nullptr);

        const int listW = contentW - 28;
        g_tcList = CreateWindowExW(0, L"LISTBOX", L"",
                                   WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT |
                                       LBS_NOTIFY | WS_TABSTOP,
                                   14, 84, listW, 250, hwnd, reinterpret_cast<HMENU>(IDC_TC_LIST), nullptr, nullptr);

        int bx = 14;
        const int btnY = 344;
        CreateWindowExW(0, L"BUTTON", sApply.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        bx, btnY, applyW, 28, hwnd, reinterpret_cast<HMENU>(IDC_TC_APPLY), nullptr, nullptr);
        bx += applyW + 8;
        // 下载下来的包里往往有几十个 exe（python.exe / pythonw.exe / clang-cl.exe …），
        // 自动挑第一个不一定是你想要的那个，所以给一个"进包里自己挑"的入口。
        CreateWindowExW(0, L"BUTTON", sPick.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        bx, btnY, pickW, 28, hwnd, reinterpret_cast<HMENU>(IDC_TC_PICKEXE), nullptr,
                        nullptr);
        bx += pickW + 8;
        // 包外任意位置（自己装的 MSYS2、绿色版、网络路径）也能直接指定。
        CreateWindowExW(0, L"BUTTON", sSpec.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        bx, btnY, specW, 28, hwnd, reinterpret_cast<HMENU>(IDC_TC_SPECIFY), nullptr,
                        nullptr);
        bx += specW + 8;
        CreateWindowExW(0, L"BUTTON", sDel.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        bx, btnY, delW, 28, hwnd, reinterpret_cast<HMENU>(IDC_TC_DELETE), nullptr, nullptr);
        bx += delW + 8;
        CreateWindowExW(0, L"BUTTON", sRef.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        bx, btnY, refW, 28, hwnd, reinterpret_cast<HMENU>(IDC_TC_REFRESH), nullptr, nullptr);
        bx += refW + 8;
        // 编译命令可以直接写整条命令行（比只按模板生成更自由）
        CreateWindowExW(0, L"BUTTON", sCmd.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        bx, btnY, cmdW, 28, hwnd, reinterpret_cast<HMENU>(IDC_TC_CMD), nullptr, nullptr);
        bx += cmdW + 8;
        CreateWindowExW(0, L"BUTTON", sClose.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                        bx, btnY, closeW, 28, hwnd, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);

        g_tcBar = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
                                  14, 380, listW, 16, hwnd, reinterpret_cast<HMENU>(IDC_TC_BAR), nullptr,
                                  nullptr);
        SendMessageW(g_tcBar, PBM_SETRANGE32, 0, 100);

        g_tcStatus = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                                     14, 400, listW, 20, hwnd, reinterpret_cast<HMENU>(IDC_TC_STATUS), nullptr, nullptr);

        EnumChildWindows(hwnd, [](HWND h, LPARAM lp) -> BOOL
                         {
                             SendMessageW(h, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
                             return TRUE;
                         },
                         reinterpret_cast<LPARAM>(hFont));

        SetWindowTextW(g_tcRoot, ToolchainRoot().c_str());

        // 语言下拉：只列出有内置下载源的语言
        const std::vector<ToolVendor> all = ToolchainVendorList();
        for (const ToolVendor &v : all)
        {
            bool seen = false;
            for (const std::wstring &s : g_tcLangs)
                if (s == v.lang)
                    seen = true;
            if (!seen)
                g_tcLangs.push_back(v.lang);
        }
        for (const std::wstring &id : g_tcLangs)
        {
            const std::wstring label = ToolchainLanguageName(id) + L"  (" + id + L")";
            SendMessageW(g_tcLang, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
        SendMessageW(g_tcLang, CB_SETCURSEL, 0, 0);
        FillVendors();
        RefreshList();
        return 0;
    }
    case WM_SIZE:
    {
        // 进度条和状态行贴着客户区底部，窗口高度变化也不会被切掉
        RECT rc = {};
        GetClientRect(hwnd, &rc);
        if (g_tcBar)
            SetWindowPos(g_tcBar, nullptr, 14, rc.bottom - 54, rc.right - 28, 16,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        if (g_tcStatus)
            SetWindowPos(g_tcStatus, nullptr, 14, rc.bottom - 32, rc.right - 28, 20,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_COMMAND:
    {
        const WORD id = LOWORD(wParam);
        const WORD code = HIWORD(wParam);
        switch (id)
        {
        case IDC_TC_LANG:
            if (code == CBN_SELCHANGE)
                FillVendors();
            return 0;
        case IDC_TC_FETCH:
            DoFetch();
            return 0;
        case IDC_TC_APPLY:
            DoApply();
            return 0;
        case IDC_TC_DELETE:
            DoDelete();
            return 0;
        case IDC_TC_CUSTOM:
            DoCustom();
            return 0;
        case IDC_TC_PICKEXE:
            DoPickInPackage();
            return 0;
        case IDC_TC_SPECIFY:
            DoSpecifyCompiler();
            return 0;
        case IDC_TC_CMD:
        {
            // 配置编译命令（语言下拉 + 整条命令行编辑）；期间本窗口也跟着禁用
            EnableWindow(g_tcDlg, FALSE);
            BuildShowSettings();
            EnableWindow(g_tcDlg, TRUE);
            RefreshList();
            return 0;
        }
        case IDC_TC_REFRESH:
            RefreshList();
            return 0;
        case IDC_TC_ROOT_BTN:
            DoChangeRoot();
            return 0;
        case IDC_TC_OPEN:
            OpenRootFolder();
            return 0;
        case IDCANCEL:
            DestroyWindow(hwnd);
            return 0;
        default:
            return 0;
        }
    }
    case WM_TC_PROGRESS:
    {
        TcProgressMsg *m = reinterpret_cast<TcProgressMsg *>(lParam);
        if (m)
        {
            SetBar(m->percent);
            if (m->percent >= 0)
                SetStatus(L"[" + std::to_wstring(m->percent) + L"%] " + m->stage);
            else
                SetStatus(m->stage);
            delete m;
        }
        return 0;
    }
    case WM_TC_DONE:
    {
        std::wstring *payload = reinterpret_cast<std::wstring *>(lParam);
        const bool ok = wParam != 0;
        EnableButtons(TRUE);
        SetBar(ok ? 100 : 0);
        RefreshList();
        if (ok)
        {
            SetStatus(L"安装完成。选中它点「设为该语言的编译器」即可使用。");
        }
        else
        {
            SetStatus(L"安装失败。");
            if (payload && !payload->empty())
                MessageBoxW(hwnd, payload->c_str(), L"拉取编译器失败", MB_OK | MB_ICONERROR);
        }
        delete payload;
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_tcDlg = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// 提权进程的入口：只拉取，不建窗口，结果写进命令行给的结果文件。
bool ToolchainElevatedEntry(int &exitCode)
{
    exitCode = 0;
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return false;
    bool handled = false;
    std::wstring lang;
    std::wstring vendor;
    std::wstring resultFile;
    if (argc >= 5 && std::wstring(argv[1]) == L"--tc-fetch-elevated")
    {
        handled = true;
        lang = argv[2];
        vendor = argv[3];
        resultFile = argv[4];
    }
    LocalFree(argv);
    if (!handled)
        return false;

    ToolchainEntry entry;
    std::wstring err;
    const bool ok = ToolchainFetch(lang, vendor, entry, err, nullptr, nullptr);

    std::string text = ok ? "1\n" : "0\n";
    text += WideToUtf8(ok ? entry.exe : err);
    HANDLE h = CreateFileW(resultFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE)
    {
        DWORD written = 0;
        WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        CloseHandle(h);
    }
    exitCode = ok ? 0 : 1;
    return true;
}

void ShowToolchainWindow(HWND owner)
{
    if (g_tcDlg)
    {
        SetForegroundWindow(g_tcDlg);
        return;
    }
    // 已在别的线程以其它模式初始化过时 RPC_E_CHANGED_MODE 也算可用，忽略即可
    (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = TcDlgProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kTcClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    EnableWindow(owner, FALSE);
    g_tcDlg = CreateWindowExW(0, kTcClass, L"编译环境（编译器下载 / 删除 / 自定义）",
                              WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                              CW_USEDEFAULT, CW_USEDEFAULT, 720, 510, owner, nullptr, wc.hInstance,
                              nullptr);
    if (!g_tcDlg)
    {
        EnableWindow(owner, TRUE);
        return;
    }
    RECT rcDlg, rcOwner;
    GetWindowRect(g_tcDlg, &rcDlg);
    GetWindowRect(owner, &rcOwner);
    const int cx = rcOwner.left + (rcOwner.right - rcOwner.left - (rcDlg.right - rcDlg.left)) / 2;
    const int cy = rcOwner.top + (rcOwner.bottom - rcOwner.top - (rcDlg.bottom - rcDlg.top)) / 2;
    SetWindowPos(g_tcDlg, nullptr, cx, cy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_SHOWWINDOW);

    MSG msg;
    while (IsWindow(g_tcDlg) && GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        if (!IsDialogMessageW(g_tcDlg, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    CoUninitialize();
}