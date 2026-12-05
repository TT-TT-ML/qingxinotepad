#include "toolchains.h"
#include "netlib.h"
#include "syntax.h"
#include "core/storage.h"

#include <windows.h>
#include <string>
#include <vector>
#include <algorithm>

#define COMP_KEY L"Software\\LegacyNotepad"
#define COMP_ROOT_VALUE L"CompilerRoot"

/* ------------------------------------------------------------------ */
/*  Small helpers                                                      */
/* ------------------------------------------------------------------ */

static std::wstring Join(const std::wstring &a, const std::wstring &b)
{
    if (a.empty())
        return b;
    if (b.empty())
        return a;
    if (a.back() == L'\\' || a.back() == L'/')
        return a + b;
    return a + L"\\" + b;
}

static bool DirExists(const std::wstring &path)
{
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

static bool FileExists(const std::wstring &path)
{
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static bool MakeDirs(const std::wstring &path)
{
    if (path.empty())
        return false;
    if (DirExists(path))
        return true;
    std::wstring parent = path;
    while (!parent.empty() && (parent.back() == L'\\' || parent.back() == L'/'))
        parent.pop_back();
    const size_t slash = parent.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash > 1)
        MakeDirs(parent.substr(0, slash));
    return CreateDirectoryW(path.c_str(), nullptr) != 0 || DirExists(path);
}

static std::wstring WideFromUtf8(const std::string &s)
{
    if (s.empty())
        return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0)
    {
        n = MultiByteToWideChar(CP_ACP, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        if (n <= 0)
            return L"";
        std::wstring w(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_ACP, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
        return w;
    }
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

// Version strings become folder names, so whatever the vendor uses for a tag
// ("v22.12.0", "15.1.0-13.0.0-msvcrt-r1", "21-latest") has to be made safe.
static std::wstring SanitizeName(const std::wstring &s)
{
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t c : s)
    {
        if (c < 32 || wcschr(L"\\/:*?\"<>|", c))
            out.push_back(L'_');
        else
            out.push_back(c);
    }
    std::wstring trimmed = out;
    while (!trimmed.empty() && (trimmed.back() == L'.' || trimmed.back() == L' '))
        trimmed.pop_back();
    if (trimmed.empty())
        trimmed = L"latest";
    return trimmed;
}

static std::wstring StripLeadingV(const std::wstring &s)
{
    if (s.size() > 1 && (s[0] == L'v' || s[0] == L'V') && iswdigit(s[1]))
        return s.substr(1);
    return s;
}

/* ------------------------------------------------------------------ */
/*  Minimal JSON scanning (we only need version numbers and URLs)       */
/* ------------------------------------------------------------------ */

static bool JsonStringAfter(const std::string &src, const std::string &key, std::string &out,
                            size_t from = 0)
{
    const std::string needle = "\"" + key + "\"";
    size_t p = src.find(needle, from);
    while (p != std::string::npos)
    {
        size_t q = p + needle.size();
        while (q < src.size() && (src[q] == ' ' || src[q] == '\t' || src[q] == '\r' || src[q] == '\n'))
            ++q;
        if (q < src.size() && src[q] == ':')
        {
            ++q;
            while (q < src.size() && (src[q] == ' ' || src[q] == '\t' || src[q] == '\r' || src[q] == '\n'))
                ++q;
            if (q < src.size() && src[q] == '"')
            {
                ++q;
                const size_t end = src.find('"', q);
                if (end == std::string::npos)
                    return false;
                out = src.substr(q, end - q);
                return true;
            }
            return false;
        }
        p = src.find(needle, p + needle.size());
    }
    return false;
}

// 取 "key": [ "第一项", ... ] 里的第一项
static bool JsonArrayFirstString(const std::string &src, const std::string &key, std::string &out)
{
    const size_t k = src.find("\"" + key + "\"");
    if (k == std::string::npos)
        return false;
    const size_t lb = src.find('[', k);
    if (lb == std::string::npos)
        return false;
    const size_t q1 = src.find('"', lb);
    if (q1 == std::string::npos)
        return false;
    const size_t q2 = src.find('"', q1 + 1);
    if (q2 == std::string::npos)
        return false;
    out = src.substr(q1 + 1, q2 - q1 - 1);
    return true;
}

static void CollectUrls(const std::string &src, std::vector<std::string> &urls)
{
    const std::string needle = "\"browser_download_url\":\"";
    size_t p = 0;
    while ((p = src.find(needle, p)) != std::string::npos)
    {
        p += needle.size();
        const size_t end = src.find('"', p);
        if (end == std::string::npos)
            break;
        urls.push_back(src.substr(p, end - p));
        p = end;
    }
}

static int CompareVersion(const std::wstring &a, const std::wstring &b)
{
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size())
    {
        long long va = 0, vb = 0;
        while (i < a.size() && !iswdigit(a[i]))
            ++i;
        while (j < b.size() && !iswdigit(b[j]))
            ++j;
        size_t i0 = i, j0 = j;
        while (i < a.size() && iswdigit(a[i]))
            va = va * 10 + (a[i++] - L'0');
        while (j < b.size() && iswdigit(b[j]))
            vb = vb * 10 + (b[j++] - L'0');
        if (i0 == i && j0 == j)
            break;
        if (va != vb)
            return va < vb ? -1 : 1;
    }
    return 0;
}

static std::wstring BytesToWideText(const std::string &s)
{
    return WideFromUtf8(s);
}

/* ------------------------------------------------------------------ */
/*  Root                                                               */
/* ------------------------------------------------------------------ */

std::wstring ToolchainDefaultRoot()
{
    return Join(StorageExeDir(), L"cp");
}

static std::wstring g_rootCache;
static bool g_rootLoaded = false;

std::wstring ToolchainRoot()
{
    if (g_rootLoaded)
        return g_rootCache;
    std::wstring saved;
    if (StorageGetString(COMP_KEY, COMP_ROOT_VALUE, &saved) && !saved.empty())
        g_rootCache = saved;
    else
        g_rootCache = ToolchainDefaultRoot();
    g_rootLoaded = true;
    return g_rootCache;
}

void ToolchainSetRoot(const std::wstring &dir)
{
    std::wstring value = dir;
    while (!value.empty() && (value.back() == L'\\' || value.back() == L'/'))
        value.pop_back();
    if (value == ToolchainDefaultRoot())
        StorageSetString(COMP_KEY, COMP_ROOT_VALUE, L"");
    else
        StorageSetString(COMP_KEY, COMP_ROOT_VALUE, value);
    g_rootLoaded = false;
    g_rootCache.clear();
}

/* ------------------------------------------------------------------ */
/*  Recipes                                                            */
/* ------------------------------------------------------------------ */

struct Recipe
{
    const wchar_t *lang;
    const wchar_t *vendor;
};

static const Recipe kRecipes[] = {
    {L"cpp", L"MinGW-w64"},
    {L"cpp", L"LLVM"},
    {L"c", L"MinGW-w64"},
    {L"c", L"LLVM"},
    {L"objc", L"LLVM"},
    {L"py", L"Python"},
    {L"js", L"Node.js"},
    {L"go", L"Go"},
    {L"zig", L"Zig"},
    {L"java", L"Adoptium"},
    {L"kotlin", L"JetBrains"},
    {L"php", L"PHP"},
    {L"dart", L"Dart"},
};

std::vector<ToolVendor> ToolchainVendorList()
{
    std::vector<ToolVendor> out;
    for (const Recipe &r : kRecipes)
    {
        ToolVendor v;
        v.lang = r.lang;
        v.vendor = r.vendor;
        out.push_back(v);
    }
    return out;
}

std::wstring ToolchainLanguageName(const std::wstring &lang)
{
    for (int i = 0; i < LanguageCount(); ++i)
    {
        const LanguageDef *L = LanguageByIndex(i);
        if (L && L->id && lang == L->id)
            return L->display ? L->display : lang;
    }
    return lang;
}

/* ------------------------------------------------------------------ */
/*  Executable detection                                               */
/* ------------------------------------------------------------------ */

static bool FindFileRecursive(const std::wstring &dir, const std::wstring &name,
                              int depthLeft, std::wstring &found)
{
    if (depthLeft < 0 || !DirExists(dir))
        return false;
    const std::wstring direct = Join(dir, name);
    if (FileExists(direct))
    {
        found = direct;
        return true;
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(Join(dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    std::vector<std::wstring> subdirs;
    do
    {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && wcscmp(fd.cFileName, L".") != 0 &&
            wcscmp(fd.cFileName, L"..") != 0)
            subdirs.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(subdirs.begin(), subdirs.end());
    for (const std::wstring &sub : subdirs)
        if (FindFileRecursive(Join(dir, sub), name, depthLeft - 1, found))
            return true;
    return false;
}

static void ExeCandidates(const std::wstring &lang, std::vector<std::wstring> &names)
{
    if (lang == L"cpp")
    {
        names.push_back(L"g++.exe");
        names.push_back(L"clang++.exe");
    }
    else if (lang == L"c")
    {
        names.push_back(L"gcc.exe");
        names.push_back(L"clang.exe");
    }
    else if (lang == L"objc")
    {
        names.push_back(L"clang.exe");
    }
    else if (lang == L"py")
    {
        names.push_back(L"python.exe");
    }
    else if (lang == L"js")
    {
        names.push_back(L"node.exe");
    }
    else if (lang == L"go")
    {
        names.push_back(L"go.exe");
    }
    else if (lang == L"zig")
    {
        names.push_back(L"zig.exe");
    }
    else if (lang == L"java")
    {
        names.push_back(L"javac.exe");
    }
    else if (lang == L"kotlin")
    {
        names.push_back(L"kotlinc.bat");
        names.push_back(L"kotlinc");
    }
    else if (lang == L"php")
    {
        names.push_back(L"php.exe");
    }
    else if (lang == L"dart")
    {
        names.push_back(L"dart.exe");
    }
    else if (lang == L"rust")
    {
        names.push_back(L"rustc.exe");
    }
    else if (lang == L"cs")
    {
        names.push_back(L"csc.exe");
    }
    else if (lang == L"lua")
    {
        names.push_back(L"lua.exe");
    }
    else if (lang == L"ruby")
    {
        names.push_back(L"ruby.exe");
    }
}

std::wstring ToolchainFindExe(const std::wstring &lang, const std::wstring &root)
{
    std::vector<std::wstring> names;
    ExeCandidates(lang, names);
    for (const std::wstring &n : names)
    {
        std::wstring found;
        if (FindFileRecursive(root, n, 6, found))
            return found;
    }
    return L"";
}

/* ------------------------------------------------------------------ */
/*  Compile command templates                                          */
/* ------------------------------------------------------------------ */

std::wstring ToolchainCommandFor(const std::wstring &lang, const std::wstring &exe)
{
    if (exe.empty())
        return L"";
    const std::wstring q = L"\"" + exe + L"\"";
    if (lang == L"cpp")
        return q + L" -std=c++17 -O2 \"{file}\" -o \"{out}\"";
    if (lang == L"c")
        return q + L" -std=c11 -O2 \"{file}\" -o \"{out}\"";
    if (lang == L"objc")
        return q + L" -fobjc-arc \"{file}\" -o \"{out}\"";
    if (lang == L"py" || lang == L"js" || lang == L"php")
        return q + L" \"{file}\"";
    if (lang == L"go")
        return q + L" build -o \"{out}\" \"{file}\"";
    if (lang == L"zig")
        return q + L" build-exe \"{file}\" -femit-bin=\"{out}\"";
    if (lang == L"java")
        return q + L" -encoding UTF-8 \"{file}\"";
    if (lang == L"kotlin")
        return q + L" \"{file}\" -include-runtime -d \"{out}.jar\"";
    if (lang == L"dart")
        return q + L" run \"{file}\"";
    if (lang == L"rust")
        return q + L" \"{file}\" -o \"{out}\"";
    return L"";
}

/* ------------------------------------------------------------------ */
/*  Scanning                                                           */
/* ------------------------------------------------------------------ */

static void ListDirs(const std::wstring &dir, std::vector<std::wstring> &out)
{
    out.clear();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(Join(dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && wcscmp(fd.cFileName, L".") != 0 &&
            wcscmp(fd.cFileName, L"..") != 0)
            out.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(out.begin(), out.end());
}

std::vector<ToolchainEntry> ToolchainScan()
{
    std::vector<ToolchainEntry> out;
    const std::wstring root = ToolchainRoot();
    std::vector<std::wstring> langs, vendors, versions;
    ListDirs(root, langs);
    for (const std::wstring &lang : langs)
    {
        ListDirs(Join(root, lang), vendors);
        for (const std::wstring &vendor : vendors)
        {
            ListDirs(Join(Join(root, lang), vendor), versions);
            for (const std::wstring &version : versions)
            {
                ToolchainEntry e;
                e.lang = lang;
                e.vendor = vendor;
                e.version = version;
                e.root = Join(Join(Join(root, lang), vendor), version);
                e.exe = ToolchainFindExe(lang, e.root);
                out.push_back(e);
            }
        }
    }
    return out;
}

/* ------------------------------------------------------------------ */
/*  Delete                                                             */
/* ------------------------------------------------------------------ */

static void RemoveTree(const std::wstring &dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(Join(dir, L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
                continue;
            const std::wstring child = Join(dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveTree(child);
            else
            {
                SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

bool ToolchainDelete(const std::wstring &root, std::wstring &err)
{
    if (root.empty() || !DirExists(root))
    {
        err = L"目录不存在或已被删除。";
        return false;
    }
    // 只允许删除 root 下面的版本目录，避免误删别处
    std::wstring base = ToolchainRoot();
    while (!base.empty() && (base.back() == L'\\' || base.back() == L'/'))
        base.pop_back();
    if (_wcsicmp(root.c_str(), base.c_str()) == 0 || root.size() <= base.size() + 1 ||
        _wcsnicmp(root.c_str(), base.c_str(), base.size()) != 0)
    {
        err = L"拒绝删除编译器根目录之外的路径。";
        return false;
    }
    RemoveTree(root);
    if (DirExists(root))
    {
        err = L"删除失败，可能仍有进程占用其中的文件。";
        return false;
    }
    err.clear();
    return true;
}

/* ------------------------------------------------------------------ */
/*  Unpacking                                                          */
/* ------------------------------------------------------------------ */

static bool RunProcess(const std::wstring &cmd, const std::wstring &workDir, DWORD timeoutMs)
{
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        workDir.empty() ? nullptr : workDir.c_str(), &si, &pi))
        return false;
    const DWORD wait = WaitForSingleObject(pi.hProcess, timeoutMs);
    if (wait == WAIT_TIMEOUT)
        TerminateProcess(pi.hProcess, 1);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return wait != WAIT_TIMEOUT && code == 0;
}

static std::wstring SystemTool(const wchar_t *name)
{
    wchar_t windir[MAX_PATH] = {};
    if (GetWindowsDirectoryW(windir, MAX_PATH) == 0)
        return std::wstring(name);
    return Join(Join(windir, L"System32"), name);
}

// 解压目录里只有一个子目录时（node-v22、go、zig 都是这样），把内容提上来，
// 让最终的目录结构统一成 <version>/bin/...。
static void FlattenSingleChild(const std::wstring &dir)
{
    for (int guard = 0; guard < 4; ++guard)
    {
        std::vector<std::wstring> dirs, files;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(Join(dir, L"*").c_str(), &fd);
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
        if (dirs.size() != 1 || !files.empty())
            return;
        const std::wstring inner = Join(dir, dirs[0]);
        std::vector<std::wstring> children;
        HANDLE j = FindFirstFileW(Join(inner, L"*").c_str(), &fd);
        if (j != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
                    continue;
                children.push_back(fd.cFileName);
            } while (FindNextFileW(j, &fd));
            FindClose(j);
        }
        for (const std::wstring &c : children)
            MoveFileW(Join(inner, c).c_str(), Join(dir, c).c_str());
        RemoveDirectoryW(inner.c_str());
        if (DirExists(inner))
            return;
    }
}

static bool UnpackArchive(const std::wstring &archive, const std::wstring &dest, std::wstring &err)
{
    if (!MakeDirs(dest))
    {
        err = L"无法创建目标目录：" + dest;
        return false;
    }
    const std::wstring tar = SystemTool(L"tar.exe");
    const std::wstring cmd = L"\"" + tar + L"\" -xf \"" + archive + L"\" -C \"" + dest + L"\"";
    if (!FileExists(tar) || !RunProcess(cmd, dest, 30u * 60u * 1000u))
    {
        err = L"解压失败（需要 Windows 自带的 tar.exe）。压缩包：" + archive;
        return false;
    }
    FlattenSingleChild(dest);
    return true;
}

/* ------------------------------------------------------------------ */
/*  Release resolution                                                 */
/* ------------------------------------------------------------------ */

struct Release
{
    std::wstring version;
    std::wstring url;
};

static bool GetText(const std::wstring &url, std::string &body, std::wstring &err)
{
    if (NetGetString(url, body, err, 30000))
        return true;
    return false;
}

static bool PickUrl(const std::string &body, const std::vector<std::string> &must,
                    const std::vector<std::string> &mustNot, std::wstring &url)
{
    std::vector<std::string> urls;
    CollectUrls(body, urls);
    for (const std::string &u : urls)
    {
        bool ok = true;
        for (const std::string &m : must)
            if (u.find(m) == std::string::npos)
                ok = false;
        for (const std::string &n : mustNot)
            if (u.find(n) != std::string::npos)
                ok = false;
        if (ok)
        {
            url = BytesToWideText(u);
            return true;
        }
    }
    return false;
}

// winlibs 的标签是 16.2.0posix-23.1.3-14.0.0-ucrt-r3 这种，目录名只留关键信息：
// 16.2.0-ucrt-r3
static std::wstring MingwTagToVersion(const std::wstring &tag)
{
    std::wstring v = StripLeadingV(tag);
    std::wstring gcc = v;
    for (const wchar_t *mark : {L"posix", L"mcf", L"win32"})
    {
        const size_t p = v.find(mark);
        if (p != std::wstring::npos && p < gcc.size())
            gcc = v.substr(0, p);
    }
    std::wstring rt = L"ucrt";
    if (v.find(L"ucrt") != std::wstring::npos)
        rt = L"ucrt";
    else if (v.find(L"msvcrt") != std::wstring::npos)
        rt = L"msvcrt";
    std::wstring out = gcc + L"-" + rt;
    const size_t q = v.rfind(L"-r");
    if (q != std::wstring::npos && q + 2 < v.size())
        out += v.substr(q, 3); // -r3
    return SanitizeName(out);
}

static bool ResolveRelease(const std::wstring &lang, const std::wstring &vendor, Release &rel,
                           std::wstring &err)
{
    (void)lang; // 目前所有下载源都只按发行方区分，语言只影响解压后的探测
    std::string body;

    if (vendor == L"MinGW-w64")
    {
        if (!GetText(L"https://api.github.com/repos/brechtsanders/winlibs_mingw/releases/latest", body, err))
            return false;
        std::string tag;
        if (!JsonStringAfter(body, "tag_name", tag))
        {
            err = L"没拿到 MinGW-w64 的版本号。";
            return false;
        }
        rel.version = MingwTagToVersion(BytesToWideText(tag));
        if (!PickUrl(body, {"x86_64", "posix-seh", ".zip"}, {"llvm", "mcf", "sources"}, rel.url))
        {
            err = L"这个 MinGW-w64 版本里没有找到 Windows x64 的 zip 包。";
            return false;
        }
        return true;
    }

    if (vendor == L"LLVM")
    {
        if (!GetText(L"https://api.github.com/repos/mstorsjo/llvm-mingw/releases/latest", body, err))
            return false;
        std::string tag;
        if (!JsonStringAfter(body, "tag_name", tag))
        {
            err = L"没拿到 LLVM/Clang 的版本号。";
            return false;
        }
        rel.version = SanitizeName(StripLeadingV(BytesToWideText(tag)));
        if (!PickUrl(body, {"ucrt-x86_64.zip"}, {"sha256"}, rel.url) &&
            !PickUrl(body, {"x86_64.zip"}, {"sha256", "ucrt"}, rel.url))
        {
            err = L"这个 LLVM/Clang 版本里没有找到 Windows x64 的 zip 包。";
            return false;
        }
        return true;
    }

    if (vendor == L"Python")
    {
        if (!GetText(L"https://www.python.org/ftp/python/", body, err))
            return false;
        std::wstring text = BytesToWideText(body);
        std::vector<std::wstring> versions;
        size_t p = 0;
        while ((p = text.find(L">3.", p)) != std::wstring::npos)
        {
            size_t start = p + 1;
            size_t end = text.find(L"/<", start);
            if (end == std::wstring::npos)
                break;
            std::wstring ver = text.substr(start, end - start);
            bool numeric = !ver.empty();
            int dots = 0;
            for (wchar_t c : ver)
            {
                if (c == L'.')
                    ++dots;
                else if (!iswdigit(c))
                    numeric = false;
            }
            if (numeric && dots == 2)
                versions.push_back(ver);
            p = end;
        }
        if (versions.empty())
        {
            err = L"没解析出 Python 的最新版本号。";
            return false;
        }
        std::sort(versions.begin(), versions.end(),
                  [](const std::wstring &a, const std::wstring &b) { return CompareVersion(a, b) > 0; });
        // ftp 上会有还没放出 Windows 嵌入包的预发布版本目录，逐个确认再选
        for (size_t i = 0; i < versions.size() && i < 6; ++i)
        {
            const std::wstring &ver = versions[i];
            const std::wstring leaf = L"python-" + ver + L"-embed-amd64.zip";
            std::string listing;
            std::wstring ignored;
            if (!GetText(L"https://www.python.org/ftp/python/" + ver + L"/", listing, ignored))
                continue;
            if (BytesToWideText(listing).find(leaf) == std::wstring::npos)
                continue;
            rel.version = ver;
            rel.url = L"https://www.python.org/ftp/python/" + ver + L"/" + leaf;
            return true;
        }
        err = L"没找到带 Windows x64 嵌入包的 Python 版本。";
        return false;
    }

    if (vendor == L"Node.js")
    {
        if (!GetText(L"https://nodejs.org/dist/index.json", body, err))
            return false;
        // index.json 是新的在前，但也会混着 -alpha / -rc，跳过带 '-' 的
        size_t pos = 0;
        std::string v;
        bool found = false;
        while (JsonStringAfter(body, "version", v, pos))
        {
            const size_t at = body.find("\"" + v + "\"", pos);
            pos = (at == std::string::npos) ? body.size() : at + v.size() + 2;
            if (v.find('-') == std::string::npos)
            {
                found = true;
                break;
            }
        }
        if (!found)
        {
            err = L"没解析出 Node.js 的最新稳定版本号。";
            return false;
        }
        const std::wstring ver = SanitizeName(StripLeadingV(BytesToWideText(v)));
        rel.version = ver;
        rel.url = L"https://nodejs.org/dist/v" + ver + L"/node-v" + ver + L"-win-x64.zip";
        return true;
    }

    if (vendor == L"Go")
    {
        if (!GetText(L"https://go.dev/dl/?mode=json", body, err))
            return false;
        std::string v;
        if (!JsonStringAfter(body, "version", v))
        {
            err = L"没解析出 Go 的最新版本号。";
            return false;
        }
        const std::wstring ver = BytesToWideText(v); // go1.27.4
        std::wstring plain = StripLeadingV(ver);
        if (plain.size() > 2 && plain[0] == L'g' && plain[1] == L'o')
            plain = plain.substr(2);
        rel.version = SanitizeName(plain);
        rel.url = L"https://go.dev/dl/" + ver + L".windows-amd64.zip";
        return true;
    }

    if (vendor == L"Zig")
    {
        if (!GetText(L"https://ziglang.org/download/index.json", body, err))
            return false;
        // 顶层键是版本号（也有 master 这种），挑最大的纯数字键，再在它的对象里找 win 包
        const std::wstring text = BytesToWideText(body);
        std::wstring picked, pickedUrl;
        for (size_t p = text.find(L'"'); p != std::wstring::npos; p = text.find(L'"', p + 1))
        {
            const size_t end = text.find(L'"', p + 1);
            if (end == std::wstring::npos)
                break;
            const std::wstring key = text.substr(p + 1, end - p - 1);
            p = end;
            bool numeric = !key.empty();
            for (wchar_t c : key)
                if (!iswdigit(c) && c != L'.')
                    numeric = false;
            if (!numeric || key.size() > 24)
                continue;

            std::string k;
            for (wchar_t ch : key)
                k.push_back(static_cast<char>(ch));
            const size_t sp = body.find("\"" + k + "\":");
            if (sp == std::string::npos)
                continue;
            std::string tb, url;
            const size_t win = body.find("\"x86_64-windows\"", sp);
            if (win == std::string::npos || win - sp > 40000)
                continue;
            if (!JsonStringAfter(body, "tarball", tb, win))
                continue;
            url = tb;
            if (url.find("x86_64-windows") == std::string::npos)
                continue;
            if (picked.empty() || CompareVersion(key, picked) > 0)
            {
                picked = key;
                pickedUrl = BytesToWideText(url);
            }
        }
        if (picked.empty())
        {
            err = L"Zig 的下载索引里没找到带 Windows x64 包的版本。";
            return false;
        }
        rel.version = picked;
        rel.url = pickedUrl;
        return true;
    }

    if (vendor == L"Adoptium")
    {
        if (!GetText(L"https://api.adoptium.net/v3/info/release_names?architecture=x64&image_type=jdk&os="
                     L"windows&page_size=1&sort_order=DESC&release_type=ga",
                     body, err))
            return false;
        std::string name;
        if (!JsonArrayFirstString(body, "releases", name))
        {
            err = L"没解析出 Adoptium JDK 的最新版本。";
            return false;
        }
        // jdk-27.0.1+4 -> 目录 jdk-27.0.1+4；请求地址里的 + 要写成 %2B
        const std::wstring ver = SanitizeName(BytesToWideText(name));
        std::wstring urlVer;
        for (wchar_t c : ver)
        {
            if (c == L'+')
                urlVer += L"%2B";
            else
                urlVer.push_back(c);
        }
        rel.version = ver;
        rel.url = L"https://api.adoptium.net/v3/binary/version/" + urlVer +
                  L"/windows/x64/jdk/hotspot/normal/eclipse?project=jdk";
        return true;
    }

    if (vendor == L"JetBrains")
    {
        if (!GetText(L"https://api.github.com/repos/JetBrains/kotlin/releases/latest", body, err))
            return false;
        std::string tag;
        if (!JsonStringAfter(body, "tag_name", tag))
        {
            err = L"没拿到 Kotlin 的版本号。";
            return false;
        }
        rel.version = SanitizeName(StripLeadingV(BytesToWideText(tag)));
        if (!PickUrl(body, {"kotlin-compiler", ".zip"}, {"sources", "sha256"}, rel.url))
        {
            err = L"这个 Kotlin 版本里没有找到编译器 zip 包。";
            return false;
        }
        return true;
    }

    if (vendor == L"PHP")
    {
        if (!GetText(L"https://windows.php.net/downloads/releases/", body, err))
            return false;
        // 列出所有 php-<ver>-nts-Win32-vsNN-x64.zip，取最大的版本号
        std::wstring text = BytesToWideText(body);
        std::wstring best, bestFile;
        size_t p = 0;
        while ((p = text.find(L"php-", p)) != std::wstring::npos)
        {
            size_t end = text.find(L".zip", p);
            if (end == std::wstring::npos)
                break;
            std::wstring file = text.substr(p, end + 4 - p);
            if (file.find(L"-nts-Win32-vs") != std::wstring::npos &&
                file.find(L"-x64.zip") != std::wstring::npos && file.size() > 8)
            {
                std::wstring ver = file.substr(4);
                ver = ver.substr(0, ver.find(L'-'));
                if (best.empty() || CompareVersion(ver, best) > 0)
                {
                    best = ver;
                    bestFile = file;
                }
            }
            p = end + 4;
        }
        if (best.empty())
        {
            err = L"没在 windows.php.net 上找到 NTS x64 的 zip 包。";
            return false;
        }
        rel.version = best;
        rel.url = L"https://windows.php.net/downloads/releases/" + bestFile;
        return true;
    }

    if (vendor == L"Dart")
    {
        if (!GetText(L"https://storage.googleapis.com/dart-archive/channels/stable/release/latest/VERSION",
                     body, err))
            return false;
        std::string v;
        if (!JsonStringAfter(body, "version", v))
        {
            err = L"没解析出 Dart 的最新版本号。";
            return false;
        }
        const std::wstring ver = SanitizeName(BytesToWideText(v));
        rel.version = ver;
        rel.url = L"https://storage.googleapis.com/dart-archive/channels/stable/release/" + ver +
                  L"/sdk/dartsdk-windows-x64-release.zip";
        return true;
    }

    err = L"这个语言暂时没有内置的下载源，请用「自定义…」指定编译器。";
    return false;
}

/* ------------------------------------------------------------------ */
/*  Download + install                                                 */
/* ------------------------------------------------------------------ */

static void Report(ToolchainProgressFn fn, void *ctx, int percent, const std::wstring &stage);

// 优先用 Windows 自带的 curl.exe 下载：它处理重定向、慢速镜像和断点重试都比 WinHTTP 稳，
// 进度按落地文件大小估算（总长度未知时 percent 传 -1，界面显示已下载多少 MB）。
static bool DownloadViaCurl(const std::wstring &url, const std::wstring &path,
                            ToolchainProgressFn progress, void *ctx)
{
    const std::wstring curl = SystemTool(L"curl.exe");
    const std::wstring cmd = L"\"" + curl + L"\" -L --fail --retry 3 --retry-delay 3 "
                             L"--connect-timeout 30 --speed-limit 1024 --speed-time 180 -o \"" +
                             path + L"\" \"" + url + L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &pi))
        return false;

    std::wstring lastStage;
    for (;;)
    {
        const DWORD w = WaitForSingleObject(pi.hProcess, 800);
        unsigned long long mb = 0;
        WIN32_FILE_ATTRIBUTE_DATA fa = {};
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa))
            mb = ((static_cast<unsigned long long>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow) /
                 (1024 * 1024);
        const std::wstring stage = L"下载中… " + std::to_wstring(mb) + L" MB";
        if (stage != lastStage)
        {
            lastStage = stage;
            Report(progress, ctx, -1, stage);
        }
        if (w != WAIT_TIMEOUT)
            break;
    }
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

static void Report(ToolchainProgressFn fn, void *ctx, int percent, const std::wstring &stage)
{
    if (fn)
        fn(ctx, percent, stage);
}

struct ProgressRelay
{
    ToolchainProgressFn fn = nullptr;
    void *ctx = nullptr;
};

static void DownloadProgress(void *ctx, unsigned long long got, unsigned long long total)
{
    ProgressRelay *relay = static_cast<ProgressRelay *>(ctx);
    if (!relay || !relay->fn)
        return;
    int percent = 10;
    if (total > 0)
        percent = static_cast<int>(10 + (got * 80) / total);
    if (percent > 90)
        percent = 90;
    relay->fn(relay->ctx, percent, L"下载中…");
}

bool ToolchainProbe(const std::wstring &lang, const std::wstring &vendor, std::wstring &version,
                    std::wstring &url, std::wstring &err)
{
    Release rel;
    if (!ResolveRelease(lang, vendor, rel, err))
        return false;
    version = rel.version;
    url = rel.url;
    return true;
}

bool ToolchainFetch(const std::wstring &lang, const std::wstring &vendor, ToolchainEntry &out,
                    std::wstring &err, ToolchainProgressFn progress, void *ctx)
{
    err.clear();
    Report(progress, ctx, 2, L"查询最新版本…");

    Release rel;
    if (!ResolveRelease(lang, vendor, rel, err))
        return false;
    if (rel.url.empty() || rel.version.empty())
    {
        err = L"没能解析出下载地址。";
        return false;
    }

    const std::wstring root = ToolchainRoot();
    const std::wstring target = Join(Join(Join(root, lang), vendor), rel.version);
    Report(progress, ctx, 8, L"准备下载 " + rel.version + L"…");

    // 压缩包放在根目录下的 .download 里：不占系统盘，也不跟已有版本混在一起
    const std::wstring dlDir = Join(root, L".download");
    MakeDirs(dlDir);
    const std::wstring archive = Join(dlDir, L"tc_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
                                                 std::to_wstring(GetTickCount64()) + L".zip");

    ProgressRelay relay;
    relay.fn = progress;
    relay.ctx = ctx;
    std::wstring dlErr;
    bool got = false;
    if (FileExists(SystemTool(L"curl.exe")))
        got = DownloadViaCurl(rel.url, archive, progress, ctx);
    if (!got)
        got = NetDownloadFile(rel.url, archive, dlErr, DownloadProgress, &relay, 0);
    if (!got)
    {
        err = L"下载失败：" + dlErr + L"\n地址：" + rel.url;
        DeleteFileW(archive.c_str());
        return false;
    }

    Report(progress, ctx, 92, L"解压安装…");
    if (DirExists(target))
        RemoveTree(target);
    if (!UnpackArchive(archive, target, err))
    {
        DeleteFileW(archive.c_str());
        RemoveTree(target);
        return false;
    }
    DeleteFileW(archive.c_str());

    out.lang = lang;
    out.vendor = vendor;
    out.version = rel.version;
    out.root = target;
    out.exe = ToolchainFindExe(lang, target);
    if (out.exe.empty())
    {
        err = L"压缩包解开了，但没在 " + target + L" 里找到该语言的编译器可执行文件。";
        Report(progress, ctx, 100, L"完成，但没有找到编译器");
        return false;
    }

    Report(progress, ctx, 100, L"完成：" + out.exe);
    return true;
}