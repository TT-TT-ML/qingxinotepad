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
    // Both builds keep their cache in <exe folder>\data (or the %LOCALAPPDATA% fallback)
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

    // tar 也按「程序目录自带的优先，系统再兜底」找：Win7 / 8 和精简系统里
    // 没有 %SystemRoot%\System32\tar.exe，带一份 tools\tar.exe 就能解压。
    std::wstring tar;
    {
        const std::wstring own = std::wstring(StorageExeDir()) + L"\\tools\\tar.exe";
        if (FileExists(own))
            tar = own;
        else
        {
            wchar_t win[MAX_PATH] = {};
            if (!GetWindowsDirectoryW(win, MAX_PATH))
            {
                err = L"取不到系统目录，无法找到 tar.exe";
                return false;
            }
            tar = std::wstring(win) + L"\\System32\\tar.exe";
        }
    }
    if (!FileExists(tar))
    {
        err = L"找不到 tar.exe（Windows 10 1803 以前没有自带）。放进程序目录的 tools\\tar.exe 就能解压。";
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

/* ------------------------------------------------------------------ */
/*  C++ 库自动构建：能构建的构建成 .lib/.a，连头文件装到 bin\bin_lib\    */
/* ------------------------------------------------------------------ */

static std::wstring ExeDirPath()
{
    wchar_t p[MAX_PATH * 2] = {};
    if (!GetModuleFileNameW(nullptr, p, MAX_PATH * 2))
        return std::wstring();
    std::wstring s = p;
    const size_t k = s.find_last_of(L'\\');
    return k == std::wstring::npos ? s : s.substr(0, k);
}

static bool DirWritable(const std::wstring &dir)
{
    const std::wstring probe = dir + L"\\__w.tmp";
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    CloseHandle(h);
    return true;
}

// 成品目录：<程序目录>\bin\bin_lib\<库名-版本>\{include,lib,bin}
// 装到 Program Files 里写不动时，退到数据目录的同名结构，并在结果里写清路径。
std::wstring LibArtifactDir()
{
    std::wstring a = ExeDirPath() + L"\\bin\\bin_lib";
    EnsureDir(a);
    if (DirWritable(a))
        return a;
    std::wstring b = LibCacheDir() + L"\\bin\\bin_lib";
    EnsureDir(b);
    return b;
}

static void CountSources(const std::wstring &dir, int &count, int depth = 0)
{
    if (depth > 8 || count > 4000)
        return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    std::vector<std::wstring> subdirs;
    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            subdirs.push_back(fd.cFileName);
            continue;
        }
        const wchar_t *dot = wcsrchr(fd.cFileName, L'.');
        if (!dot)
            continue;
        if (!_wcsicmp(dot, L".c") || !_wcsicmp(dot, L".cc") || !_wcsicmp(dot, L".cpp") ||
            !_wcsicmp(dot, L".cxx") || !_wcsicmp(dot, L".c++"))
            ++count;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (const std::wstring &s : subdirs)
        CountSources(dir + L"\\" + s, count, depth + 1);
}

static void CopyTreeHeaders(const std::wstring &from, const std::wstring &to)
{
    EnsureDir(to);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        const std::wstring src = from + L"\\" + fd.cFileName;
        const std::wstring dst = to + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            CopyTreeHeaders(src, dst);
        else
            CopyFileW(src.c_str(), dst.c_str(), FALSE);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void CopyOnlyHeaders(const std::wstring &from, const std::wstring &to, int depth = 0)
{
    if (depth > 8)
        return;
    EnsureDir(to);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        const std::wstring src = from + L"\\" + fd.cFileName;
        const std::wstring dst = to + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            CopyOnlyHeaders(src, dst, depth + 1);
            continue;
        }
        const wchar_t *dot = wcsrchr(fd.cFileName, L'.');
        if (dot && (!_wcsicmp(dot, L".h") || !_wcsicmp(dot, L".hpp") || !_wcsicmp(dot, L".hxx") ||
                    !_wcsicmp(dot, L".hh") || !_wcsicmp(dot, L".inl")))
            CopyFileW(src.c_str(), dst.c_str(), FALSE);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

// 在几个常见位置找 cmake.exe：PATH、Program Files、数据目录下自己下的工具链。
static std::wstring FindCmakeExe()
{
    wchar_t buf[MAX_PATH * 2] = {};
    if (SearchPathW(nullptr, L"cmake.exe", nullptr, MAX_PATH * 2, buf, nullptr))
        return buf;

    std::vector<std::wstring> cands;
    wchar_t pf[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH))
        cands.push_back(std::wstring(pf) + L"\\CMake\\bin\\cmake.exe");
    if (GetEnvironmentVariableW(L"ProgramFiles(x86)", pf, MAX_PATH))
        cands.push_back(std::wstring(pf) + L"\\CMake\\bin\\cmake.exe");
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", pf, MAX_PATH))
        cands.push_back(std::wstring(pf) + L"\\Programs\\CMake\\bin\\cmake.exe");
    cands.push_back(ExeDirPath() + L"\\cmake\\bin\\cmake.exe");
    for (const std::wstring &c : cands)
        if (FileExists(c))
            return c;

    // 数据目录里的编译器/工具链（含「编译环境」下载的）里翻一层
    std::vector<std::wstring> roots;
    roots.push_back(StorageDataRoot() + L"\\cp");
    roots.push_back(StorageDataRoot());
    for (const std::wstring &root : roots)
    {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        do
        {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
                continue;
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                continue;
            const std::wstring base = root + L"\\" + fd.cFileName;
            const std::wstring direct = base + L"\\bin\\cmake.exe";
            if (FileExists(direct))
                return direct;
            WIN32_FIND_DATAW fd2;
            HANDLE h2 = FindFirstFileW((base + L"\\*").c_str(), &fd2);
            if (h2 == INVALID_HANDLE_VALUE)
                continue;
            do
            {
                if (!(fd2.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                    continue;
                const std::wstring deep = base + L"\\" + fd2.cFileName + L"\\bin\\cmake.exe";
                if (FileExists(deep))
                {
                    FindClose(h2);
                    FindClose(h);
                    return deep;
                }
            } while (FindNextFileW(h2, &fd2));
            FindClose(h2);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return std::wstring();
}

// 跑一条命令，输出追加到日志；返回退出码。
static bool RunToLog(const std::wstring &cmd, const std::wstring &dir, DWORD timeoutMs,
                     const std::wstring &logPath, DWORD &code)
{
    code = 1;
    EnsureDir(dir);
    HANDLE log = CreateFileW(logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (log == INVALID_HANDLE_VALUE)
        return false;
    std::string head = "> " + WideToUtf8(cmd) + "\r\n";
    DWORD w = 0;
    WriteFile(log, head.data(), static_cast<DWORD>(head.size()), &w, nullptr);
    SetHandleInformation(log, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = log;
    si.hStdError = log;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi = {};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                        dir.empty() ? nullptr : dir.c_str(), &si, &pi))
    {
        CloseHandle(log);
        return false;
    }
    const DWORD wait = WaitForSingleObject(pi.hProcess, timeoutMs);
    if (wait == WAIT_TIMEOUT)
        TerminateProcess(pi.hProcess, 1);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(log);
    return wait != WAIT_TIMEOUT;
}

// 取日志最后一段，用来在状态栏里说明构建为什么失败。
static std::wstring LogTail(const std::wstring &logPath, size_t maxChars = 320)
{
    HANDLE h = CreateFileW(logPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return std::wstring();
    LARGE_INTEGER size = {};
    GetFileSizeEx(h, &size);
    const long long want = (std::min)(static_cast<long long>(maxChars * 4), size.QuadPart);
    LARGE_INTEGER from = {};
    from.QuadPart = size.QuadPart - want;
    SetFilePointerEx(h, from, nullptr, FILE_BEGIN);
    std::string data(static_cast<size_t>(want), '\0');
    DWORD got = 0;
    if (!data.empty() && !ReadFile(h, data.data(), static_cast<DWORD>(data.size()), &got, nullptr))
        got = 0;
    CloseHandle(h);
    data.resize(got);
    std::wstring t = Utf8ToWide(data);
    // 压成一行，状态栏只放得下一行
    for (wchar_t &c : t)
        if (c == L'\r' || c == L'\n' || c == L'\t')
            c = L' ';
    const size_t keep = 160;
    if (t.size() > keep)
        t = L"…" + t.substr(t.size() - keep);
    return t;
}

bool LibBuildArtifacts(const std::wstring &srcDir, const std::wstring &name,
                       const std::wstring &version, std::wstring &outDir, std::wstring &err)
{
    outDir.clear();
    err.clear();

    std::wstring root = srcDir;
    if (!FileExists(root + L"\\CMakeLists.txt"))
    {
        // 有些包把真正的工程放一层子目录里
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
        std::vector<std::wstring> dirs;
        if (h != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
                    continue;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    dirs.push_back(fd.cFileName);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        for (const std::wstring &d : dirs)
        {
            const std::wstring cand = root + L"\\" + d;
            if (FileExists(cand + L"\\CMakeLists.txt"))
            {
                root = cand;
                break;
            }
        }
    }

    const std::wstring leaf =
        LibSafeName(name + L"-" + (version.empty() ? std::wstring(L"latest") : version));
    outDir = LibArtifactDir() + L"\\" + leaf;
    if (DirExists(outDir))
        RemoveTreeW(outDir);
    EnsureDir(outDir);

    int sources = 0;
    CountSources(root, sources);

    // 纯头文件库：没有 .c/.cpp，直接就是 include 目录
    if (sources == 0)
    {
        if (DirExists(root + L"\\include"))
            CopyTreeHeaders(root + L"\\include", outDir + L"\\include");
        else
            CopyOnlyHeaders(root, outDir + L"\\include");
        return DirExists(outDir + L"\\include");
    }

    if (!FileExists(root + L"\\CMakeLists.txt"))
    {
        err = L"这个库不是 CMake 工程，没法自动构建（只有 CMakeLists.txt 的项目能一键构建）";
        return false;
    }

    const std::wstring cmake = FindCmakeExe();
    if (cmake.empty())
    {
        err = L"没找到 cmake.exe：请把 CMake 装到 PATH，或用「编译环境」下载一份";
        return false;
    }

    const std::wstring buildDir = LibCacheDir() + L"\\build\\" + leaf;
    const std::wstring logPath = LibCacheDir() + L"\\build\\" + leaf + L".log";
    EnsureDir(LibCacheDir() + L"\\build");
    if (DirExists(buildDir))
        RemoveTreeW(buildDir);
    DeleteFileW(logPath.c_str());

    const std::wstring q = L"\"" + cmake + L"\"";
    const std::wstring cfg = q + L" -S \"" + root + L"\" -B \"" + buildDir +
                             L"\" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=\"" + outDir +
                             L"\" -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF -DBUILD_EXAMPLES=OFF"
                             L" -DCMAKE_POLICY_DEFAULT_CMP0091=NEW";
    DWORD code = 0;
    if (!RunToLog(cfg, buildDir, 15u * 60u * 1000u, logPath, code) || code != 0)
    {
        err = L"cmake 配置失败（" + std::to_wstring(code) + L"）：" + LogTail(logPath);
        return false;
    }
    const std::wstring build = q + L" --build \"" + buildDir + L"\" --config Release --parallel";
    if (!RunToLog(build, buildDir, 90u * 60u * 1000u, logPath, code) || code != 0)
    {
        err = L"编译失败（" + std::to_wstring(code) + L"）：" + LogTail(logPath);
        return false;
    }
    const std::wstring inst = q + L" --install \"" + buildDir + L"\" --config Release";
    if (!RunToLog(inst, buildDir, 15u * 60u * 1000u, logPath, code) || code != 0)
    {
        err = L"安装失败（" + std::to_wstring(code) + L"）：" + LogTail(logPath);
        return false;
    }

    // 有些工程 install 只装头文件，静态库落在 build 里，补一份到 lib
    if (!DirExists(outDir + L"\\lib"))
    {
        EnsureDir(outDir + L"\\lib");
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((buildDir + L"\\Release\\*.lib").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            h = FindFirstFileW((buildDir + L"\\*.lib").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE)
        {
            do
                CopyFileW((buildDir + L"\\Release\\" + fd.cFileName).c_str(),
                          (outDir + L"\\lib\\" + fd.cFileName).c_str(), FALSE);
            while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
    return true;
}

/* ------------------------------------------------------------------ */
/*  上次拉取记录                                                        */
/* ------------------------------------------------------------------ */

static std::wstring PullPath(LibLang lang)
{
    // 放数据目录根下，别混进下载目录（用户会打开那里翻压缩包/源码）
    return LibCacheDir() + L"\\pulls_" + (lang == LibLang::Cpp ? L"cpp" : L"py") + L".txt";
}

std::vector<LibPullRecord> LibLoadPulls(LibLang lang)
{
    std::vector<LibPullRecord> out;
    std::string data;
    if (NetReadLocalFile(PullPath(lang), data) != 0 || data.empty())
        return out;

    const std::wstring text = Utf8ToWide(data);
    size_t pos = 0;
    while (pos < text.size() && out.size() < 40)
    {
        size_t eol = text.find(L'\n', pos);
        if (eol == std::wstring::npos)
            eol = text.size();
        std::wstring line = text.substr(pos, eol - pos);
        pos = eol + 1;
        while (!line.empty() && (line.back() == L'\r' || line.back() == L' '))
            line.pop_back();
        if (line.empty())
            continue;

        std::vector<std::wstring> f;
        size_t p = 0;
        for (int i = 0; i < 3; ++i)
        {
            const size_t t = line.find(L'\t', p);
            if (t == std::wstring::npos)
                break;
            f.push_back(line.substr(p, t - p));
            p = t + 1;
        }
        if (f.size() < 3)
            continue;
        LibPullRecord r;
        r.name = f[0];
        r.version = f[1];
        r.when = f[2];
        r.note = line.substr(p);
        if (!r.name.empty())
            out.push_back(r);
    }
    return out;
}

void LibAppendPull(LibLang lang, const LibPullRecord &rec)
{
    std::vector<LibPullRecord> old = LibLoadPulls(lang);
    std::wstring body;
    body += rec.name + L"\t" + rec.version + L"\t" + rec.when + L"\t" + rec.note + L"\r\n";
    int kept = 0;
    for (const LibPullRecord &r : old)
    {
        if (kept >= 39)
            break;
        body += r.name + L"\t" + r.version + L"\t" + r.when + L"\t" + r.note + L"\r\n";
        ++kept;
    }
    WriteAll(PullPath(lang), WideToUtf8(body));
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
