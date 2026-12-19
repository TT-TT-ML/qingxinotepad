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

// 目录能不能写：先建出来，再落一个探针文件试试（Program Files 那种位置会失败）。
bool ToolchainDirWritable(const std::wstring &dir, std::wstring &err)
{
    err.clear();
    if (!MakeDirs(dir))
    {
        err = L"无法创建目录：" + dir;
        return false;
    }
    const std::wstring probe = Join(dir, L".write_probe");
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
        err = L"目录没有写权限：" + dir;
        return false;
    }
    CloseHandle(h);
    return true;
}

struct Recipe
{
    const wchar_t *lang;
    const wchar_t *vendor;
};

static const Recipe kRecipes[] = {
    {L"cpp", L"MSVC"},
    {L"cpp", L"MinGW-w64"},
    {L"cpp", L"LLVM"},
    {L"c", L"MSVC"},
    {L"c", L"MinGW-w64"},
    {L"c", L"LLVM"},
    {L"objc", L"LLVM"},
    {L"cs", L".NET"},
    {L"fsharp", L".NET"},
    {L"vb", L".NET"},
    {L"py", L"Python"},
    {L"js", L"Node.js"},
    {L"go", L"Go"},
    {L"rust", L"Rust"},
    {L"zig", L"Zig"},
    {L"nim", L"Nim"},
    {L"julia", L"Julia"},
    {L"haskell", L"GHC"},
    {L"java", L"Adoptium"},
    {L"kotlin", L"JetBrains"},
    {L"php", L"PHP"},
    {L"ruby", L"Ruby"},
    {L"perl", L"Strawberry"},
    {L"lua", L"Lua"},
    {L"dart", L"Dart"},
    {L"asm", L"NASM"},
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
        names.push_back(L"cl.exe");
    }
    else if (lang == L"c")
    {
        names.push_back(L"gcc.exe");
        names.push_back(L"clang.exe");
        names.push_back(L"cl.exe");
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
    else if (lang == L"cs" || lang == L"vb" || lang == L"fsharp")
    {
        names.push_back(L"dotnet.exe");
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
    else if (lang == L"perl")
    {
        names.push_back(L"perl.exe");
    }
    else if (lang == L"nim")
    {
        names.push_back(L"nim.exe");
    }
    else if (lang == L"julia")
    {
        names.push_back(L"julia.exe");
    }
    else if (lang == L"haskell")
    {
        names.push_back(L"ghc.exe");
    }
    else if (lang == L"asm")
    {
        names.push_back(L"nasm.exe");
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

// cl.exe 不能裸跑：先 call 它所在 Visual Studio 的 vcvars64.bat 把 INCLUDE/LIB 设好。
// cl.exe 一般在 <VS>\VC\Tools\MSVC\<ver>\bin\Hostx64\x64\，往上退五层就是 <VS>。
static std::wstring DirOf(const std::wstring &path)
{
    const size_t slash = path.find_last_of(L"\\/");
    return (slash == std::wstring::npos) ? std::wstring() : path.substr(0, slash);
}

static std::wstring LowerLeaf(const std::wstring &path)
{
    const size_t slash = path.find_last_of(L"\\/");
    std::wstring leaf = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
    for (wchar_t &c : leaf)
        c = static_cast<wchar_t>(towlower(c));
    return leaf;
}

static std::wstring MsvcWrapper(const std::wstring &exe, const std::wstring &clArgs)
{
    // 从 cl.exe 往上找装它的 Visual Studio 根目录（认 VC\Auxiliary\Build\vcvars64.bat）
    std::wstring dir = DirOf(exe);
    std::wstring vcvars;
    for (int i = 0; i < 9 && !dir.empty(); ++i)
    {
        const std::wstring probe = dir + L"\\VC\\Auxiliary\\Build\\vcvars64.bat";
        if (FileExists(probe))
        {
            vcvars = probe;
            break;
        }
        dir = DirOf(dir);
    }
    if (vcvars.empty())
        return L"\"" + exe + L"\" " + clArgs;
    return L"cmd /c \"\"" + vcvars + L"\" >nul && \"" + exe + L"\" " + clArgs + L"\"";
}

// .NET SDK 里 dotnet.exe 在根上，真正的编译器是 sdk\<ver>\Roslyn\bincore\csc.dll 之类。
static std::wstring DotnetCompilerCommand(const std::wstring &exe, const wchar_t *dll, const std::wstring &args)
{
    std::wstring found;
    if (FindFileRecursive(Join(DirOf(exe), L"sdk"), dll, 6, found))
        return L"\"" + exe + L"\" \"" + found + L"\" " + args;
    return L"\"" + exe + L"\" " + args;
}

std::wstring ToolchainCommandFor(const std::wstring &lang, const std::wstring &exe)
{
    if (exe.empty())
        return L"";
    const std::wstring leaf = LowerLeaf(exe);
    const bool isCl = leaf == L"cl.exe";
    if (isCl)
    {
        if (lang == L"c")
            return MsvcWrapper(exe, L"/nologo /O2 \"{file}\" /Fe:\"{out}\"");
        return MsvcWrapper(exe, L"/nologo /std:c++17 /EHsc /O2 \"{file}\" /Fe:\"{out}\"");
    }
    if (leaf == L"dotnet.exe")
    {
        if (lang == L"cs")
            return DotnetCompilerCommand(exe, L"csc.dll", L"/nologo /out:\"{out}\" \"{file}\"");
        if (lang == L"vb")
            return DotnetCompilerCommand(exe, L"vbc.dll", L"/nologo /out:\"{out}\" \"{file}\"");
        if (lang == L"fsharp")
            return DotnetCompilerCommand(exe, L"fsi.dll", L"\"{file}\"");
    }

    const std::wstring q = L"\"" + exe + L"\"";
    if (lang == L"cpp")
        return q + L" -std=c++17 -O2 \"{file}\" -o \"{out}\"";
    if (lang == L"c")
        return q + L" -std=c11 -O2 \"{file}\" -o \"{out}\"";
    if (lang == L"objc")
        return q + L" -fobjc-arc \"{file}\" -o \"{out}\"";
    if (lang == L"py" || lang == L"js" || lang == L"php" || lang == L"lua" || lang == L"ruby" ||
        lang == L"perl" || lang == L"julia")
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
    if (lang == L"nim")
        return q + L" c -o:\"{out}\" \"{file}\"";
    if (lang == L"haskell")
        return q + L" \"{file}\" -o \"{out}\"";
    if (lang == L"asm")
        return q + L" -f win64 \"{file}\" -o \"{out}.obj\"";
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

/* ------------------------------------------------------------------ */
/*  自定义（手动指定）的编译器                                          */
/*  列表里除了 cp 下的下载包和本机 MSVC，还要记住用户「自定义…」选过的 */
/*  任意目录，下次打开「编译环境」时仍然显示，并能直接设为编译命令。    */
/* ------------------------------------------------------------------ */

static std::wstring StripTrailingSlash(std::wstring s)
{
    while (!s.empty() && (s.back() == L'\\' || s.back() == L'/'))
        s.pop_back();
    return s;
}

static std::vector<ToolchainEntry> LoadCustomEntries()
{
    std::vector<ToolchainEntry> out;
    DWORD count = 0;
    if (!StorageGetDword(COMP_KEY, L"ToolchainCustomCount", &count))
        return out;
    for (DWORD i = 0; i < count; ++i)
    {
        std::wstring v;
        const std::wstring key = L"ToolchainCustom_" + std::to_wstring(i);
        if (!StorageGetString(COMP_KEY, key.c_str(), &v) || v.empty())
            continue;
        const size_t a = v.find(L'|');
        if (a == std::wstring::npos)
            continue;
        const size_t b = v.find(L'|', a + 1);
        if (b == std::wstring::npos)
            continue;
        ToolchainEntry e;
        e.lang = v.substr(0, a);
        e.root = StripTrailingSlash(v.substr(a + 1, b - a - 1));
        e.vendor = L"自定义";
        e.version.clear();
        e.exe = v.substr(b + 1);
        if (e.lang.empty() || e.root.empty() || !DirExists(e.root))
            continue; // 目录已被删掉/移走，就不再显示
        if (e.exe.empty() || !FileExists(e.exe))
            e.exe = ToolchainFindExe(e.lang, e.root);
        out.push_back(e);
    }
    return out;
}

static void SaveCustomEntries(const std::vector<ToolchainEntry> &list)
{
    DWORD old = 0;
    if (!StorageGetDword(COMP_KEY, L"ToolchainCustomCount", &old))
        old = 0;
    // 清掉旧键，避免残留的序号在下次读取时复活
    for (DWORD i = 0; i < old; ++i)
    {
        const std::wstring key = L"ToolchainCustom_" + std::to_wstring(i);
        StorageSetString(COMP_KEY, key.c_str(), std::wstring());
    }
    for (size_t i = 0; i < list.size(); ++i)
    {
        const ToolchainEntry &e = list[i];
        const std::wstring key = L"ToolchainCustom_" + std::to_wstring(i);
        StorageSetString(COMP_KEY, key.c_str(), e.lang + L"|" + e.root + L"|" + e.exe);
    }
    StorageSetDword(COMP_KEY, L"ToolchainCustomCount", static_cast<DWORD>(list.size()));
}

bool ToolchainIsCustomRoot(const std::wstring &root)
{
    if (root.empty())
        return false;
    const std::wstring norm = StripTrailingSlash(root);
    for (const ToolchainEntry &e : LoadCustomEntries())
        if (_wcsicmp(e.root.c_str(), norm.c_str()) == 0)
            return true;
    return false;
}

// 把用户手动选中的编译器目录记进列表；已经在 cp 根目录下的不重复记。
void ToolchainAddCustom(const std::wstring &lang, const std::wstring &dir, const std::wstring &exe)
{
    const std::wstring norm = StripTrailingSlash(dir);
    if (lang.empty() || norm.empty())
        return;
    if (!DirExists(norm))
        return;
    if (exe.empty() || GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES)
        return; // 记一条指向不存在文件的记录没有意义
    std::wstring base = StripTrailingSlash(ToolchainRoot());
    if (!base.empty() && norm.size() > base.size() &&
        _wcsnicmp(norm.c_str(), base.c_str(), base.size()) == 0 &&
        (norm[base.size()] == L'\\' || norm[base.size()] == L'/'))
        return; // 下载下来的包本来就会被扫到

    std::vector<ToolchainEntry> list = LoadCustomEntries();
    for (const ToolchainEntry &e : list)
        if (_wcsicmp(e.root.c_str(), norm.c_str()) == 0)
            return;
    ToolchainEntry e;
    e.lang = lang;
    e.root = norm;
    e.vendor = L"自定义";
    e.exe = exe;
    list.push_back(e);
    SaveCustomEntries(list);
}

// 只从列表里移除记录，不碰磁盘上的目录（那是用户自己的编译器）。
bool ToolchainRemoveCustom(const std::wstring &root)
{
    const std::wstring norm = StripTrailingSlash(root);
    std::vector<ToolchainEntry> list = LoadCustomEntries();
    std::vector<ToolchainEntry> keep;
    bool removed = false;
    for (const ToolchainEntry &e : list)
    {
        if (_wcsicmp(e.root.c_str(), norm.c_str()) == 0)
            removed = true;
        else
            keep.push_back(e);
    }
    if (removed)
        SaveCustomEntries(keep);
    return removed;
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
    // 本机已装的 Visual Studio（MSVC）也列进来，方便直接用上，不必再下一套
    std::wstring clExe, clVer;
    if (ToolchainDetectMsvc(clExe, clVer))
    {
        bool already = false;
        for (const ToolchainEntry &e : out)
            if (e.vendor == L"MSVC")
                already = true;
        if (!already)
        {
            std::wstring clDir = DirOf(clExe);
            for (int i = 0; i < 3 && !clDir.empty(); ++i)
                clDir = DirOf(clDir);
            ToolchainEntry e;
            e.lang = L"cpp";
            e.vendor = L"MSVC";
            e.version = clVer;
            e.root = clDir;
            e.exe = clExe;
            out.push_back(e);
        }
    }
    // 用户手动指定的编译器（任意目录）也列进来
    for (const ToolchainEntry &ce : LoadCustomEntries())
    {
        bool dup = false;
        for (const ToolchainEntry &e : out)
            if (_wcsicmp(e.root.c_str(), ce.root.c_str()) == 0)
                dup = true;
        if (!dup)
            out.push_back(ce);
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

static void ListDirs(const std::wstring &dir, std::vector<std::wstring> &out);

/* ------------------------------------------------------------------ */
/*  MSVC (installed Visual Studio, not downloaded)                     */
/* ------------------------------------------------------------------ */

static bool ReadWholeFile(const std::wstring &path, std::string &out)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(h, &size) || size.QuadPart <= 0 || size.QuadPart > (1 << 20))
    {
        CloseHandle(h);
        return false;
    }
    out.resize(static_cast<size_t>(size.QuadPart));
    DWORD got = 0;
    const BOOL ok = ReadFile(h, &out[0], static_cast<DWORD>(out.size()), &got, nullptr);
    CloseHandle(h);
    if (!ok)
        return false;
    out.resize(got);
    return true;
}

static std::wstring TrimW(const std::wstring &s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\r' || s[a] == L'\n' || s[a] == L'\t'))
        ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\r' || s[b - 1] == L'\n' || s[b - 1] == L'\t'))
        --b;
    return s.substr(a, b - a);
}

// 找本机 Visual Studio 里最新的 MSVC 工具集：返回 cl.exe 路径和工具集版本号。
bool ToolchainDetectMsvc(std::wstring &exe, std::wstring &version)
{
    exe.clear();
    version.clear();
    wchar_t pf86[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"ProgramFiles(x86)", pf86, MAX_PATH))
    {
        if (!GetEnvironmentVariableW(L"ProgramFiles", pf86, MAX_PATH))
            return false;
    }
    const std::wstring vswhere = std::wstring(pf86) + L"\\Microsoft Visual Studio\\Installer\\vswhere.exe";
    if (!FileExists(vswhere))
        return false;

    const std::wstring tmp = Join(Join(ToolchainRoot(), L".download"), L"vswhere.txt");
    MakeDirs(Join(ToolchainRoot(), L".download"));
    DeleteFileW(tmp.c_str());
    const std::wstring cmd = L"cmd /c \"\"" + vswhere +
                             L"\" -latest -prerelease -products * -requires "
                             L"Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > \"" +
                             tmp + L"\"\"";
    if (!RunProcess(cmd, L"", 60000))
        return false;
    std::string raw;
    if (!ReadWholeFile(tmp, raw))
        return false;
    DeleteFileW(tmp.c_str());
    const std::wstring vsRoot = TrimW(BytesToWideText(raw));
    if (vsRoot.empty())
        return false;

    std::vector<std::wstring> toolsets;
    ListDirs(vsRoot + L"\\VC\\Tools\\MSVC", toolsets);
    std::wstring best;
    for (const std::wstring &t : toolsets)
        if (best.empty() || CompareVersion(t, best) > 0)
            best = t;
    if (best.empty())
        return false;

    const std::wstring cl = vsRoot + L"\\VC\\Tools\\MSVC\\" + best + L"\\bin\\Hostx64\\x64\\cl.exe";
    if (!FileExists(cl))
        return false;
    exe = cl;
    version = best;
    return true;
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

    if (vendor == L"MSVC")
    {
        // MSVC 只能随 Visual Studio 安装，没法像 MinGW 那样解包即用：直接认本机已装的那套
        std::wstring exe, ver;
        if (!ToolchainDetectMsvc(exe, ver))
        {
            err = L"没在本机找到 Visual Studio 的 MSVC 工具集。请先安装 Visual Studio（勾选“使用 C++ 的"
                  L"桌面开发”），或者用「自定义…」直接指定 cl.exe。";
            return false;
        }
        rel.version = ver;
        rel.url = exe;
        return true;
    }

    if (vendor == L".NET")
    {
        if (!GetText(L"https://dotnetcli.blob.core.windows.net/dotnet/release-metadata/releases-index.json",
                     body, err))
            return false;
        std::string channel;
        if (!JsonStringAfter(body, "channel-version", channel))
        {
            err = L"没解析出 .NET 的版本channel。";
            return false;
        }
        const std::wstring ch = BytesToWideText(channel);
        if (!GetText(L"https://builds.dotnet.microsoft.com/dotnet/release-metadata/" + ch +
                         L"/releases.json",
                     body, err))
            return false;
        std::string sdk;
        if (!JsonStringAfter(body, "latest-sdk", sdk))
        {
            err = L"没解析出 .NET SDK 的最新版本。";
            return false;
        }
        const std::wstring ver = SanitizeName(BytesToWideText(sdk));
        rel.version = ver;
        rel.url = L"https://builds.dotnet.microsoft.com/dotnet/Sdk/" + ver + L"/dotnet-sdk-" + ver +
                  L"-win-x64.zip";
        return true;
    }

    if (vendor == L"Rust")
    {
        if (!GetText(L"https://static.rust-lang.org/dist/channel-rust-stable.toml", body, err))
            return false;
        // TOML 不是 JSON：找 [pkg.rust] 段里的 version = "1.xx.0 (hash date)"
        std::string ver;
        const size_t at = body.find("[pkg.rust]");
        const size_t vpos = (at == std::string::npos) ? std::string::npos : body.find("version = \"", at);
        if (vpos != std::string::npos)
        {
            const size_t b = vpos + 11;
            const size_t e = body.find('"', b);
            if (e != std::string::npos)
                ver = body.substr(b, e - b);
        }
        if (ver.empty())
        {
            err = L"没解析出 Rust 的最新版本号。";
            return false;
        }
        std::wstring v = BytesToWideText(ver);
        const size_t sp = v.find(L' ');
        if (sp != std::wstring::npos)
            v = v.substr(0, sp);
        rel.version = SanitizeName(v);
        rel.url = L"https://static.rust-lang.org/dist/rust-" + rel.version +
                  L"-x86_64-pc-windows-gnu.tar.xz";
        return true;
    }

    if (vendor == L"Nim")
    {
        if (!GetText(L"https://nim-lang.org/channels/stable", body, err))
            return false;
        const std::wstring ver = SanitizeName(TrimW(BytesToWideText(body)));
        if (ver.empty())
        {
            err = L"没解析出 Nim 的最新版本号。";
            return false;
        }
        rel.version = ver;
        rel.url = L"https://nim-lang.org/download/nim-" + ver + L"_x64.zip";
        return true;
    }

    if (vendor == L"Julia")
    {
        if (!GetText(L"https://julialang-s3.julialang.org/bin/versions.json", body, err))
            return false;
        // 直接在索引里找 julia-<版本>-win64.zip 的地址，取最大的稳定版
        const std::wstring text = BytesToWideText(body);
        bool found = false;
        size_t p = 0;
        while ((p = text.find(L"julia-", p)) != std::wstring::npos)
        {
            p += 6;
            const size_t end = text.find(L"-win64.zip", p);
            if (end == std::wstring::npos)
                break;
            const std::wstring v = text.substr(p, end - p);
            bool numeric = v.size() >= 3;
            int dots = 0;
            for (wchar_t c : v)
            {
                if (c == L'.')
                    ++dots;
                else if (!iswdigit(c))
                    numeric = false;
            }
            if (numeric && dots == 2 && (!found || CompareVersion(v, rel.version) > 0))
            {
                rel.version = v;
                found = true;
            }
        }
        if (!found)
        {
            err = L"没解析出 Julia 的最新稳定版。";
            return false;
        }
        const size_t dot = rel.version.rfind(L'.');
        const std::wstring major = rel.version.substr(0, dot);
        rel.url = L"https://julialang-s3.julialang.org/bin/winnt/x64/" + major + L"/julia-" +
                  rel.version + L"-win64.zip";
        return true;
    }

    if (vendor == L"Ruby")
    {
        if (!GetText(L"https://api.github.com/repos/oneclick/rubyinstaller2/releases/latest", body, err))
            return false;
        std::string tag;
        if (!JsonStringAfter(body, "tag_name", tag))
        {
            err = L"没拿到 Ruby 的版本号。";
            return false;
        }
        std::wstring ver = BytesToWideText(tag); // RubyInstaller-4.0.10-1
        const size_t dash = ver.find(L"RubyInstaller-");
        if (dash != std::wstring::npos)
            ver = ver.substr(dash + 14);
        rel.version = SanitizeName(ver);
        if (!PickUrl(body, {"rubyinstaller-", "-x64.7z"}, {"asc", "devkit"}, rel.url))
        {
            err = L"这个 Ruby 版本里没有 x64 的 7z 包。";
            return false;
        }
        return true;
    }

    if (vendor == L"Strawberry")
    {
        if (!GetText(L"https://api.github.com/repos/StrawberryPerl/Perl-Dist-Strawberry/releases/latest",
                     body, err))
            return false;
        if (!PickUrl(body, {"-64bit-portable.zip"}, {"asc"}, rel.url))
        {
            err = L"这个 Perl 版本里没有 x64 便携版 zip。";
            return false;
        }
        // strawberry-perl-5.42.3.1-64bit-portable.zip -> 5.42.3.1
        std::wstring leaf = rel.url.substr(rel.url.find_last_of(L'/') + 1);
        const size_t a = leaf.find(L"strawberry-perl-");
        const size_t b = leaf.find(L"-64bit-portable.zip");
        if (a != std::wstring::npos && b != std::wstring::npos && b > a)
            rel.version = SanitizeName(leaf.substr(a + 16, b - a - 16));
        else
            rel.version = L"latest";
        return true;
    }

    if (vendor == L"Lua")
    {
        if (!GetText(L"https://sourceforge.net/projects/luabinaries/best_release.json", body, err))
            return false;
        // 不依赖 "filename" 字段（不同镜像给的是不同平台的包），直接在正文里找
        // lua-<版本>_Win64_bin.zip
        const std::wstring text = BytesToWideText(body);
        std::wstring best, leaf;
        size_t p = 0;
        while ((p = text.find(L"lua-", p)) != std::wstring::npos)
        {
            p += 4;
            const size_t end = text.find(L"_Win64_bin.zip", p);
            if (end == std::wstring::npos)
                break;
            const std::wstring v = text.substr(p, end - p);
            bool numeric = v.size() >= 3;
            int dots = 0;
            for (wchar_t c : v)
            {
                if (c == L'.')
                    ++dots;
                else if (!iswdigit(c))
                    numeric = false;
            }
            if (numeric && dots == 2 && (best.empty() || CompareVersion(v, best) > 0))
            {
                best = v;
                leaf = L"lua-" + v + L"_Win64_bin.zip";
            }
        }
        if (best.empty())
        {
            err = L"没在 luabinaries 上找到 Win64 的 Lua 包。";
            return false;
        }
        rel.version = best;
        rel.url = L"https://sourceforge.net/projects/luabinaries/files/" + best +
                  L"/Tools%20Executables/" + leaf + L"/download";
        return true;
    }

    if (vendor == L"GHC")
    {
        if (!GetText(L"https://downloads.haskell.org/~ghc/", body, err))
            return false;
        const std::wstring text = BytesToWideText(body);
        std::wstring best;
        size_t p = 0;
        while ((p = text.find(L"<a href=\"", p)) != std::wstring::npos)
        {
            p += 9;
            const size_t end = text.find(L"/\">", p);
            if (end == std::wstring::npos)
                break;
            const std::wstring v = text.substr(p, end - p);
            bool numeric = !v.empty();
            int dots = 0;
            for (wchar_t c : v)
            {
                if (c == L'.')
                    ++dots;
                else if (!iswdigit(c))
                    numeric = false;
            }
            if (numeric && dots == 2 && (best.empty() || CompareVersion(v, best) > 0))
                best = v;
        }
        if (best.empty())
        {
            err = L"没解析出 GHC 的最新版本号。";
            return false;
        }
        rel.version = best;
        rel.url = L"https://downloads.haskell.org/~ghc/" + best + L"/ghc-" + best +
                  L"-x86_64-unknown-mingw32.tar.xz";
        return true;
    }

    if (vendor == L"NASM")
    {
        if (!GetText(L"https://www.nasm.us/pub/nasm/releasebuilds/", body, err))
            return false;
        const std::wstring text = BytesToWideText(body);
        std::wstring best;
        size_t p = 0;
        while ((p = text.find(L"<a href=\"", p)) != std::wstring::npos)
        {
            p += 9;
            const size_t end = text.find(L"/\">", p);
            if (end == std::wstring::npos)
                break;
            const std::wstring v = text.substr(p, end - p);
            bool numeric = !v.empty();
            for (wchar_t c : v)
                if (!iswdigit(c) && c != L'.')
                    numeric = false;
            if (numeric && (best.empty() || CompareVersion(v, best) > 0))
                best = v;
        }
        if (best.empty())
        {
            err = L"没解析出 NASM 的最新版本号。";
            return false;
        }
        rel.version = best;
        rel.url = L"https://www.nasm.us/pub/nasm/releasebuilds/" + best + L"/win64/nasm-" + best +
                  L"-win64.zip";
        return true;
    }

    err = L"这个语言暂时没有内置的下载源，请用「自定义…」指定编译器。";
    return false;
}

/* ------------------------------------------------------------------ */
/*  Download + install                                                 */
/* ------------------------------------------------------------------ */

static void Report(ToolchainProgressFn fn, void *ctx, int percent, const std::wstring &stage);

static unsigned long long FileSizeBytes(const std::wstring &path)
{
    WIN32_FILE_ATTRIBUTE_DATA fa = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa))
        return 0;
    return (static_cast<unsigned long long>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
}

static std::wstring MbText(unsigned long long bytes)
{
    return std::to_wstring(bytes / (1024 * 1024)) + L" MB";
}

// 跑一条 curl 命令并抓回它的 stdout（测速、读 Content-Length 用）。
static bool RunCurlCapture(const std::wstring &args, std::string &out, DWORD timeoutMs)
{
    out.clear();
    const std::wstring curl = SystemTool(L"curl.exe");
    if (curl.empty())
        return false;
    const std::wstring cmd = L"\"" + curl + L"\" " + args;
    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE rd = nullptr;
    HANDLE wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 64 * 1024))
        return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi = {};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
                        &si, &pi))
    {
        CloseHandle(rd);
        CloseHandle(wr);
        return false;
    }
    CloseHandle(wr);
    const ULONGLONG start = GetTickCount64();
    char tmp[4096];
    for (;;)
    {
        // 超时判断放在最前：进程持续刷输出时 continue 会跳过原来的判断，永远不超时
        if (GetTickCount64() - start > timeoutMs)
        {
            TerminateProcess(pi.hProcess, 1);
            break;
        }
        DWORD avail = 0;
        if (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail > 0)
        {
            DWORD gotBytes = 0;
            if (!ReadFile(rd, tmp, sizeof(tmp), &gotBytes, nullptr) || gotBytes == 0)
                break;
            out.append(tmp, gotBytes);
            continue;
        }
        if (WaitForSingleObject(pi.hProcess, 60) != WAIT_TIMEOUT)
        {
            DWORD gotBytes = 0;
            while (ReadFile(rd, tmp, sizeof(tmp), &gotBytes, nullptr) && gotBytes > 0)
                out.append(tmp, gotBytes);
            break;
        }
    }
    CloseHandle(rd);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

static bool StartsWithW(const std::wstring &s, const wchar_t *prefix)
{
    const size_t n = wcslen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

static std::wstring HostOf(const std::wstring &url)
{
    size_t p = url.find(L"://");
    p = (p == std::wstring::npos) ? 0 : p + 3;
    const size_t e = url.find_first_of(L"/?#", p);
    return url.substr(p, (e == std::wstring::npos ? url.size() : e) - p);
}

// 同一条下载的多个镜像：官方地址 + 已知的国内加速站，测速后决定用哪个，
// 失败再顺着列表往下换。
static std::vector<std::wstring> MirrorCandidates(const std::wstring &url)
{
    std::vector<std::wstring> out;
    auto add = [&out](const std::wstring &u) {
        for (const std::wstring &e : out)
            if (e == u)
                return;
        out.push_back(u);
    };

    struct Rule
    {
        const wchar_t *from;
        const wchar_t *to[4];
    };
    static const Rule rules[] = {
        {L"https://nodejs.org/dist/",
         {L"https://npmmirror.com/mirrors/node/", L"https://mirrors.aliyun.com/nodejs-release/",
          L"https://mirrors.tuna.tsinghua.edu.cn/nodejs-release/", nullptr}},
        {L"https://static.rust-lang.org/",
         {L"https://rsproxy.cn/", L"https://mirrors.ustc.edu.cn/rust-static/", nullptr, nullptr}},
        {L"https://dl.google.com/go/",
         {L"https://mirrors.aliyun.com/golang/", L"https://mirrors.ustc.edu.cn/golang/", nullptr,
          nullptr}},
        {L"https://go.dev/dl/",
         {L"https://mirrors.aliyun.com/golang/", L"https://mirrors.ustc.edu.cn/golang/", nullptr,
          nullptr}},
        {L"https://www.python.org/ftp/python/",
         {L"https://mirrors.tuna.tsinghua.edu.cn/python/", L"https://npmmirror.com/mirrors/python/",
          L"https://mirrors.huaweicloud.com/python/", nullptr}},
        {L"https://registry.npmjs.org/", {L"https://registry.npmmirror.com/", nullptr, nullptr, nullptr}},
    };

    const bool github = StartsWithW(url, L"https://github.com/") ||
                        StartsWithW(url, L"https://objects.githubusercontent.com/") ||
                        StartsWithW(url, L"https://codeload.github.com/") ||
                        StartsWithW(url, L"https://raw.githubusercontent.com/");
    if (github)
    {
        add(L"https://ghproxy.net/" + url);
        add(L"https://gh-proxy.com/" + url);
        add(L"https://ghfast.top/" + url);
    }
    for (const Rule &r : rules)
    {
        if (!StartsWithW(url, r.from))
            continue;
        const std::wstring tail = url.substr(wcslen(r.from));
        for (int i = 0; i < 4 && r.to[i]; ++i)
            add(std::wstring(r.to[i]) + tail);
    }
    add(url); // 官方地址兜底
    return out;
}

// 拉 512KB 看看这条镜像通不通、多快；不通返回 0。
static double ProbeMirrorSpeed(const std::wstring &url)
{
    std::string out;
    const bool ok = RunCurlCapture(L"-sL --fail --max-time 7 --connect-timeout 5 --max-filesize 8388608 "
                                   L"-r 0-524287 -o NUL -w \"%{http_code} %{speed_download}\" \"" +
                                       url + L"\"",
                                   out, 11000);
    if (!ok || out.empty())
        return 0;
    int code = 0;
    double speed = 0;
    if (sscanf_s(out.c_str(), "%d %lf", &code, &speed) != 2)
        return 0;
    if (code != 200 && code != 206)
        return 0;
    return speed > 0 ? speed : 0;
}

// 总长度：跟随重定向读最后一组响应头里的 Content-Length。
static unsigned long long ProbeContentLength(const std::wstring &url)
{
    std::string out;
    RunCurlCapture(L"-sIL --max-time 20 --connect-timeout 8 -o NUL -D - \"" + url + L"\"", out, 25000);
    // 头字段大小写不固定，统一转小写再找
    for (char &c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    unsigned long long len = 0;
    size_t pos = 0;
    while ((pos = out.find("content-length:", pos)) != std::string::npos)
    {
        pos += 15;
        while (pos < out.size() && (out[pos] == ' ' || out[pos] == '\t'))
            ++pos;
        unsigned long long v = 0;
        size_t digits = 0;
        while (pos < out.size() && out[pos] >= '0' && out[pos] <= '9')
        {
            v = v * 10 + static_cast<unsigned long long>(out[pos] - '0');
            ++pos;
            ++digits;
        }
        if (digits > 0 && v > 0)
            len = v;
    }
    return len;
}

// 从一个镜像下载，边下边按落地文件大小报百分比（total 未知时传 -1）。
static bool DownloadFromMirror(const std::wstring &url, const std::wstring &path,
                               unsigned long long total, ToolchainProgressFn progress, void *ctx)
{
    const std::wstring curl = SystemTool(L"curl.exe");
    if (!FileExists(curl))
        return false;
    const std::wstring cmd = L"\"" + curl + L"\" -L --fail --retry 2 --retry-delay 2 "
                             L"--connect-timeout 20 --speed-limit 2048 --speed-time 60 -o \"" +
                             path + L"\" \"" + url + L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                        &si, &pi))
        return false;

    std::wstring lastStage;
    int lastPercent = -2;
    for (;;)
    {
        const DWORD w = WaitForSingleObject(pi.hProcess, 350);
        const unsigned long long got = FileSizeBytes(path);
        int percent = -1;
        std::wstring stage = L"下载中… " + MbText(got);
        if (total > 0)
        {
            percent = static_cast<int>(8 + (got * 82) / total);
            percent = (percent < 8) ? 8 : (percent > 90) ? 90 : percent;
            stage += L" / " + MbText(total);
        }
        if (percent != lastPercent || stage != lastStage)
        {
            lastPercent = percent;
            lastStage = stage;
            Report(progress, ctx, percent, stage);
        }
        if (w != WAIT_TIMEOUT)
            break;
    }
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0 && FileSizeBytes(path) > 0;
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

    // MSVC 不下载：直接认本机 Visual Studio 里那套（rel.url 存的是 cl.exe 路径）
    if (vendor == L"MSVC")
    {
        std::wstring clDir = DirOf(rel.url); // ...\bin\Hostx64\x64
        for (int i = 0; i < 3 && !clDir.empty(); ++i)
            clDir = DirOf(clDir);
        out.lang = lang;
        out.vendor = vendor;
        out.version = rel.version;
        out.root = clDir;
        out.exe = rel.url;
        Report(progress, ctx, 100, L"使用本机 Visual Studio：" + rel.url);
        return true;
    }

    Report(progress, ctx, 8, L"准备下载 " + rel.version + L"…");

    // 压缩包放在根目录下的 .download 里：不占系统盘，也不跟已有版本混在一起
    const std::wstring dlDir = Join(root, L".download");
    MakeDirs(dlDir);
    const std::wstring archive = Join(dlDir, L"tc_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
                                                 std::to_wstring(GetTickCount64()) + L".zip");

    ProgressRelay relay;
    relay.fn = progress;
    relay.ctx = ctx;

    // 预设多个镜像，先各拉一小段测速，再挑最快的那个下；中途失败自动换下一个。
    const std::vector<std::wstring> mirrors = MirrorCandidates(rel.url);
    std::wstring best;
    double bestSpeed = 0;
    if (mirrors.size() > 1)
    {
        for (size_t i = 0; i < mirrors.size(); ++i)
        {
            Report(progress, ctx, 5, L"测速 " + std::to_wstring(i + 1) + L"/" +
                                         std::to_wstring(mirrors.size()) + L"：" + HostOf(mirrors[i]));
            const double speed = ProbeMirrorSpeed(mirrors[i]);
            if (speed > bestSpeed)
            {
                bestSpeed = speed;
                best = mirrors[i];
            }
        }
    }
    if (best.empty())
        best = rel.url;

    std::vector<std::wstring> order;
    order.push_back(best);
    for (const std::wstring &u : mirrors)
        if (u != best)
            order.push_back(u);

    const unsigned long long total = ProbeContentLength(order.front());
    Report(progress, ctx, 8, L"镜像 " + HostOf(order.front()) + L"：" + rel.version);

    std::wstring dlErr;
    bool got = false;
    for (size_t i = 0; i < order.size() && !got; ++i)
    {
        if (i > 0)
        {
            DeleteFileW(archive.c_str());
            Report(progress, ctx, 8, L"换镜像重试：" + HostOf(order[i]));
        }
        got = DownloadFromMirror(order[i], archive, total, progress, ctx);
        if (got && total > 0 && FileSizeBytes(archive) != total)
            got = false; // 大小对不上说明包是坏的，换下一个源
    }
    // 所有镜像都不行时再试一次 WinHTTP（部分内网只放行系统代理）
    if (!got)
        got = NetDownloadFile(rel.url, archive, dlErr, DownloadProgress, &relay, 0);
    if (!got)
    {
        err = L"下载失败：所有镜像都没拉下来。\n最后一个地址：" +
              (order.empty() ? rel.url : order.back());
        if (!dlErr.empty())
            err += L"\n" + dlErr;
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