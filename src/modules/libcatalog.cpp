#include "libcatalog.h"
#include "libsource.h"
#include "netlib.h"
#include "core/storage.h"

#include <windows.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace
{

const unsigned long long kCacheTtlSeconds = 24ull * 3600ull;

std::wstring Utf8ToWide(const std::string &s)
{
    if (s.empty())
        return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

std::string WideToUtf8(const std::wstring &s)
{
    if (s.empty())
        return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string a(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), a.data(), len, nullptr, nullptr);
    return a;
}

bool FileExists(const std::wstring &p)
{
    DWORD attr = GetFileAttributesW(p.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool DirExists(const std::wstring &p)
{
    DWORD attr = GetFileAttributesW(p.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

void EnsureDir(const std::wstring &p)
{
    if (p.empty() || DirExists(p))
        return;
    size_t slash = p.find_last_of(L'\\');
    if (slash != std::wstring::npos && slash > 2)
        EnsureDir(p.substr(0, slash));
    CreateDirectoryW(p.c_str(), nullptr);
}

bool WriteAll(const std::wstring &path, const std::string &data)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    std::size_t done = 0;
    while (done < data.size())
    {
        DWORD got = 0;
        DWORD want = static_cast<DWORD>(data.size() - done);
        if (!WriteFile(h, data.data() + done, want, &got, nullptr) || got == 0)
            break;
        done += got;
    }
    CloseHandle(h);
    return done == data.size();
}

unsigned long long FileAgeSeconds(const std::wstring &path)
{
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad))
        return 0xFFFFFFFFull;
    FILETIME now = {};
    GetSystemTimeAsFileTime(&now);
    unsigned __int64 a = (static_cast<unsigned __int64>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
                         fad.ftLastWriteTime.dwLowDateTime;
    unsigned __int64 b = (static_cast<unsigned __int64>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    if (b <= a)
        return 0;
    return (b - a) / 10000000ull;
}

std::wstring LangKey(LibLang lang)
{
    return (lang == LibLang::Cpp) ? L"cpp" : L"python";
}

// ---------------------------------------------------------------- C++ list

// 版本变量解析（实现在文件后半段，FindCppArchive 先用到）
std::string ExpandVars(const std::string &s, const std::map<std::string, std::string> &vars);
std::map<std::string, std::string> BuildVersionVars(const std::string &portfile,
                                                    const std::string &version);

void ParseBaseline(const std::string &body, std::vector<LibEntry> &out)
{
    out.clear();
    std::size_t p = body.find("\"baseline\"");
    while (p != std::string::npos)
    {
        const std::size_t brace = body.rfind('{', p);
        if (brace == std::string::npos || brace < 3)
            break;
        std::size_t q1 = body.rfind('"', brace - 1);
        if (q1 == std::string::npos || q1 < 2)
            break;
        std::size_t q0 = body.rfind('"', q1 - 1);
        if (q0 == std::string::npos)
            break;
        std::string name = body.substr(q0 + 1, q1 - q0 - 1);

        std::size_t v0 = body.find('"', p + 10);
        if (v0 == std::string::npos)
            break;
        std::size_t v1 = body.find('"', v0 + 1);
        if (v1 == std::string::npos)
            break;
        std::string ver = body.substr(v0 + 1, v1 - v0 - 1);

        if (!name.empty() && name.size() < 64 && name.find('\\') == std::string::npos)
        {
            LibEntry e;
            e.name = Utf8ToWide(name);
            e.version = Utf8ToWide(ver);
            e.summary = L"vcpkg 端口";
            out.push_back(e);
        }
        p = body.find("\"baseline\"", v1);
    }
    std::sort(out.begin(), out.end(), [](const LibEntry &a, const LibEntry &b) { return a.name < b.name; });
}

// ------------------------------------------------------------ Python list

bool NameCharOk(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '.' || c == '-' || c == '_';
}

void ParseSimpleIndex(const std::string &body, std::vector<LibEntry> &out)
{
    out.clear();
    std::size_t p = 0;
    for (;;)
    {
        p = body.find("<a ", p);
        if (p == std::string::npos)
            break;
        std::size_t gt = body.find('>', p);
        if (gt == std::string::npos)
            break;
        std::size_t lt = body.find('<', gt + 1);
        if (lt == std::string::npos)
            break;
        std::string name = body.substr(gt + 1, lt - gt - 1);
        while (!name.empty() && (name.back() == ' ' || name.back() == '\r' || name.back() == '\n'))
            name.pop_back();
        if (!name.empty() && name.size() < 80)
        {
            bool ok = true;
            for (char c : name)
            {
                if (!NameCharOk(c))
                {
                    ok = false;
                    break;
                }
            }
            if (ok)
            {
                LibEntry e;
                e.name = Utf8ToWide(name);
                // No per-entry summary: the PyPI index has ~600k names and a
                // duplicated literal for each of them costs real memory. The
                // list paints a placeholder instead.
                out.push_back(e);
            }
        }
        p = lt;
    }
}

std::string SerializeList(const std::vector<LibEntry> &list)
{
    std::string data;
    data.reserve(list.size() * 32);
    for (const LibEntry &e : list)
    {
        data += WideToUtf8(e.name);
        data += '\t';
        data += WideToUtf8(e.version);
        data += '\n';
    }
    return data;
}

void DeserializeList(const std::string &data, std::vector<LibEntry> &out)
{
    out.clear();
    std::size_t p = 0;
    while (p < data.size())
    {
        std::size_t nl = data.find('\n', p);
        if (nl == std::string::npos)
            nl = data.size();
        std::string line = data.substr(p, nl - p);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        std::size_t tab = line.find('\t');
        LibEntry e;
        if (tab == std::string::npos)
        {
            e.name = Utf8ToWide(line);
        }
        else
        {
            e.name = Utf8ToWide(line.substr(0, tab));
            e.version = Utf8ToWide(line.substr(tab + 1));
        }
        if (!e.name.empty())
            out.push_back(e);
        p = nl + 1;
    }
}

// -------------------------------------------------------------- downloads

int ScorePythonFile(const std::string &fname)
{
    auto has = [&fname](const char *s) { return fname.find(s) != std::string::npos; };
    if (has(".whl"))
    {
        if (has("cp313") && has("win_amd64"))
            return 100;
        if (has("cp313"))
            return 90;
        if (has("py3-none-any"))
            return 80;
        return 70;
    }
    if (has(".tar.gz"))
        return 50;
    if (has(".zip"))
        return 40;
    return 0;
}

// Extracts the version segment of a PyPI file name, which sits between the
// package name and the first tag part: "requests-2.32.3-py3-none-any.whl".
std::string FileVersion(const std::string &fname)
{
    std::size_t dash = fname.find('-');
    if (dash == std::string::npos)
        return std::string();
    std::size_t end = fname.find('-', dash + 1);
    if (end == std::string::npos)
        end = fname.find('.', dash + 1);
    if (end == std::string::npos)
        end = fname.size();
    return fname.substr(dash + 1, end - dash - 1);
}

bool VersionGreater(const std::string &a, const std::string &b)
{
    std::size_t i = 0, j = 0;
    while (i < a.size() || j < b.size())
    {
        long na = 0, nb = 0;
        bool da = false, db = false;
        while (i < a.size() && a[i] >= '0' && a[i] <= '9')
        {
            na = na * 10 + (a[i] - '0');
            da = true;
            ++i;
        }
        while (j < b.size() && b[j] >= '0' && b[j] <= '9')
        {
            nb = nb * 10 + (b[j] - '0');
            db = true;
            ++j;
        }
        if (da && !db)
            return true;
        if (!da && db)
            return false;
        if (na != nb)
            return na > nb;
        if (i < a.size() && a[i] != '.' && a[i] != '-' && a[i] != '+')
            ++i;
        if (j < b.size() && b[j] != '.' && b[j] != '-' && b[j] != '+')
            ++j;
        while (i < a.size() && (a[i] == '.' || a[i] == '-' || a[i] == '+'))
            ++i;
        while (j < b.size() && (b[j] == '.' || b[j] == '-' || b[j] == '+'))
            ++j;
    }
    return false;
}

bool FindPythonFile(const std::string &json, std::wstring &url, std::wstring &fileName)
{
    int bestScore = 0;
    std::string bestVer;
    bool haveBest = false;
    std::size_t p = 0;
    for (;;)
    {
        p = json.find("\"filename\"", p);
        if (p == std::string::npos)
            break;
        std::size_t fnStart = json.find('"', json.find(':', p)) + 1;
        std::size_t fnEnd = json.find('"', fnStart);
        if (fnEnd == std::string::npos)
            break;
        std::string fname = json.substr(fnStart, fnEnd - fnStart);

        // The "url" key of the same file object follows the filename.
        std::size_t uKey = json.find("\"url\"", fnEnd);
        std::size_t nextFn = json.find("\"filename\"", fnEnd + 6);
        (void)nextFn;
        if (uKey == std::string::npos)
            break;
        std::size_t uStart = json.find('"', json.find(':', uKey)) + 1;
        std::size_t uEnd = json.find('"', uStart);
        if (uEnd == std::string::npos)
            break;
        std::string u = json.substr(uStart, uEnd - uStart);

        const int score = ScorePythonFile(fname);
        const std::string ver = FileVersion(fname);
        const bool better = !haveBest || score > bestScore ||
                            (score == bestScore && VersionGreater(ver, bestVer));
        if (better)
        {
            bestScore = score;
            bestVer = ver;
            haveBest = true;
            url = Utf8ToWide(u);
            fileName = Utf8ToWide(fname);
        }
        p = uEnd;
    }
    return bestScore > 0;
}

bool FindCppArchive(const std::string &portfile, const std::string &version, std::wstring &url)
{
    static const char *kExts[] = {".zip", ".tar.gz", ".tgz", ".tar.xz", ".tar.bz2"};
    const std::map<std::string, std::string> vars = BuildVersionVars(portfile, version);
    std::size_t p = 0;
    while ((p = portfile.find("https://", p)) != std::string::npos)
    {
        std::size_t end = p;
        while (end < portfile.size())
        {
            const char c = portfile[end];
            if (c == '"' || c == ' ' || c == '\r' || c == '\n' || c == ')' || c == '\'')
                break;
            ++end;
        }
        std::string u = ExpandVars(portfile.substr(p, end - p), vars);
        p = end;
        if (u.find("${") != std::string::npos)
            continue; // 变量算不出来，这个地址必然是 404
        bool archive = false;
        for (const char *ext : kExts)
        {
            if (u.find(ext) != std::string::npos)
            {
                archive = true;
                break;
            }
        }
        if (archive && u.size() > 12)
        {
            url = Utf8ToWide(u);
            return true;
        }
    }
    return false;
}

// Reads one whitespace-delimited token following a keyword inside a cmake call.
std::string AfterKeyword(const std::string &block, const std::string &key)
{
    std::size_t p = block.find(key);
    if (p == std::string::npos)
        return std::string();
    p += key.size();
    while (p < block.size() && (block[p] == ' ' || block[p] == '\t'))
        ++p;
    if (p < block.size() && block[p] == '"')
        ++p;
    std::size_t end = p;
    while (end < block.size() && block[end] != '"' && block[end] != ' ' && block[end] != '\t' &&
           block[end] != '\r' && block[end] != '\n' && block[end] != ')')
        ++end;
    return block.substr(p, end - p);
}

// vcpkg ports fetched with vcpkg_from_github carry no literal URL, only REPO
// and REF. Their source archive is the GitHub tag tarball, which is derivable.
//
// REF is usually written with portfile-local variables instead of the bare
// version — curl is `${curl_version}`, defined as
// `string(REPLACE "." "_" curl_version "curl-${VERSION}")` → `curl-8_23_0`.
// Leaving those unexpanded produced a 404 for every such port, so the few
// cmake statements that build a version tag are evaluated here.

// Expands ${NAME}; unknown names are left untouched so the caller can bail out.
std::string ExpandVars(const std::string &s, const std::map<std::string, std::string> &vars)
{
    std::string out;
    out.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size())
    {
        if (s[i] == '$' && i + 1 < s.size() && s[i + 1] == '{')
        {
            const std::size_t close = s.find('}', i + 2);
            if (close == std::string::npos)
            {
                out += s.substr(i);
                break;
            }
            const std::string key = s.substr(i + 2, close - i - 2);
            const auto it = vars.find(key);
            if (it != vars.end())
                out += it->second;
            else
                out += s.substr(i, close - i + 1);
            i = close + 1;
        }
        else
        {
            out += s[i];
            ++i;
        }
    }
    return out;
}

// Splits one cmake command line into arguments: quotes group, ')' ends.
std::vector<std::string> SplitCmakeArgs(const std::string &line)
{
    std::vector<std::string> out;
    std::string cur;
    bool quoted = false;
    bool have = false;
    for (std::size_t i = 0; i < line.size(); ++i)
    {
        const char c = line[i];
        if (quoted)
        {
            if (c == '"')
                quoted = false;
            else
                cur += c;
            continue;
        }
        if (c == '"')
        {
            quoted = true;
            have = true;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r')
        {
            if (have || !cur.empty())
            {
                out.push_back(cur);
                cur.clear();
                have = false;
            }
            continue;
        }
        if (c == ')')
        {
            if (have || !cur.empty())
                out.push_back(cur);
            break;
        }
        cur += c;
        have = true;
    }
    if (have || !cur.empty())
        out.push_back(cur);
    return out;
}

std::map<std::string, std::string> BuildVersionVars(const std::string &portfile,
                                                    const std::string &version)
{
    std::map<std::string, std::string> vars;
    vars["VERSION"] = version;

    std::size_t p = 0;
    while (p < portfile.size())
    {
        std::size_t lineEnd = portfile.find('\n', p);
        if (lineEnd == std::string::npos)
            lineEnd = portfile.size();
        std::string line = portfile.substr(p, lineEnd - p);
        p = lineEnd + 1;

        const std::size_t first = line.find_first_not_of(" \t");
        if (first == std::string::npos)
            continue;
        line = line.substr(first);

        if (line.compare(0, 14, "string(REPLACE") == 0)
        {
            // string(REPLACE "<from>" "<to>" <var> "<template>")
            const std::vector<std::string> a = SplitCmakeArgs(line);
            if (a.size() < 5)
                continue;
            std::string value = ExpandVars(a[4], vars);
            if (!a[1].empty())
            {
                const std::string &from = a[1];
                const std::string &to = a[2];
                std::size_t at = 0;
                while ((at = value.find(from, at)) != std::string::npos)
                {
                    value.replace(at, from.size(), to);
                    at += to.size();
                }
            }
            vars[a[3]] = value;
            continue;
        }
        if (line.compare(0, 4, "set(") == 0)
        {
            const std::vector<std::string> a = SplitCmakeArgs(line);
            if (a.size() >= 3)
                vars[a[1]] = ExpandVars(a[2], vars);
        }
    }
    return vars;
}

bool FindGithubArchive(const std::string &portfile, const std::string &version, std::wstring &url,
                       std::wstring &fileName)
{
    std::size_t p = portfile.find("vcpkg_from_github");
    if (p == std::string::npos)
        return false;
    std::size_t close = portfile.find(')', p);
    if (close == std::string::npos)
        close = portfile.size();
    const std::string block = portfile.substr(p, close - p);

    std::string repo = AfterKeyword(block, "REPO");
    std::string ref = AfterKeyword(block, "REF");
    if (repo.empty() || ref.empty())
        return false;

    // REF may be written with any cmake placeholder, e.g. "${VERSION}" or
    // "${curl_version}". Resolve those against the variables the portfile
    // defines, falling back to the port's own version.
    if (version.empty() && ref.find("${") != std::string::npos)
        return false;
    const std::map<std::string, std::string> vars = BuildVersionVars(portfile, version);
    ref = ExpandVars(ref, vars);
    if (ref.find("${") != std::string::npos)
        return false; // 还有算不出来的变量，宁可报错也不要拼一个 404 的地址

    std::string archive = "https://github.com/" + repo + "/archive/refs/tags/" + ref + ".tar.gz";
    url = Utf8ToWide(archive);
    // 文件名取仓库名 + tag，别把 owner 也拼进去（curl-curl-curl-8_23_0.tar.gz 这种）
    const std::size_t slash = repo.find('/');
    std::string leaf = (slash == std::string::npos) ? repo : repo.substr(slash + 1);
    std::string stem = ref;
    if (leaf.size() < ref.size() && ref.compare(0, leaf.size(), leaf) == 0 &&
        (ref[leaf.size()] == '-' || ref[leaf.size()] == '_' || ref[leaf.size()] == '.'))
        stem = ref; // ref 自己已经带了仓库名
    else
        stem = leaf + "-" + ref;
    fileName = Utf8ToWide(stem + ".tar.gz");
    return true;
}

} // namespace

std::wstring LibCacheDir()
{
    // Installed build: %LOCALAPPDATA%\LegacyNotepad
    // Portable build: <folder of the exe>\data
    std::wstring root = StorageDataRoot();
    EnsureDir(root);
    return root;
}

std::wstring LibDownloadDir(LibLang lang)
{
    std::wstring dir = LibCacheDir() + L"\\libs\\" + LangKey(lang);
    EnsureDir(dir);
    return dir;
}

/* ------------------------------------------------------------------ */
/*  解压下载下来的库压缩包                                              */
/* ------------------------------------------------------------------ */

std::wstring LibSafeName(const std::wstring &s)
{
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t c : s)
        out.push_back((c < 32 || wcschr(L"\\/:*?\"<>|", c)) ? L'_' : c);
    while (!out.empty() && (out.back() == L'.' || out.back() == L' '))
        out.pop_back();
    size_t a = 0;
    while (a < out.size() && out[a] == L' ')
        ++a;
    out = out.substr(a);
    if (out.empty())
        out = L"lib";
    return out;
}

static bool EndsWithNoCase(const std::wstring &s, const wchar_t *suffix)
{
    const size_t n = wcslen(suffix);
    return s.size() >= n && _wcsicmp(s.c_str() + (s.size() - n), suffix) == 0;
}

static void RemoveTreeW(const std::wstring &dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
                continue;
            const std::wstring child = dir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveTreeW(child);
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

// 包里只套了一个顶层目录（github 的 <repo>-<tag>/ 就是这种）时把内容提上来，
// 让最终的 <库名-版本>/include、src 之类就在第一层。
static void LiftSingleChild(const std::wstring &dir)
{
    for (int guard = 0; guard < 3; ++guard)
    {
        std::vector<std::wstring> dirs, files;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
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

        const std::wstring inner = dir + L"\\" + dirs[0];
        std::vector<std::wstring> kids;
        HANDLE j = FindFirstFileW((inner + L"\\*").c_str(), &fd);
        if (j != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
                    continue;
                kids.push_back(fd.cFileName);
            } while (FindNextFileW(j, &fd));
            FindClose(j);
        }
        if (kids.empty())
            return;
        for (const std::wstring &k : kids)
            MoveFileW((inner + L"\\" + k).c_str(), (dir + L"\\" + k).c_str());
        RemoveDirectoryW(inner.c_str());
        if (DirExists(inner))
            return;
    }
}

bool LibExtractArchive(const std::wstring &archive, const std::wstring &destDir, std::wstring &err)
{
    err.clear();
    if (!FileExists(archive))
    {
        err = L"压缩包不存在：" + archive;
        return false;
    }
    const bool known = EndsWithNoCase(archive, L".zip") || EndsWithNoCase(archive, L".tar.gz") ||
                       EndsWithNoCase(archive, L".tgz") || EndsWithNoCase(archive, L".tar.xz") ||
                       EndsWithNoCase(archive, L".txz") || EndsWithNoCase(archive, L".tar.bz2") ||
                       EndsWithNoCase(archive, L".tbz2") || EndsWithNoCase(archive, L".tar");
    if (!known)
    {
        err = L"这个格式没法自动解压（只处理 zip / tar.gz / tar.xz / tar.bz2）：" + archive;
        return false;
    }

    wchar_t win[MAX_PATH] = {};
    if (!GetWindowsDirectoryW(win, MAX_PATH))
    {
        err = L"取不到系统目录，无法调用 tar.exe";
        return false;
    }
    const std::wstring tar = std::wstring(win) + L"\\System32\\tar.exe";
    if (!FileExists(tar))
    {
        err = L"系统里没有 tar.exe（Windows 10 1803 以前没有自带），无法解压。";
        return false;
    }

    // 同名目录里可能是上一次的旧解压结果，先清掉，免得新旧文件混在一起
    if (DirExists(destDir))
    {
        std::wstring parent = destDir;
        const size_t slash = parent.find_last_of(L'\\');
        if (slash == std::wstring::npos || slash < 3)
        {
            err = L"拒绝清空过浅的目录：" + destDir;
            return false;
        }
        RemoveTreeW(destDir);
    }
    EnsureDir(destDir);

    std::wstring cmd = L"\"" + tar + L"\" -xf \"" + archive + L"\" -C \"" + destDir + L"\"";

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &pi))
    {
        err = L"启动 tar.exe 失败（错误码 " + std::to_wstring(GetLastError()) + L"）。";
        return false;
    }
    const DWORD wait = WaitForSingleObject(pi.hProcess, 30u * 60u * 1000u);
    if (wait == WAIT_TIMEOUT)
        TerminateProcess(pi.hProcess, 1);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (wait == WAIT_TIMEOUT)
    {
        err = L"解压超时（30 分钟），已终止。";
        return false;
    }
    if (code != 0)
    {
        err = L"tar.exe 返回 " + std::to_wstring(code) + L"，压缩包可能不完整。";
        return false;
    }

    LiftSingleChild(destDir);
    return true;
}

bool LibLoadList(LibLang lang, const std::wstring &base, std::vector<LibEntry> &out, std::wstring &err,
                 bool forceRefresh)
{
    (void)base;
    out.clear();
    const std::wstring cache = LibCacheDir() + L"\\list_" + LangKey(lang) + L".txt";
    const unsigned long long age = FileAgeSeconds(cache);
    if (!forceRefresh && FileExists(cache) && age <= kCacheTtlSeconds)
    {
        std::string data;
        if (NetReadLocalFile(cache, data) == 0 && !data.empty())
        {
            DeserializeList(data, out);
            if (!out.empty())
                return true;
        }
    }

    std::wstring url;
    if (lang == LibLang::Cpp)
        url = base + L"versions/baseline.json";
    else
        url = base + L"simple/";

    std::string body;
    // The PyPI simple index is ~30 MB, so it needs a much longer budget than
    // the small vcpkg baseline file.
    const DWORD budget = (lang == LibLang::Cpp) ? 45000 : 120000;
    if (!NetGetString(url, body, err, budget))
    {
        // Stale cache is better than an empty window.
        if (FileExists(cache))
        {
            std::string data;
            if (NetReadLocalFile(cache, data) == 0 && !data.empty())
            {
                DeserializeList(data, out);
                err.clear();
                if (!out.empty())
                    return true;
            }
        }
        return false;
    }

    if (lang == LibLang::Cpp)
        ParseBaseline(body, out);
    else
        ParseSimpleIndex(body, out);

    if (out.empty())
    {
        err = L"列表解析失败（返回内容不是预期格式）";
        return false;
    }

    WriteAll(cache, SerializeList(out));
    return true;
}

bool LibFetchInfo(LibLang lang, const std::wstring &base, LibEntry &entry, std::wstring &err)
{
    if (lang == LibLang::Cpp)
        return true; // version already comes from the port list

    std::string body;
    std::wstring perr;
    const std::wstring nameUtf8 = entry.name;
    std::wstring url = base + L"pypi/" + nameUtf8 + L"/json";
    if (!NetGetString(url, body, perr, 15000))
    {
        url = L"https://pypi.org/pypi/" + nameUtf8 + L"/json";
        if (!NetGetString(url, body, perr, 15000))
        {
            err = perr;
            return false;
        }
    }

    std::size_t vKey = body.find("\"version\"");
    if (vKey != std::string::npos)
    {
        std::size_t v0 = body.find('"', body.find(':', vKey)) + 1;
        std::size_t v1 = body.find('"', v0);
        if (v1 != std::string::npos && v1 > v0)
            entry.version = Utf8ToWide(body.substr(v0, v1 - v0));
    }
    std::size_t sKey = body.find("\"summary\"");
    if (sKey != std::string::npos)
    {
        std::size_t s0 = body.find('"', body.find(':', sKey));
        if (s0 != std::string::npos)
        {
            ++s0;
            std::size_t s1 = s0;
            while (s1 < body.size() && body[s1] != '"')
            {
                if (body[s1] == '\\')
                    ++s1;
                ++s1;
            }
            if (s1 <= body.size())
                entry.summary = Utf8ToWide(body.substr(s0, s1 - s0));
        }
    }
    if (entry.summary.empty())
        entry.summary = L"PyPI 包";
    return true;
}

// 走多个地址取一段文本：主地址 → 官方直连 → GitHub 加速镜像。
// raw.githubusercontent.com 在国内经常断，没这一步就会随机"解析失败"。
bool GetTextAny(const std::vector<std::wstring> &urls, std::string &body, std::wstring &err,
                DWORD budget)
{
    for (const std::wstring &u : urls)
    {
        if (u.empty())
            continue;
        if (NetGetString(u, body, err, budget))
            return true;
    }
    return false;
}

std::vector<std::wstring> WithGithubMirrors(const std::wstring &primary, const std::wstring &fallback)
{
    std::vector<std::wstring> urls;
    urls.push_back(primary);
    static const wchar_t *kRaw = L"https://raw.githubusercontent.com/";
    if (fallback.compare(0, wcslen(kRaw), kRaw) == 0)
    {
        urls.push_back(L"https://gh-proxy.com/" + fallback);
        urls.push_back(L"https://ghfast.top/" + fallback);
    }
    urls.push_back(fallback);
    return urls;
}

bool LibResolveDownload(LibLang lang, const std::wstring &base, const LibEntry &entry,
                        std::wstring &url, std::wstring &fileName, std::wstring &err)
{
    url.clear();
    fileName.clear();

    if (lang == LibLang::Python)
    {
        std::string body;
        std::wstring perr;
        std::vector<std::wstring> metas;
        metas.push_back(base + L"pypi/" + entry.name + L"/json");
        metas.push_back(L"https://pypi.org/pypi/" + entry.name + L"/json");
        if (!GetTextAny(metas, body, perr, 15000))
        {
            err = perr;
            return false;
        }
        if (!FindPythonFile(body, url, fileName))
        {
            err = L"没有找到可下载的安装包文件";
            return false;
        }
        return true;
    }

    std::string portfile;
    std::wstring perr;
    const std::vector<std::wstring> ports = WithGithubMirrors(
        base + L"ports/" + entry.name + L"/portfile.cmake",
        L"https://raw.githubusercontent.com/microsoft/vcpkg/master/ports/" + entry.name +
            L"/portfile.cmake");
    if (!GetTextAny(ports, portfile, perr, 15000))
    {
        err = perr.empty() ? std::wstring(L"取不到该端口的 portfile.cmake") : perr;
        return false;
    }
    if (!FindCppArchive(portfile, WideToUtf8(entry.version), url))
    {
        if (!FindGithubArchive(portfile, WideToUtf8(entry.version), url, fileName))
        {
            err = L"该端口没有可直接下载的源码包（可能需要 git/SCons 拉取）";
            return false;
        }
        return true;
    }
    std::size_t slash = url.find_last_of(L'/');
    if (slash != std::wstring::npos)
        fileName = url.substr(slash + 1);
    if (fileName.empty())
        fileName = entry.name + L"-" + entry.version + L".zip";
    return true;
}
