#include "buildprops.h"
#include "core/storage.h"
#include "lang/lang.h"
#include "textfit.h"
#include "theme.h"
#include "consolewindow.h"
#include "toolchains.h"
#include "toolchainui.h"
#include "compiler.h"

#include <windows.h>

#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <initializer_list>

namespace
{

const int kIdKind = 3201;
const int kIdInfo = 3202;
const int kIdEdit = 3203;
const int kIdBuild = 3204;
const int kIdClean = 3205;
const int kIdDetect = 3206;
const int kIdCfg = 3207;
const int kIdPlat = 3208;
const int kIdAuto = 3209;

const wchar_t *kStoreKey = L"Software\\LegacyNotepad";

HWND g_panel = nullptr;
HWND g_kind = nullptr;
HWND g_info = nullptr;
HWND g_edit = nullptr;
HWND g_btnBuild = nullptr;
HWND g_btnClean = nullptr;
HWND g_btnDetect = nullptr;
HWND g_cfg = nullptr;
HWND g_plat = nullptr;
HWND g_auto = nullptr;

std::wstring g_root;
HBRUSH g_editBrush = nullptr;
COLORREF g_editBg = RGB(255, 255, 255);
COLORREF g_editFg = RGB(24, 26, 30);

/* ------------------------------------------------------------------ */
/*  文案                                                               */
/* ------------------------------------------------------------------ */

bool Zh()
{
    const LangID id = GetCurrentLanguage();
    return id == LangID::ZH_CN || id == LangID::ZH_TW;
}

std::wstring Tr(const wchar_t *zh, const wchar_t *en)
{
    return Zh() ? std::wstring(zh) : std::wstring(en);
}

/* ------------------------------------------------------------------ */
/*  文件小工具                                                         */
/* ------------------------------------------------------------------ */

std::wstring Join(const std::wstring &a, const std::wstring &b)
{
    if (a.empty())
        return b;
    if (b.empty())
        return a;
    if (a.back() == L'\\' || a.back() == L'/')
        return a + b;
    return a + L"\\" + b;
}

std::wstring LeafOf(const std::wstring &path)
{
    const size_t p = path.find_last_of(L"\\/");
    return (p == std::wstring::npos) ? path : path.substr(p + 1);
}

std::wstring Trim(const std::wstring &s)
{
    size_t a = 0;
    size_t b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n'))
        ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n'))
        --b;
    return s.substr(a, b - a);
}

std::wstring Lower(std::wstring s)
{
    for (wchar_t &c : s)
        c = static_cast<wchar_t>(towlower(c));
    return s;
}

bool FileExistsAt(const std::wstring &path)
{
    const DWORD at = GetFileAttributesW(path.c_str());
    return at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

// 按扩展名精确找文件：Win32 的 "*.sln" 会把 "*.slnx" 也匹配上，所以要自己校验后缀。
std::wstring FindExt(const std::wstring &dir, const wchar_t *ext)
{
    const std::wstring lowerExt = Lower(ext);
    const std::wstring mask = L"*" + lowerExt;
    WIN32_FIND_DATAW fd = {};
    const HANDLE h = FindFirstFileW(Join(dir, mask.c_str()).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return std::wstring();

    std::wstring found;
    do
    {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            const std::wstring name = Lower(fd.cFileName);
            if (name.size() > lowerExt.size() &&
                name.compare(name.size() - lowerExt.size(), lowerExt.size(), lowerExt) == 0)
            {
                found = Join(dir, fd.cFileName);
                break;
            }
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

std::wstring FindOne(const std::wstring &dir, const wchar_t *mask)
{
    WIN32_FIND_DATAW fd = {};
    const HANDLE h = FindFirstFileW(Join(dir, mask).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return std::wstring();
    const std::wstring name = fd.cFileName;
    FindClose(h);
    return Join(dir, name);
}

bool ReadAll(const std::wstring &path, std::wstring &out)
{
    out.clear();
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;

    std::string bytes;
    char buf[8192];
    DWORD got = 0;
    while (ReadFile(f, buf, sizeof(buf), &got, nullptr) && got > 0)
        bytes.append(buf, got);
    CloseHandle(f);

    if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF && static_cast<unsigned char>(bytes[1]) == 0xFE)
    {
        const size_t n = (bytes.size() - 2) / 2;
        out.resize(n);
        for (size_t i = 0; i < n; ++i)
        {
            const unsigned char lo = static_cast<unsigned char>(bytes[2 + i * 2]);
            const unsigned char hi = static_cast<unsigned char>(bytes[3 + i * 2]);
            out[i] = static_cast<wchar_t>(lo | (hi << 8));
        }
        return true;
    }

    size_t start = 0;
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF)
        start = 3;

    const int n = MultiByteToWideChar(CP_UTF8, 0, bytes.c_str() + start,
                                      static_cast<int>(bytes.size() - start), nullptr, 0);
    if (n <= 0)
        return true;
    out.resize(static_cast<size_t>(n));
    MultiByteToWideChar(CP_UTF8, 0, bytes.c_str() + start, static_cast<int>(bytes.size() - start),
                        out.data(), n);
    return true;
}

/* ------------------------------------------------------------------ */
/*  检测                                                               */
/* ------------------------------------------------------------------ */

struct Probe
{
    std::wstring kind;     // CMake / sln / slnx / vcxproj / ""
    std::wstring file;     // 项目或解决方案文件（绝对路径）
    std::wstring srcDir;
    std::wstring buildDir;
    std::wstring config;
    std::wstring platform;
    std::wstring target;
    std::wstring generator;
    std::vector<std::wstring> targets;
    std::vector<std::wstring> combos;
};

void CollectCMakeTargets(const std::wstring &text, std::vector<std::wstring> &out)
{
    static const wchar_t *keys[] = {L"add_executable(", L"add_library("};
    for (const wchar_t *key : keys)
    {
        const size_t klen = wcslen(key);
        size_t pos = 0;
        while ((pos = text.find(key, pos)) != std::wstring::npos)
        {
            size_t i = pos + klen;
            while (i < text.size() && (text[i] == L' ' || text[i] == L'\t'))
                ++i;
            std::wstring name;
            while (i < text.size())
            {
                const wchar_t c = text[i];
                const bool ok = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                                (c >= L'0' && c <= L'9') || c == L'_' || c == L'-' || c == L'.';
                if (!ok)
                    break;
                name.push_back(c);
                ++i;
            }
            if (!name.empty())
            {
                bool dup = false;
                for (const std::wstring &t : out)
                    if (t == name)
                        dup = true;
                if (!dup)
                    out.push_back(name);
            }
            pos += klen;
        }
    }
}

void CollectCombo(const std::wstring &text, std::vector<std::wstring> &out)
{
    size_t pos = 0;
    while ((pos = text.find(L'|', pos)) != std::wstring::npos)
    {
        size_t a = pos;
        while (a > 0 && (iswalnum(text[a - 1]) || text[a - 1] == L'_'))
            --a;
        size_t b = pos + 1;
        while (b < text.size() && (iswalnum(text[b]) || text[b] == L'_'))
            ++b;
        const std::wstring combo = text.substr(a, b - a);
        if (!combo.empty() && combo.find(L'|') != std::wstring::npos)
        {
            bool dup = false;
            for (const std::wstring &c : out)
                if (_wcsicmp(c.c_str(), combo.c_str()) == 0)
                    dup = true;
            if (!dup)
                out.push_back(combo);
        }
        pos = b;
    }
}

std::wstring AttrValue(const std::wstring &tag, const wchar_t *name)
{
    const std::wstring needle = std::wstring(name) + L"=\"";
    const size_t p = tag.find(needle);
    if (p == std::wstring::npos)
        return std::wstring();
    const size_t q = tag.find(L'"', p + needle.size());
    if (q == std::wstring::npos)
        return std::wstring();
    return tag.substr(p + needle.size(), q - p - needle.size());
}

Probe Detect(const std::wstring &root, const std::wstring &forceKind)
{
    Probe p;
    p.config = L"Debug";
    p.platform = L"x64";
    p.srcDir = L".";
    p.buildDir = L"build";

    std::wstring kind = Lower(forceKind);
    const std::wstring cmakeFile = FindOne(root, L"CMakeLists.txt");
    const std::wstring slnFile = FindExt(root, L".sln");
    const std::wstring slnxFile = FindExt(root, L".slnx");
    const std::wstring vcxFile = FindExt(root, L".vcxproj");

    if (kind.empty())
    {
        if (!cmakeFile.empty())
            kind = L"cmake";
        else if (!slnFile.empty())
            kind = L"sln";
        else if (!slnxFile.empty())
            kind = L"slnx";
        else if (!vcxFile.empty())
            kind = L"vcxproj";
    }

    if (kind == L"cmake" && !cmakeFile.empty())
    {
        p.kind = L"CMake";
        p.file = cmakeFile;
        p.config = L"Release";
        std::wstring text;
        if (ReadAll(cmakeFile, text))
            CollectCMakeTargets(text, p.targets);
        if (!p.targets.empty())
            p.target = p.targets.front();
        return p;
    }

    if (kind == L"sln" && !slnFile.empty())
    {
        p.kind = L"sln";
        p.file = slnFile;
        std::wstring text;
        if (ReadAll(slnFile, text))
        {
            size_t pos = 0;
            while ((pos = text.find(L"Project(\"", pos)) != std::wstring::npos)
            {
                // Project("{GUID}") = "名字", "路径", "{GUID}"
                const size_t g1 = pos + 8;                        // GUID 的起始引号
                const size_t g2 = text.find(L'"', g1 + 1);        // GUID 的结束引号
                if (g2 == std::wstring::npos)
                    break;
                const size_t n1 = text.find(L'"', g2 + 1);        // 名字的起始引号
                if (n1 == std::wstring::npos)
                    break;
                const size_t n2 = text.find(L'"', n1 + 1);        // 名字的结束引号
                if (n2 == std::wstring::npos)
                    break;
                const std::wstring name = text.substr(n1 + 1, n2 - n1 - 1);
                if (!name.empty())
                    p.targets.push_back(name);
                pos = n2 + 1;
            }
            const size_t cfg = text.find(L"SolutionConfigurationPlatforms");
            if (cfg != std::wstring::npos)
            {
                const size_t end = text.find(L"EndGlobalSection", cfg);
                CollectCombo(text.substr(cfg, end == std::wstring::npos ? std::wstring::npos : end - cfg),
                             p.combos);
            }
        }
        if (!p.combos.empty())
        {
            const std::wstring &c = p.combos.front();
            const size_t bar = c.find(L'|');
            if (bar != std::wstring::npos)
            {
                p.config = c.substr(0, bar);
                p.platform = c.substr(bar + 1);
            }
        }
        if (!p.targets.empty())
            p.target = p.targets.front();
        return p;
    }

    if (kind == L"slnx" && !slnxFile.empty())
    {
        p.kind = L"slnx";
        p.file = slnxFile;
        std::wstring text;
        if (ReadAll(slnxFile, text))
        {
            size_t pos = 0;
            while ((pos = text.find(L"<Project ", pos)) != std::wstring::npos)
            {
                const size_t end = text.find(L'>', pos);
                if (end == std::wstring::npos)
                    break;
                const std::wstring tag = text.substr(pos, end - pos);
                const std::wstring rel = AttrValue(tag, L"Path");
                if (!rel.empty())
                {
                    std::wstring stem = LeafOf(rel);
                    const size_t dot = stem.find_last_of(L'.');
                    if (dot != std::wstring::npos)
                        stem = stem.substr(0, dot);
                    p.targets.push_back(stem);
                }
                pos = end + 1;
            }
            pos = 0;
            while ((pos = text.find(L"<Platform ", pos)) != std::wstring::npos)
            {
                const size_t end = text.find(L'>', pos);
                if (end == std::wstring::npos)
                    break;
                const std::wstring tag = text.substr(pos, end - pos);
                const std::wstring name = AttrValue(tag, L"Name");
                if (!name.empty())
                    p.combos.push_back(name);
                pos = end + 1;
            }
        }
        if (!p.combos.empty())
            p.platform = p.combos.front();
        if (!p.targets.empty())
            p.target = p.targets.front();
        return p;
    }

    if (kind == L"vcxproj" && !vcxFile.empty())
    {
        p.kind = L"vcxproj";
        p.file = vcxFile;
        std::wstring stem = LeafOf(vcxFile);
        const size_t dot = stem.find_last_of(L'.');
        if (dot != std::wstring::npos)
            stem = stem.substr(0, dot);
        p.target = stem;
        p.targets.push_back(stem);
        p.config = L"Release";
        return p;
    }

    // 手选了类型、但目录里没有对应文件：保留用户选的那个类型，其他字段留空让他自己填。
    if (!kind.empty())
    {
        if (kind == L"cmake")
            p.kind = L"CMake";
        else if (kind == L"sln" || kind == L"slnx" || kind == L"vcxproj")
            p.kind = kind;
    }

    return p;
}

/* ------------------------------------------------------------------ */
/*  属性                                                               */
/* ------------------------------------------------------------------ */

typedef std::map<std::wstring, std::wstring> Props;

void SetP(Props &p, const wchar_t *k, const std::wstring &v)
{
    p[k] = v;
}

std::wstring GetP(const Props &p, const wchar_t *k)
{
    const auto it = p.find(k);
    return it == p.end() ? std::wstring() : it->second;
}

Props ParseProps(const std::wstring &text)
{
    Props p;
    size_t pos = 0;
    while (pos <= text.size())
    {
        size_t eol = text.find(L'\n', pos);
        if (eol == std::wstring::npos)
            eol = text.size();
        const std::wstring line = text.substr(pos, eol - pos);
        if (line[0] != L'#')
        {
            const size_t eq = line.find(L'=');
            if (eq != std::wstring::npos)
            {
                const std::wstring k = Trim(line.substr(0, eq));
                if (!k.empty())
                    p[k] = Trim(line.substr(eq + 1));
            }
        }
        pos = eol + 1;
    }
    return p;
}

// 运行一个控制台程序并把它的 stdout 抓回来（用来问 vswhere）。
std::wstring RunCapture(const std::wstring &cmdLine)
{
    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE rd = nullptr;
    HANDLE wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0))
        return std::wstring();
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = nullptr;

    PROCESS_INFORMATION pi = {};
    std::wstring cmd = cmdLine;
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
    {
        CloseHandle(rd);
        CloseHandle(wr);
        return std::wstring();
    }
    CloseHandle(wr);

    std::string bytes;
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0)
        bytes.append(buf, got);
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, 8000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (bytes.empty())
        return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, bytes.c_str(), static_cast<int>(bytes.size()), nullptr, 0);
    if (n <= 0)
        return std::wstring();
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.c_str(), static_cast<int>(bytes.size()), out.data(), n);

    // 多行输出取第一行非空内容。
    std::wstring first;
    size_t pos = 0;
    while (pos <= out.size())
    {
        size_t eol = out.find(L'\n', pos);
        if (eol == std::wstring::npos)
            eol = out.size();
        const std::wstring line = Trim(out.substr(pos, eol - pos));
        if (!line.empty())
        {
            first = line;
            break;
        }
        pos = eol + 1;
    }
    return first;
}

std::wstring VSExe(const std::wstring &verDir)
{
    static const wchar_t *roots[] = {L"ProgramFiles", L"ProgramFiles(x86)", L"ProgramW6432"};
    for (const wchar_t *env : roots)
    {
        wchar_t pf[MAX_PATH] = {};
        if (GetEnvironmentVariableW(env, pf, MAX_PATH) == 0 || pf[0] == L'\0')
            continue;
        const std::wstring base = std::wstring(pf) + L"\\Microsoft Visual Studio\\" + verDir;

        WIN32_FIND_DATAW fd = {};
        const HANDLE h = FindFirstFileW((base + L"\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            continue;

        std::wstring found;
        do
        {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 && fd.cFileName[0] != L'.')
            {
                const std::wstring exe = base + L"\\" + fd.cFileName + L"\\MSBuild\\Current\\Bin\\MSBuild.exe";
                if (FileExistsAt(exe))
                {
                    found = exe;
                    break;
                }
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);

        if (!found.empty())
            return found;
    }
    return std::wstring();
}

// 在目录树里按名字找文件（限深度，跳过点开头和体积巨大的目录名）。
std::wstring FindFileUnder(const std::wstring &dir, const wchar_t *name, int depth)
{
    if (depth < 0 || dir.empty())
        return std::wstring();
    WIN32_FIND_DATAW fd = {};
    const HANDLE h = FindFirstFileW(Join(dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return std::wstring();

    std::vector<std::wstring> subs;
    std::wstring hit;
    do
    {
        if (fd.cFileName[0] == L'.')
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            const std::wstring n = Lower(fd.cFileName);
            if (n == L"build" || n == L"obj" || n == L"binaries" || n == L"node_modules")
                continue;
            subs.push_back(Join(dir, fd.cFileName));
        }
        else if (_wcsicmp(fd.cFileName, name) == 0)
        {
            hit = Join(dir, fd.cFileName);
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);

    if (!hit.empty())
        return hit;
    for (const std::wstring &s : subs)
    {
        const std::wstring r = FindFileUnder(s, name, depth - 1);
        if (!r.empty())
            return r;
    }
    return std::wstring();
}

// 「编译环境」里给某语言配置的编译器：命令串的第一个 token，必须是存在的绝对路径才算。
std::wstring ConfiguredCompilerExe(const std::wstring &lang)
{
    std::wstring cmd = CompilerCommandFor(lang);
    if (cmd.empty())
        return std::wstring();

    std::wstring first;
    size_t i = 0;
    while (i < cmd.size() && (cmd[i] == L' ' || cmd[i] == L'\t'))
        ++i;
    if (i < cmd.size() && cmd[i] == L'"')
    {
        const size_t end = cmd.find(L'"', i + 1);
        if (end == std::wstring::npos)
            return std::wstring();
        first = cmd.substr(i + 1, end - i - 1);
    }
    else
    {
        size_t end = i;
        while (end < cmd.size() && cmd[end] != L' ' && cmd[end] != L'\t')
            ++end;
        first = cmd.substr(i, end - i);
    }

    if (first.find(L'\\') == std::wstring::npos)
        return std::wstring(); // 裸 "g++"，交给 PATH
    if (!FileExistsAt(first))
        return std::wstring();
    return first;
}

// 平台名在 MSBuild 里是 Win32 / x64，界面里统一叫 x86 / x64。
std::wstring BuildPlatform(const std::wstring &sel)
{
    if (_wcsicmp(sel.c_str(), L"x86") == 0 || _wcsicmp(sel.c_str(), L"win32") == 0)
        return L"Win32";
    if (_wcsicmp(sel.c_str(), L"arm64") == 0)
        return L"ARM64";
    return L"x64";
}

std::wstring FindMSBuild()
{
    // 1) vswhere：VS 装在哪个盘都问得到。
    wchar_t pf86[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"ProgramFiles(x86)", pf86, MAX_PATH) > 0)
    {
        const std::wstring vswhere = std::wstring(pf86) + L"\\Microsoft Visual Studio\\Installer\\vswhere.exe";
        if (FileExistsAt(vswhere))
        {
            const std::wstring exe = RunCapture(L"\"" + vswhere +
                                                L"\" -latest -products * -requires Microsoft.Component.MSBuild "
                                                L"-find \"MSBuild\\**\\Bin\\MSBuild.exe\"");
            if (!exe.empty() && exe[0] != L'"' && FileExistsAt(exe))
                return exe;
        }
    }

    // 2) 常见的安装目录。
    static const wchar_t *vers[] = {L"2026", L"18", L"2022", L"17", L"2019"};
    for (const wchar_t *v : vers)
    {
        const std::wstring exe = VSExe(v);
        if (!exe.empty())
            return exe;
    }

    // 3) 从本机 MSVC 工具集（cl.exe）反推 VS 根目录，再去拿 MSBuild。
    std::wstring cl, clVer;
    if (ToolchainDetectMsvc(cl, clVer))
    {
        std::wstring dir = cl;
        for (int i = 0; i < 5 && !dir.empty(); ++i) // Hostx64\x64\bin\<ver>\MSVC\Tools\VC
        {
            const size_t slash = dir.find_last_of(L"\\/");
            dir = (slash == std::wstring::npos) ? std::wstring() : dir.substr(0, slash);
        }
        if (!dir.empty())
        {
            const std::wstring exe = dir + L"\\MSBuild\\Current\\Bin\\MSBuild.exe";
            if (FileExistsAt(exe))
                return exe;
        }
    }

    // 4) 编译器目录（「编译环境」下载/指定的那套）里如果带了 MSBuild，也认。
    const std::wstring cpRoot = ToolchainRoot();
    if (!cpRoot.empty())
    {
        const std::wstring found = FindFileUnder(cpRoot, L"MSBuild.exe", 5);
        if (!found.empty())
            return found;
    }

    // 5) 已配置的 C++ 编译器如果是 cl.exe，同样反推 MSBuild。
    const std::wstring cxx = ConfiguredCompilerExe(L"cpp");
    if (!cxx.empty() && Lower(LeafOf(cxx)) == L"cl.exe")
    {
        std::wstring dir = cxx;
        for (int i = 0; i < 5 && !dir.empty(); ++i)
        {
            const size_t slash = dir.find_last_of(L"\\/");
            dir = (slash == std::wstring::npos) ? std::wstring() : dir.substr(0, slash);
        }
        if (!dir.empty())
        {
            const std::wstring exe = dir + L"\\MSBuild\\Current\\Bin\\MSBuild.exe";
            if (FileExistsAt(exe))
                return exe;
        }
    }
    return std::wstring();
}

std::wstring ComposeBuild(const Props &p)
{
    const std::wstring kind = Lower(GetP(p, L"类型"));
    const std::wstring cfg = GetP(p, L"配置");
    const std::wstring plat = GetP(p, L"平台");
    const std::wstring tgt = GetP(p, L"目标");
    const std::wstring extra = GetP(p, L"附加参数");

    if (kind == L"cmake")
    {
        const std::wstring src = GetP(p, L"源目录").empty() ? std::wstring(L".") : GetP(p, L"源目录");
        const std::wstring dir = GetP(p, L"构建目录").empty() ? std::wstring(L"build") : GetP(p, L"构建目录");
        const std::wstring gen = GetP(p, L"生成器");

        std::wstring cmd = L"cmake -S \"" + src + L"\" -B \"" + dir + L"\"";
        if (!gen.empty())
            cmd += L" -G \"" + gen + L"\"";
        // 生成器是 Visual Studio 的，平台靠 -A 指定（Win32 / x64）。
        if (!gen.empty() && gen.find(L"Visual Studio") != std::wstring::npos && !plat.empty())
            cmd += L" -A " + BuildPlatform(plat);
        // 编译器用「编译环境」里给 C++ 配的那套（只注入绝对路径；cl.exe 需要 VS 环境，不注入）。
        const std::wstring cxx = ConfiguredCompilerExe(L"cpp");
        if (!cxx.empty() && _wcsicmp(LeafOf(cxx).c_str(), L"cl.exe") != 0)
            cmd += L" -DCMAKE_CXX_COMPILER=\"" + cxx + L"\"";
        if (!extra.empty())
            cmd += L" " + extra;
        cmd += L" && cmake --build \"" + dir + L"\"";
        if (!cfg.empty())
            cmd += L" --config " + cfg;
        if (!tgt.empty())
            cmd += L" --target " + tgt;
        return cmd;
    }

    if (kind == L"sln" || kind == L"slnx" || kind == L"vcxproj")
    {
        std::wstring msb = FindMSBuild();
        if (msb.empty())
            msb = L"msbuild";
        std::wstring file = GetP(p, L"解决方案");
        if (file.empty())
            return std::wstring();
        if (file.find(L'\\') == std::wstring::npos)
            file = Join(g_root, file);

        std::wstring cmd = L"\"" + msb + L"\" \"" + file + L"\"";
        if (!cfg.empty())
        {
            cmd += L" /p:Configuration=" + cfg;
            if (!plat.empty())
                cmd += L" /p:Platform=" + BuildPlatform(plat);
        }
        if (!tgt.empty())
            cmd += L" /t:" + tgt;
        if (!extra.empty())
            cmd += L" " + extra;
        return cmd;
    }
    return std::wstring();
}

std::wstring ComposeClean(const Props &p)
{
    const std::wstring kind = Lower(GetP(p, L"类型"));
    const std::wstring cfg = GetP(p, L"配置");
    if (kind == L"cmake")
    {
        const std::wstring dir = GetP(p, L"构建目录").empty() ? std::wstring(L"build") : GetP(p, L"构建目录");
        std::wstring cmd = L"cmake --build \"" + dir + L"\" --target clean";
        if (!cfg.empty())
            cmd += L" --config " + cfg;
        return cmd;
    }
    if (kind == L"sln" || kind == L"slnx" || kind == L"vcxproj")
    {
        std::wstring msb = FindMSBuild();
        if (msb.empty())
            msb = L"msbuild";
        std::wstring file = GetP(p, L"解决方案");
        if (file.empty())
            return std::wstring();
        if (file.find(L'\\') == std::wstring::npos)
            file = Join(g_root, file);
        const std::wstring plat = GetP(p, L"平台");
        std::wstring cmd = L"\"" + msb + L"\" \"" + file + L"\" /t:Clean";
        if (!cfg.empty())
        {
            cmd += L" /p:Configuration=" + cfg;
            if (!plat.empty())
                cmd += L" /p:Platform=" + BuildPlatform(plat);
        }
        return cmd;
    }
    return std::wstring();
}

std::wstring Serialize(const Props &p, const Probe &probe)
{
    static const wchar_t *order[] = {L"类型", L"解决方案", L"源目录", L"构建目录",
                                     L"配置", L"平台",   L"目标",   L"生成器",
                                     L"附加参数", L"构建命令", L"清理命令"};
    std::wstring s;
    s += L"# " + Tr(L"工程属性：改下面的值，点「构建」就按这里的内容执行。",
                     L"Project properties: edit values below, Build runs exactly this.")
         + L"\r\n";
    for (const wchar_t *k : order)
        s += std::wstring(k) + L"=" + GetP(p, k) + L"\r\n";

    if (!probe.targets.empty() || !probe.combos.empty())
    {
        s += L"\r\n# " + Tr(L"检测结果：", L"detected: ");
        if (!probe.kind.empty())
            s += probe.kind;
        if (!probe.file.empty())
            s += L" (" + LeafOf(probe.file) + L")";
        s += L"\r\n";
        if (!probe.targets.empty())
        {
            s += L"# " + Tr(L"可用目标：", L"targets: ");
            for (size_t i = 0; i < probe.targets.size(); ++i)
                s += (i ? L", " : L"") + probe.targets[i];
            s += L"\r\n";
        }
        if (!probe.combos.empty())
        {
            s += L"# " + Tr(L"可用配置：", L"configurations: ");
            for (size_t i = 0; i < probe.combos.size(); ++i)
                s += (i ? L", " : L"") + probe.combos[i];
            s += L"\r\n";
        }
    }
    return s;
}

std::wstring MakeText(const Probe &probe)
{
    Props p;
    SetP(p, L"类型", probe.kind);
    SetP(p, L"解决方案", LeafOf(probe.file));
    SetP(p, L"源目录", probe.srcDir);
    SetP(p, L"构建目录", probe.buildDir);
    SetP(p, L"配置", probe.config);
    SetP(p, L"平台", probe.platform);
    SetP(p, L"目标", probe.target);
    SetP(p, L"生成器", probe.generator);
    SetP(p, L"附加参数", L"");
    SetP(p, L"构建命令", ComposeBuild(p));
    SetP(p, L"清理命令", ComposeClean(p));
    return Serialize(p, probe);
}

/* ------------------------------------------------------------------ */
/*  存储                                                               */
/* ------------------------------------------------------------------ */

std::wstring PropKey(const std::wstring &path)
{
    unsigned __int64 h = 1469598103934665603ULL;
    for (wchar_t c : Lower(path))
    {
        h ^= static_cast<unsigned __int64>(c);
        h *= 1099511628211ULL;
    }
    wchar_t buf[40] = {};
    swprintf_s(buf, L"%016llX", h);
    return L"ProjProps_" + std::wstring(buf);
}

std::wstring EditText()
{
    if (!g_edit)
        return std::wstring();
    const int len = GetWindowTextLengthW(g_edit);
    std::wstring s(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(g_edit, s.data(), len + 1);
    s.resize(static_cast<size_t>(len));
    return s;
}

void SetEditText(const std::wstring &text)
{
    if (g_edit)
        SetWindowTextW(g_edit, text.c_str());
}

void SaveProps()
{
    if (g_root.empty() || !g_edit)
        return;
    StorageSetString(kStoreKey, PropKey(g_root).c_str(), EditText());
}

void UpdateInfo(const Probe &probe)
{
    if (!g_info)
        return;
    std::wstring s = Tr(L"检测：", L"Detected: ");
    if (probe.kind.empty())
        s += Tr(L"未识别（无 CMakeLists / .sln / .slnx / .vcxproj）",
                L"unknown (no CMakeLists / .sln / .slnx / .vcxproj)");
    else
    {
        s += probe.kind;
        if (!probe.file.empty())
            s += L" · " + LeafOf(probe.file);
        if (!probe.target.empty())
            s += L" · " + Tr(L"目标 ", L"target ") + probe.target;
    }
    SetWindowTextW(g_info, s.c_str());
}

/* ------------------------------------------------------------------ */
/*  动作                                                               */
/* ------------------------------------------------------------------ */

int ComboKind()
{
    return g_kind ? static_cast<int>(SendMessageW(g_kind, CB_GETCURSEL, 0, 0)) : 0;
}

std::wstring ForcedKind()
{
    switch (ComboKind())
    {
    case 1: return L"cmake";
    case 2: return L"sln";
    case 3: return L"slnx";
    default: return std::wstring();
    }
}

std::wstring ComboText(HWND cb)
{
    if (!cb)
        return std::wstring();
    const int i = static_cast<int>(SendMessageW(cb, CB_GETCURSEL, 0, 0));
    if (i < 0)
        return std::wstring();
    wchar_t buf[64] = {};
    SendMessageW(cb, CB_GETLBTEXT, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(buf));
    return buf;
}

void SelectComboText(HWND cb, const std::wstring &text)
{
    if (!cb || text.empty())
        return;
    const int n = static_cast<int>(SendMessageW(cb, CB_GETCOUNT, 0, 0));
    for (int i = 0; i < n; ++i)
    {
        wchar_t buf[64] = {};
        SendMessageW(cb, CB_GETLBTEXT, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(buf));
        if (_wcsicmp(buf, text.c_str()) == 0)
        {
            SendMessageW(cb, CB_SETCURSEL, static_cast<WPARAM>(i), 0);
            return;
        }
    }
}

// 把属性文本里 `键=值` 那一行的值换掉（没这行就追加到末尾）。
void SetPropLine(std::wstring &text, const wchar_t *key, const std::wstring &val)
{
    const std::wstring prefix = std::wstring(key) + L"=";
    size_t pos = 0;
    while (pos <= text.size())
    {
        size_t eol = text.find(L'\n', pos);
        if (eol == std::wstring::npos)
            eol = text.size();
        if (eol >= pos && text.compare(pos, (std::min)(prefix.size(), eol - pos), prefix) == 0 &&
            eol - pos >= prefix.size())
        {
            text.replace(pos, eol - pos, prefix + val);
            return;
        }
        pos = eol + 1;
    }
    if (!text.empty() && text.back() != L'\n')
        text += L"\r\n";
    text += prefix + val + L"\r\n";
}

void SyncBarFromEdit()
{
    const Props p = ParseProps(EditText());
    SelectComboText(g_cfg, GetP(p, L"配置"));
    const std::wstring plat = GetP(p, L"平台");
    SelectComboText(g_plat, _wcsicmp(plat.c_str(), L"Win32") == 0 ? std::wstring(L"x86") : plat);
}

// 构建条上的配置/平台改了：同步进属性文本，并重算构建/清理命令。
void ApplyBarSelection()
{
    if (g_root.empty() || !g_edit)
        return;
    Props p = ParseProps(EditText());
    const std::wstring cfg = ComboText(g_cfg);
    const std::wstring plat = ComboText(g_plat);
    if (!cfg.empty())
        SetP(p, L"配置", cfg);
    if (!plat.empty())
        SetP(p, L"平台", plat);

    std::wstring text = EditText();
    if (!cfg.empty())
        SetPropLine(text, L"配置", cfg);
    if (!plat.empty())
        SetPropLine(text, L"平台", plat);
    if (!GetP(p, L"类型").empty())
    {
        const std::wstring buildCmd = ComposeBuild(p);
        const std::wstring cleanCmd = ComposeClean(p);
        if (!buildCmd.empty())
            SetPropLine(text, L"构建命令", buildCmd);
        if (!cleanCmd.empty())
            SetPropLine(text, L"清理命令", cleanCmd);
    }
    SetEditText(text);
    SaveProps();
}

void Regenerate()
{
    if (g_root.empty())
        return;
    const Probe probe = Detect(g_root, ForcedKind());
    SetEditText(MakeText(probe));
    UpdateInfo(probe);
    SaveProps();
}

void ApplyPropsTheme()
{
    g_editBg = IsDarkMode() ? RGB(30, 31, 35) : RGB(255, 255, 255);
    g_editFg = IsDarkMode() ? RGB(226, 228, 232) : RGB(24, 26, 30);
    if (g_editBrush)
        DeleteObject(g_editBrush);
    g_editBrush = CreateSolidBrush(g_editBg);
}

} // namespace

/* ------------------------------------------------------------------ */
/*  对外接口                                                           */
/* ------------------------------------------------------------------ */

int BuildPropsHeight(int panelHeight)
{
    int h = panelHeight * 2 / 5;
    if (h < 220)
        h = 220;
    const int cap = panelHeight - 170;
    if (h > cap)
        h = cap;
    if (h < 120)
        h = 120;
    return h;
}

void BuildPropsCreate(HWND panel)
{
    g_panel = panel;
    HFONT f = UiFont();

    g_kind = CreateWindowExW(0, L"COMBOBOX", L"",
                             WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 8, 0, 120, 200,
                             panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdKind)), nullptr, nullptr);
    SendMessageW(g_kind, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(Tr(L"自动检测", L"Auto detect").c_str()));
    SendMessageW(g_kind, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"CMake"));
    SendMessageW(g_kind, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"MSBuild .sln"));
    SendMessageW(g_kind, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"MSBuild .slnx"));
    SendMessageW(g_kind, CB_SETCURSEL, 0, 0);

    g_info = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_READONLY | ES_AUTOHSCROLL,
                             8, 0, 120, 20, panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdInfo)),
                             nullptr, nullptr);

    g_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                             WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL,
                             8, 0, 120, 100, panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEdit)),
                             nullptr, nullptr);

    g_btnBuild = CreateWindowExW(0, L"BUTTON", Tr(L"构建", L"Build").c_str(),
                                 WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 8, 0, 80, 26, panel,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdBuild)), nullptr, nullptr);
    g_btnClean = CreateWindowExW(0, L"BUTTON", Tr(L"清理", L"Clean").c_str(),
                                 WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 8, 0, 80, 26, panel,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdClean)), nullptr, nullptr);
    g_btnDetect = CreateWindowExW(0, L"BUTTON", Tr(L"重新检测", L"Re-detect").c_str(),
                                  WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 8, 0, 80, 26, panel,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdDetect)), nullptr, nullptr);

    // 顶部「一键构建产物」条：配置 / 平台 / 大按钮。
    g_cfg = CreateWindowExW(0, L"COMBOBOX", L"",
                            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 8, 4, 90, 160,
                            panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdCfg)), nullptr, nullptr);
    SendMessageW(g_cfg, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Debug"));
    SendMessageW(g_cfg, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Release"));
    SendMessageW(g_cfg, CB_SETCURSEL, 0, 0);

    g_plat = CreateWindowExW(0, L"COMBOBOX", L"",
                             WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 104, 4, 74, 160,
                             panel, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdPlat)), nullptr, nullptr);
    SendMessageW(g_plat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"x64"));
    SendMessageW(g_plat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"x86"));
    SendMessageW(g_plat, CB_SETCURSEL, 0, 0);

    g_auto = CreateWindowExW(0, L"BUTTON", Tr(L"▶ 构建产物", L"▶ Build artifacts").c_str(),
                             WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 182, 4, 120, 28, panel,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdAuto)), nullptr, nullptr);

    for (HWND h : {g_kind, g_info, g_edit, g_btnBuild, g_btnClean, g_btnDetect, g_cfg, g_plat, g_auto})
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);

    ApplyPropsTheme();
}

void BuildPropsLayout(int w, int h)
{
    if (!g_panel)
        return;
    const int propsH = BuildPropsHeight(h);
    const int top = h - propsH;

    MoveWindow(g_kind, 8, top + 8, w - 16, 26, TRUE);
    MoveWindow(g_info, 8, top + 38, w - 16, 20, TRUE);

    const int btnW = (w - 16 - 8) / 3;
    MoveWindow(g_btnBuild, 8, top + 62, btnW, 26, TRUE);
    MoveWindow(g_btnClean, 8 + btnW + 4, top + 62, btnW, 26, TRUE);
    MoveWindow(g_btnDetect, 8 + (btnW + 4) * 2, top + 62, btnW, 26, TRUE);

    const int editY = top + 94;
    const int editH = h - editY - 6;
    MoveWindow(g_edit, 8, editY, w - 16, editH > 20 ? editH : 20, TRUE);
}

int BuildPropsBarHeight()
{
    return 38;
}

void BuildPropsBarLayout(int w, int y)
{
    if (!g_panel)
        return;
    const int cfgW = 92;
    const int platW = 76;
    const int x0 = 6;
    const int btnX = x0 + cfgW + 6 + platW + 6;
    int btnW = w - btnX - 6;
    if (btnW < 90)
        btnW = 90;

    MoveWindow(g_cfg, x0, y + 5, cfgW, 26, TRUE);
    MoveWindow(g_plat, x0 + cfgW + 6, y + 5, platW, 26, TRUE);
    MoveWindow(g_auto, btnX, y + 4, btnW, 28, TRUE);
}

void BuildPropsShow(bool visible)
{
    for (HWND h : {g_kind, g_info, g_edit, g_btnBuild, g_btnClean, g_btnDetect, g_cfg, g_plat, g_auto})
    {
        if (h)
            ShowWindow(h, visible ? SW_SHOW : SW_HIDE);
    }
}

void BuildPropsDestroy()
{
    if (g_editBrush)
    {
        DeleteObject(g_editBrush);
        g_editBrush = nullptr;
    }
    g_panel = nullptr;
    g_kind = nullptr;
    g_info = nullptr;
    g_edit = nullptr;
    g_btnBuild = nullptr;
    g_btnClean = nullptr;
    g_btnDetect = nullptr;
    g_cfg = nullptr;
    g_plat = nullptr;
    g_auto = nullptr;
}

void BuildPropsSetRoot(const std::wstring &root)
{
    g_root = root;
    if (g_root.empty())
    {
        SetEditText(L"");
        SetWindowTextW(g_info, L"");
        SelectComboText(g_cfg, L"Debug");
        SelectComboText(g_plat, L"x64");
        return;
    }

    SendMessageW(g_kind, CB_SETCURSEL, 0, 0);

    std::wstring saved;
    if (StorageGetString(kStoreKey, PropKey(g_root).c_str(), &saved) && !saved.empty())
    {
        SetEditText(saved);
        UpdateInfo(Detect(g_root, std::wstring()));
        SyncBarFromEdit();
        return;
    }
    Regenerate();
    SyncBarFromEdit();
}

void BuildPropsClear()
{
    SaveProps();
    g_root.clear();
    SetEditText(L"");
    if (g_info)
        SetWindowTextW(g_info, L"");
    SelectComboText(g_cfg, L"Debug");
    SelectComboText(g_plat, L"x64");
}

void BuildPropsDetect(HWND owner)
{
    if (g_root.empty())
    {
        MessageBoxW(owner, Tr(L"还没有打开工程文件夹。", L"No project folder is open.").c_str(),
                    Tr(L"工程属性", L"Project properties").c_str(), MB_ICONINFORMATION);
        return;
    }
    SendMessageW(g_kind, CB_SETCURSEL, 0, 0);
    const Probe probe = Detect(g_root, std::wstring());
    if (probe.kind.empty())
    {
        MessageBoxW(owner,
                    Tr(L"目录里没找到 CMakeLists.txt、*.sln、*.slnx 或 *.vcxproj。\n"
                       L"可以在属性里手动填「类型」和「构建命令」，或者用上面的下拉框指定。",
                       L"No CMakeLists.txt, *.sln, *.slnx or *.vcxproj found in this folder.\n"
                       L"Fill in the type and build command by hand, or pick one in the drop-down.")
                        .c_str(),
                    Tr(L"工程属性", L"Project properties").c_str(), MB_ICONINFORMATION);
        return;
    }
    Regenerate();
}

void BuildPropsBuildArtifacts(HWND owner)
{
    if (g_root.empty())
    {
        MessageBoxW(owner, Tr(L"还没有打开工程文件夹。", L"No project folder is open.").c_str(),
                    Tr(L"构建产物", L"Build artifacts").c_str(), MB_ICONINFORMATION);
        return;
    }

    std::wstring cfg = ComboText(g_cfg);
    if (cfg.empty())
        cfg = L"Debug";
    std::wstring plat = ComboText(g_plat);
    if (plat.empty())
        plat = L"x64";

    const Probe probe = Detect(g_root, ForcedKind());
    Props p = ParseProps(EditText());
    std::wstring kind = Lower(GetP(p, L"类型"));
    if (kind.empty())
        kind = Lower(probe.kind);
    if (kind.empty())
    {
        MessageBoxW(owner,
                    Tr(L"没认出工程类型，拼不出构建命令。\n先用下拉框指定 CMake / .sln / .slnx，或手动填「构建命令」。",
                       L"Project type unknown. Pick CMake / .sln / .slnx in the drop-down, or fill in the build command.")
                        .c_str(),
                    Tr(L"构建产物", L"Build artifacts").c_str(), MB_ICONWARNING);
        return;
    }

    SetP(p, L"类型", kind);
    SetP(p, L"配置", cfg);
    SetP(p, L"平台", plat);

    // Visual Studio 工程要 MSVC / MSBuild：找不到就先问，再打开「编译环境」去配。
    if (kind == L"sln" || kind == L"slnx" || kind == L"vcxproj")
    {
        if (FindMSBuild().empty())
        {
            const int r = MessageBoxW(
                owner,
                Tr(L"这个工程是 Visual Studio 工程，但本机没找到 MSVC / MSBuild。\n\n"
                   L"是否现在打开「编译环境」自动检测并配置 MSVC？（本机已装 Visual Studio 会直接认出来，"
                   L"没有的话可以在那里安装 C++ 工具集，下载的编译器也放在程序旁的 cp 目录里）",
                   L"This is a Visual Studio project but no MSVC / MSBuild was found.\n\n"
                   L"Open the compiler manager now to detect / set up MSVC? (An installed Visual Studio is picked up "
                   L"automatically, and downloaded toolchains live in the cp folder next to the program.)")
                    .c_str(),
                Tr(L"构建产物 · 缺少 MSVC", L"Build artifacts · MSVC missing").c_str(),
                MB_YESNO | MB_ICONWARNING);
            if (r == IDYES)
                ShowToolchainWindow(owner);

            if (FindMSBuild().empty())
            {
                MessageBoxW(owner,
                            Tr(L"仍然没找到 MSVC / MSBuild，构建没有开始。\n"
                               L"办法：装 Visual Studio 时勾上「使用 C++ 的桌面开发」，或在「编译环境」里选 MSVC / 指定 cl.exe。",
                               L"Still no MSVC / MSBuild — the build was not started.\n"
                               L"Install the \"Desktop development with C++\" workload, or pick MSVC in the compiler manager.")
                                .c_str(),
                            Tr(L"构建产物", L"Build artifacts").c_str(), MB_ICONWARNING);
                return;
            }
        }
    }

    const std::wstring cmd = ComposeBuild(p);
    if (cmd.empty())
    {
        MessageBoxW(owner, Tr(L"拼不出构建命令，请检查属性里的解决方案 / 目标。",
                              L"No build command. Check the solution / target fields.")
                          .c_str(),
                    Tr(L"构建产物", L"Build artifacts").c_str(), MB_ICONWARNING);
        return;
    }

    std::wstring text = EditText();
    SetPropLine(text, L"类型", kind);
    SetPropLine(text, L"配置", cfg);
    SetPropLine(text, L"平台", plat);
    SetPropLine(text, L"构建命令", cmd);
    SetEditText(text);
    SaveProps();

    ConsoleRunLineIn(cmd, g_root);
}

std::wstring BuildPropsGetConfig()
{
    std::wstring s = ComboText(g_cfg);
    return s.empty() ? std::wstring(L"Debug") : s;
}

std::wstring BuildPropsGetPlatform()
{
    std::wstring s = ComboText(g_plat);
    return s.empty() ? std::wstring(L"x64") : s;
}

void BuildPropsSetSelection(const std::wstring &cfg, const std::wstring &plat)
{
    if (!g_cfg || !g_plat)
        return;
    SelectComboText(g_cfg, cfg.empty() ? std::wstring(L"Debug") : cfg);
    SelectComboText(g_plat, plat.empty() ? std::wstring(L"x64") : plat);
    ApplyBarSelection();
}

void BuildPropsBuild(HWND owner, bool clean)
{
    if (g_root.empty())
    {
        MessageBoxW(owner, Tr(L"还没有打开工程文件夹。", L"No project folder is open.").c_str(),
                    Tr(L"工程属性", L"Project properties").c_str(), MB_ICONINFORMATION);
        return;
    }

    Props p = ParseProps(EditText());
    if (GetP(p, L"类型").empty())
    {
        Regenerate();
        p = ParseProps(EditText());
    }

    std::wstring cmd = clean ? GetP(p, L"清理命令") : GetP(p, L"构建命令");
    if (cmd.empty())
        cmd = clean ? ComposeClean(p) : ComposeBuild(p);
    if (cmd.empty())
    {
        MessageBoxW(owner,
                    Tr(L"没认出工程类型，也没有可用的构建命令。\n"
                       L"请先用「重新检测」，或在属性里手动填写「类型」与「构建命令」。",
                       L"No build command. Use Re-detect, or fill in type and build command manually.")
                        .c_str(),
                    Tr(L"工程属性", L"Project properties").c_str(), MB_ICONWARNING);
        return;
    }

    SaveProps();
    ConsoleRunLineIn(cmd, g_root);
}

bool BuildPropsCommand(HWND owner, WPARAM wParam)
{
    const int id = static_cast<int>(LOWORD(wParam));
    const int code = static_cast<int>(HIWORD(wParam));

    if ((id == kIdCfg || id == kIdPlat) && code == CBN_SELCHANGE)
    {
        ApplyBarSelection();
        return true;
    }
    if (id == kIdAuto)
    {
        BuildPropsBuildArtifacts(owner);
        return true;
    }
    if (id == kIdKind && code == CBN_SELCHANGE)
    {
        if (!g_root.empty())
            Regenerate();
        return true;
    }
    if (id == kIdBuild)
    {
        BuildPropsBuild(owner, false);
        return true;
    }
    if (id == kIdClean)
    {
        BuildPropsBuild(owner, true);
        return true;
    }
    if (id == kIdDetect)
    {
        BuildPropsDetect(owner);
        return true;
    }
    return false;
}

bool BuildPropsCtlColor(HWND child, HDC dc, HBRUSH *out)
{
    if (!out)
        return false;
    if (child == g_edit || child == g_info)
    {
        SetTextColor(dc, g_editFg);
        SetBkColor(dc, g_editBg);
        if (g_editBrush)
            *out = g_editBrush;
        return true;
    }
    return false;
}

void BuildPropsApplyTheme()
{
    ApplyPropsTheme();
    if (g_panel)
    {
        InvalidateRect(g_edit, nullptr, TRUE);
        InvalidateRect(g_info, nullptr, TRUE);
    }
}
