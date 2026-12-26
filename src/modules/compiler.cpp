#include "compiler.h"
#include "consolewindow.h"
#include "codeeditor.h"
#include "compilewindow.h"
#include "syntax.h"
#include "core/globals.h"
#include "core/storage.h"
#include "core/types.h"
#include "commands.h"
#include "menu.h"
#include "resource.h"
#include "textfit.h"
#include <windows.h>
#include <string>
#include <map>
#include <vector>

#define COMP_KEY L"Software\\LegacyNotepad"

static const wchar_t *kCompDlgClass = L"LegacyCompilerDlg";
#define IDC_COMP_COMBO 5001
#define IDC_COMP_EDIT 5002
#define IDC_COMP_DEFAULT 5003
#define IDC_COMP_SEARCH 5010
#define IDC_COMP_LIBLIST 5011
#define IDC_COMP_SELLIST 5012
#define IDC_COMP_ADDLIB 5013
#define IDC_COMP_AUTO 5014
#define IDC_COMP_REMLIB 5015
#define IDC_COMP_MAP 5016
#define IDC_COMP_CLEARLIBS 5017
#define IDOK 1
#define IDCANCEL 2

static HWND g_compDlg = nullptr;
static HWND g_compCombo = nullptr;
static HWND g_compEdit = nullptr;
static HWND g_compSearch = nullptr;
static HWND g_compLibList = nullptr;
static HWND g_compSelList = nullptr;
static std::vector<LinkLibInfo> g_libShown;     // 搜索结果（与列表一一对应）
static std::vector<std::wstring> g_linkLibs;    // 当前语言已勾选的库
static std::wstring g_compCurrentId;
static std::map<std::wstring, std::wstring> g_compEdited;
static std::vector<std::wstring> g_compIds;
// File that the running compile is building — shown in the result window so
// it is obvious which source was compiled.
static std::wstring g_compileTarget;
// “编译并运行”：本次编译成功后要送进命令行窗口执行的产物路径
static std::wstring g_compileRunPath;
static bool g_runAfterCompile = false;

/* ------------------------------------------------------------------ */
/*  Default command templates per language                             */
/* ------------------------------------------------------------------ */

static std::wstring DefaultCommandFor(const std::wstring &id)
{
    static const std::map<std::wstring, std::wstring> defs = {
        {L"cpp", L"g++ -std=c++17 -Wall -O2 \"{file}\" -o \"{out}\""},
        {L"c", L"gcc -std=c11 -Wall -O2 \"{file}\" -o \"{out}\""},
        {L"cs", L"csc \"{file}\" /out:\"{out}\""},
        {L"java", L"javac -encoding UTF-8 \"{file}\""},
        {L"js", L"node \"{file}\""},
        {L"ts", L"tsc \"{file}\""},
        {L"py", L"python \"{file}\""},
        {L"php", L"php \"{file}\""},
        {L"go", L"go build -o \"{out}\" \"{file}\""},
        {L"rust", L"rustc \"{file}\" -o \"{out}\""},
        {L"lua", L"lua \"{file}\""},
        {L"sh", L"bash \"{file}\""},
        {L"ruby", L"ruby \"{file}\""},
        {L"swift", L"swiftc \"{file}\" -o \"{out}\""},
        {L"kotlin", L"kotlinc \"{file}\" -include-runtime -d \"{out}.jar\""},
        {L"dart", L"dart run \"{file}\""},
        {L"ps", L"powershell -NoProfile -File \"{file}\""},
        {L"perl", L"perl \"{file}\""},
        {L"r", L"Rscript \"{file}\""},
        {L"haskell", L"ghc \"{file}\" -o \"{out}\""},
        {L"scala", L"scala \"{file}\""},
        {L"groovy", L"groovy \"{file}\""},
        {L"objc", L"clang -fobjc-arc \"{file}\" -o \"{out}\""},
        {L"vb", L"vbc \"{file}\" /out:\"{out}\""},
        {L"cmake", L"cmake -S \"{dir}\" -B \"{dir}build\" && cmake --build \"{dir}build\" --config Release"},
        {L"qmake", L"qmake \"{file}\" -o Makefile && nmake"},
        {L"rc", L"rc /nologo \"{file}\" /fo \"{out}.res\""},
        {L"make", L"make -f \"{file}\""},
        {L"docker", L"docker build -f \"{file}\" ."},
        {L"proto", L"protoc --cpp_out=\"{dir}\" \"{file}\""},
        {L"zig", L"zig build-exe \"{file}\" -femit-bin=\"{out}\""},
        {L"nim", L"nim c -o:\"{out}\" \"{file}\""},
        {L"julia", L"julia \"{file}\""},
        {L"elixir", L"elixir \"{file}\""},
        {L"ocaml", L"ocaml \"{file}\""},
        {L"fsharp", L"dotnet fsi \"{file}\""},
        {L"asm", L"nasm -f win64 \"{file}\" -o \"{out}.obj\""},
        {L"glsl", L"glslangValidator \"{file}\""},
    };
    auto it = defs.find(id);
    return (it != defs.end()) ? it->second : std::wstring();
}

/* ------------------------------------------------------------------ */
/*  Registry persistence                                               */
/* ------------------------------------------------------------------ */

std::wstring CompilerCommandFor(const std::wstring &id)
{
    auto it = g_state.compilerCmds.find(id);
    if (it != g_state.compilerCmds.end() && !it->second.empty())
        return it->second;
    return DefaultCommandFor(id);
}

void SetCompilerCommand(const std::wstring &id, const std::wstring &cmd)
{
    g_state.compilerCmds[id] = cmd;
    std::wstring name = L"Compiler_" + id;
    StorageSetString(COMP_KEY, name.c_str(), cmd);
}

void LoadCompilerCommands()
{
    for (int i = 0; i < LanguageCount(); ++i)
    {
        const LanguageDef *L = LanguageByIndex(i);
        if (!L || !L->id)
            continue;
        std::wstring name = L"Compiler_" + std::wstring(L->id);
        std::wstring value;
        if (StorageGetString(COMP_KEY, name.c_str(), &value) && !value.empty())
        {
            g_state.compilerCmds[L->id] = value;
        }
    }
}

/* ------------------------------------------------------------------ */
/*  链接库：目录 / 勾选存储 / 头文件自动识别                            */
/* ------------------------------------------------------------------ */

struct CatalogDef
{
    const wchar_t *name;
    const wchar_t *headers;
    const wchar_t *note;
};

// 常见系统库 / 第三方库：名字、对应头文件（空格分隔）、说明。
// 自动检查只按头文件判断，宁可多给一个系统库也不漏。
static const CatalogDef kLinkLibs[] = {
    {L"user32", L"windows.h winuser.h", L"窗口、消息框、输入"},
    {L"gdi32", L"windows.h wingdi.h gdiplus.h", L"GDI 绘图"},
    {L"gdiplus", L"gdiplus.h", L"GDI+ 图像"},
    {L"comdlg32", L"commdlg.h windows.h", L"打开/保存对话框"},
    {L"shell32", L"shellapi.h shlobj.h", L"Shell、拖放、回收站"},
    {L"shlwapi", L"shlwapi.h", L"路径/字符串工具"},
    {L"ole32", L"ole2.h objbase.h combaseapi.h", L"COM"},
    {L"oleaut32", L"oleauto.h", L"OLE 自动化"},
    {L"uuid", L"guiddef.h initguid.h", L"IID/GUID 符号"},
    {L"ws2_32", L"winsock2.h ws2tcpip.h mstcpip.h", L"WinSock 网络"},
    {L"winhttp", L"winhttp.h", L"WinHTTP 客户端"},
    {L"wininet", L"wininet.h", L"WinINet"},
    {L"iphlpapi", L"iphlpapi.h", L"IP 助手（网卡/路由）"},
    {L"winmm", L"mmsystem.h timeapi.h", L"多媒体、精确计时"},
    {L"opengl32", L"GL/gl.h GL/glu.h", L"OpenGL"},
    {L"d3d11", L"d3d11.h", L"Direct3D 11"},
    {L"dxgi", L"dxgi.h dxgi1_2.h", L"DXGI"},
    {L"d2d1", L"d2d1.h d2d1_1.h", L"Direct2D"},
    {L"dwrite", L"dwrite.h dwrite_3.h", L"DirectWrite 文字"},
    {L"dwmapi", L"dwmapi.h", L"窗口毛玻璃/阴影"},
    {L"crypt32", L"wincrypt.h", L"证书/加密"},
    {L"bcrypt", L"bcrypt.h", L"BCrypt 加密"},
    {L"version", L"winver.h", L"版本信息"},
    {L"imm32", L"imm.h", L"输入法"},
    {L"urlmon", L"urlmon.h", L"URL Moniker 下载"},
    {L"psapi", L"psapi.h", L"进程内存信息"},
    {L"setupapi", L"setupapi.h", L"设备枚举"},
    {L"dbghelp", L"dbghelp.h", L"符号/栈回溯"},
    {L"wintrust", L"wintrust.h softpub.h", L"签名验证"},
    {L"odbc32", L"sql.h sqlext.h", L"ODBC"},
    {L"mpr", L"winnetwk.h", L"网络驱动器"},
    {L"pthread", L"pthread.h", L"POSIX 线程（MinGW/Unix）"},
    {L"dl", L"dlfcn.h", L"dlopen（Unix）"},
    {L"m", L"math.h cmath.h float.h", L"数学库（Unix 需要 -lm）"},
    {L"rt", L"aio.h mqueue.h", L"实时扩展（Unix）"},
    {L"curl", L"curl/curl.h", L"libcurl 网络"},
    {L"sqlite3", L"sqlite3.h", L"SQLite 数据库"},
    {L"z", L"zlib.h", L"zlib 压缩"},
    {L"png", L"png.h", L"libpng"},
    {L"jpeg", L"jpeglib.h", L"libjpeg"},
    {L"tiff", L"tiff.h tiffio.h", L"libtiff"},
    {L"webp", L"webp/decode.h webp/encode.h", L"libwebp"},
    {L"ssl", L"openssl/ssl.h", L"OpenSSL TLS"},
    {L"crypto", L"openssl/crypto.h openssl/evp.h", L"OpenSSL 加密"},
    {L"glfw3", L"GLFW/glfw3.h", L"GLFW 窗口"},
    {L"SDL2", L"SDL2/SDL.h SDL.h", L"SDL2"},
    {L"SDL2_image", L"SDL2/SDL_image.h", L"SDL2_image"},
    {L"SDL2_ttf", L"SDL2/SDL_ttf.h", L"SDL2_ttf"},
    {L"SDL2_mixer", L"SDL2/SDL_mixer.h", L"SDL2_mixer"},
    {L"freetype", L"freetype2/ft2build.h ft2build.h", L"FreeType 字体"},
    {L"openal", L"al.h AL/al.h", L"OpenAL 音频"},
    {L"vorbis", L"vorbis/vorbisfile.h", L"Vorbis 解码"},
    {L"ogg", L"ogg/ogg.h", L"Ogg 容器"},
    {L"sndfile", L"sndfile.h", L"libsndfile"},
    {L"portaudio", L"portaudio.h", L"PortAudio"},
    {L"libusb-1.0", L"libusb.h libusb-1.0/libusb.h", L"libusb"},
    {L"hidapi", L"hidapi/hidapi.h", L"hidapi"},
    {L"ncurses", L"ncurses.h curses.h", L"ncurses 终端"},
    {L"readline", L"readline/readline.h", L"GNU readline"},
    {L"X11", L"X11/Xlib.h", L"X11"},
    {L"glib-2.0", L"glib.h glib/gprintf.h", L"GLib"},
    {L"gtk-3", L"gtk/gtk.h", L"GTK3"},
    {L"mysqlclient", L"mysql/mysql.h", L"MySQL 客户端"},
    {L"pq", L"libpq-fe.h", L"PostgreSQL 客户端"},
    {L"boost_system", L"boost/system/error_code.h", L"Boost.System"},
    {L"boost_filesystem", L"boost/filesystem.hpp", L"Boost.Filesystem"},
    {L"opencv_core", L"opencv2/core.hpp opencv2/opencv.hpp", L"OpenCV 核心"},
    {L"opencv_imgproc", L"opencv2/imgproc.hpp opencv2/opencv.hpp", L"OpenCV 图像处理"},
};

std::vector<LinkLibInfo> LinkLibCatalog()
{
    std::vector<LinkLibInfo> out;
    for (const CatalogDef &d : kLinkLibs)
    {
        LinkLibInfo i;
        i.name = d.name;
        i.headers = d.headers;
        i.note = d.note;
        out.push_back(i);
    }
    return out;
}

static std::wstring Lower(std::wstring s)
{
    for (wchar_t &c : s)
        if (c >= L'A' && c <= L'Z')
            c = c - L'A' + L'a';
    return s;
}

static std::wstring Trimmed(const std::wstring &s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n'))
        ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n'))
        --b;
    return s.substr(a, b - a);
}

static std::wstring LibKey(const std::wstring &lang)
{
    return L"LinkLibs_" + lang;
}

std::vector<std::wstring> LinkLibsFor(const std::wstring &lang)
{
    std::vector<std::wstring> out;
    std::wstring v;
    if (lang.empty() || !StorageGetString(COMP_KEY, LibKey(lang).c_str(), &v))
        return out;
    size_t pos = 0;
    while (pos <= v.size())
    {
        const size_t semi = v.find(L';', pos);
        const std::wstring one = Trimmed(v.substr(pos, (semi == std::wstring::npos ? v.size() : semi) - pos));
        if (!one.empty())
            out.push_back(one);
        if (semi == std::wstring::npos)
            break;
        pos = semi + 1;
    }
    return out;
}

static void SaveLinkLibs(const std::wstring &lang, const std::vector<std::wstring> &libs)
{
    std::wstring v;
    for (size_t i = 0; i < libs.size(); ++i)
    {
        if (i)
            v += L';';
        v += libs[i];
    }
    StorageSetString(COMP_KEY, LibKey(lang).c_str(), v);
}

void LinkLibAdd(const std::wstring &lang, const std::wstring &lib)
{
    const std::wstring one = Trimmed(lib);
    if (lang.empty() || one.empty())
        return;
    std::vector<std::wstring> libs = LinkLibsFor(lang);
    for (const std::wstring &l : libs)
        if (_wcsicmp(l.c_str(), one.c_str()) == 0)
            return;
    libs.push_back(one);
    SaveLinkLibs(lang, libs);
}

void LinkLibRemove(const std::wstring &lang, const std::wstring &lib)
{
    std::vector<std::wstring> libs = LinkLibsFor(lang);
    std::vector<std::wstring> keep;
    for (const std::wstring &l : libs)
        if (_wcsicmp(l.c_str(), Trimmed(lib).c_str()) != 0)
            keep.push_back(l);
    SaveLinkLibs(lang, keep);
}

static std::wstring CustomMapKey(int i)
{
    return L"LinkLibMap_" + std::to_wstring(i);
}

std::vector<std::wstring> LinkLibCustomHeaders()
{
    std::vector<std::wstring> out;
    DWORD count = 0;
    if (!StorageGetDword(COMP_KEY, L"LinkLibMapCount", &count))
        return out;
    for (DWORD i = 0; i < count; ++i)
    {
        std::wstring v;
        if (StorageGetString(COMP_KEY, CustomMapKey(static_cast<int>(i)).c_str(), &v) && !v.empty())
            out.push_back(v);
    }
    return out;
}

void LinkLibAddCustomHeader(const std::wstring &header, const std::wstring &lib)
{
    const std::wstring h = Trimmed(header), l = Trimmed(lib);
    if (h.empty() || l.empty())
        return;
    std::wstring line = h + L"|" + l;
    std::vector<std::wstring> all = LinkLibCustomHeaders();
    for (const std::wstring &one : all)
        if (_wcsicmp(one.c_str(), line.c_str()) == 0)
            return;
    all.push_back(line);
    for (size_t i = 0; i < all.size(); ++i)
        StorageSetString(COMP_KEY, CustomMapKey(static_cast<int>(i)).c_str(), all[i]);
    StorageSetDword(COMP_KEY, L"LinkLibMapCount", static_cast<DWORD>(all.size()));
}

// 头文件名归一：去掉 <> / "" 和目录前缀，全小写。
static std::wstring HeaderBase(const std::wstring &header)
{
    std::wstring h = Trimmed(header);
    if (h.size() >= 2 && ((h.front() == L'<' && h.back() == L'>') || (h.front() == L'"' && h.back() == L'"')))
        h = h.substr(1, h.size() - 2);
    const size_t slash = h.find_last_of(L"\\/");
    if (slash != std::wstring::npos)
        h = h.substr(slash + 1);
    return Lower(Trimmed(h));
}

// 一条 include 是否命中某个头文件名（支持 "a/b.h" 与 "b.h" 互相匹配）。
static bool HeaderMatches(const std::wstring &includeName, const std::wstring &tableHeader)
{
    const std::wstring a = Lower(Trimmed(includeName));
    const std::wstring b = Lower(Trimmed(tableHeader));
    if (a.empty() || b.empty())
        return false;
    if (a == b)
        return true;
    if (HeaderBase(a) == HeaderBase(b))
        return true;
    // 表里只写了基名，源码写的是子目录路径（curl/curl.h 对 curl.h）
    return false;
}

std::vector<std::wstring> LinkLibAutoCheck(const std::wstring &lang, const std::wstring &source,
                                           std::vector<std::wstring> &unmatched)
{
    unmatched.clear();
    (void)lang;
    std::vector<std::wstring> found;
    if (source.empty())
        return found;

    // 1. 收集 #include 后面的头文件名
    std::vector<std::wstring> includes;
    size_t pos = 0;
    while ((pos = source.find(L"#", pos)) != std::wstring::npos)
    {
        // 只认行首的 #
        bool lineStart = true;
        for (size_t k = pos; k > 0; --k)
        {
            const wchar_t c = source[k - 1];
            if (c == L'\n' || c == L'\r')
                break;
            if (c != L' ' && c != L'\t')
            {
                lineStart = false;
                break;
            }
        }
        if (!lineStart)
        {
            ++pos;
            continue;
        }
        size_t p = pos + 1;
        while (p < source.size() && (source[p] == L' ' || source[p] == L'\t'))
            ++p;
        if (p + 7 > source.size() || Lower(source.substr(p, 7)) != L"include")
        {
            ++pos;
            continue;
        }
        p += 7;
        while (p < source.size() && (source[p] == L' ' || source[p] == L'\t'))
            ++p;
        if (p >= source.size())
            break;
        const wchar_t open = source[p];
        const wchar_t close = (open == L'<') ? L'>' : (open == L'"' ? L'"' : 0);
        if (!close)
        {
            ++pos;
            continue;
        }
        const size_t end = source.find(close, p + 1);
        if (end == std::wstring::npos)
            break;
        includes.push_back(Trimmed(source.substr(p + 1, end - p - 1)));
        pos = end + 1;
    }

    // 2. 自定义映射优先
    std::vector<std::wstring> custom = LinkLibCustomHeaders();
    bool usedCustom[512] = {};
    auto addFound = [&](const std::wstring &lib) {
        const std::wstring l = Trimmed(lib);
        if (l.empty())
            return;
        for (const std::wstring &f : found)
            if (_wcsicmp(f.c_str(), l.c_str()) == 0)
                return;
        found.push_back(l);
    };

    for (const std::wstring &inc : includes)
    {
        bool hit = false;
        for (size_t i = 0; i < custom.size() && i < 512; ++i)
        {
            const std::wstring &one = custom[i];
            const size_t bar = one.find(L'|');
            if (bar == std::wstring::npos)
                continue;
            const std::wstring h = Trimmed(one.substr(0, bar));
            const std::wstring l = Trimmed(one.substr(bar + 1));
            if (HeaderMatches(inc, h))
            {
                addFound(l);
                usedCustom[i] = true;
                hit = true;
            }
        }
        if (hit)
            continue;

        // 3. 内置表
        for (const CatalogDef &d : kLinkLibs)
        {
            std::wstring headers = d.headers;
            size_t sp = 0;
            while (sp <= headers.size())
            {
                const size_t next = headers.find(L' ', sp);
                const std::wstring one = headers.substr(sp, (next == std::wstring::npos ? headers.size() : next) - sp);
                if (HeaderMatches(inc, one))
                {
                    addFound(d.name);
                    hit = true;
                }
                if (next == std::wstring::npos)
                    break;
                sp = next + 1;
            }
        }
        if (!hit)
        {
            // 4. 路径首段就是库名（SDL2/xxx.h、openssl/ssl.h 之类）
            const size_t slash = inc.find_first_of(L"/\\");
            if (slash != std::wstring::npos)
            {
                const std::wstring seg = inc.substr(0, slash);
                for (const CatalogDef &d : kLinkLibs)
                    if (_wcsicmp(d.name, seg.c_str()) == 0)
                    {
                        addFound(d.name);
                        hit = true;
                        break;
                    }
            }
        }
        if (!hit)
            unmatched.push_back(inc);
    }
    (void)usedCustom;
    return found;
}

std::wstring LinkLibFlagsFor(const std::wstring &cmd, const std::vector<std::wstring> &libs)
{
    if (libs.empty())
        return L"";
    const std::wstring lower = Lower(cmd);
    const bool msvc = lower.find(L"cl.exe") != std::wstring::npos ||
                      lower.find(L" link") != std::wstring::npos ||
                      lower.find(L"clang-cl") != std::wstring::npos;
    std::wstring flags;
    for (const std::wstring &lib : libs)
    {
        if (lib.empty())
            continue;
        std::wstring one = lib;
        if (msvc)
        {
            if (one.size() < 4 || Lower(one.substr(one.size() - 4)) != L".lib")
                one += L".lib";
        }
        else
        {
            one = L"-l" + one;
        }
        if (!flags.empty())
            flags += L" ";
        flags += one;
    }
    return flags;
}

/* ------------------------------------------------------------------ */
/*  Helpers                                                            */
/* ------------------------------------------------------------------ */

static void SplitPath(const std::wstring &full, std::wstring &dir, std::wstring &name)
{
    size_t slash = full.find_last_of(L"\\/");
    std::wstring leaf = (slash == std::wstring::npos) ? full : full.substr(slash + 1);
    dir = (slash == std::wstring::npos) ? L"" : full.substr(0, slash + 1);
    size_t dot = leaf.find_last_of(L'.');
    name = (dot == std::wstring::npos) ? leaf : leaf.substr(0, dot);
}

static std::wstring ReplaceAll(std::wstring s, const std::wstring &from, const std::wstring &to)
{
    if (from.empty())
        return s;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::wstring::npos)
    {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

static std::wstring ApplyLinkLibs(std::wstring cmd, const std::wstring &id)
{
    const std::vector<std::wstring> libs = LinkLibsFor(id);
    if (libs.empty())
        return cmd;
    const std::wstring flags = LinkLibFlagsFor(cmd, libs);
    if (flags.empty())
        return cmd;
    if (cmd.find(L"{libs}") != std::wstring::npos)
        return ReplaceAll(cmd, L"{libs}", flags);
    return cmd + L" " + flags;
}

static std::wstring BytesToWide(const std::vector<BYTE> &bytes)
{
    if (bytes.empty())
        return L"";
    // Try strict UTF-8 first.
    int wc = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                 reinterpret_cast<const char *>(bytes.data()),
                                 static_cast<int>(bytes.size()), nullptr, 0);
    if (wc > 0)
    {
        std::wstring out(wc, L'\0');
        MultiByteToWideChar(CP_UTF8, 0,
                            reinterpret_cast<const char *>(bytes.data()),
                            static_cast<int>(bytes.size()), &out[0], wc);
        return out;
    }
    // Fall back to the ANSI code page.
    int wc2 = MultiByteToWideChar(CP_ACP, 0,
                                  reinterpret_cast<const char *>(bytes.data()),
                                  static_cast<int>(bytes.size()), nullptr, 0);
    std::wstring out(wc2, L'\0');
    MultiByteToWideChar(CP_ACP, 0,
                        reinterpret_cast<const char *>(bytes.data()),
                        static_cast<int>(bytes.size()), &out[0], wc2);
    return out;
}

/* ------------------------------------------------------------------ */
/*  Compile runner (background thread so the UI never blocks)          */
/* ------------------------------------------------------------------ */

static volatile LONG g_compileBusy = 0; // re-entry guard
bool g_ignoreCheck = false;            // "force compile": suppress code-check popup

struct CompileJob
{
    HWND hwndMain;        // window to post the completion message to
    std::wstring cmd;     // fully substituted command line
    std::wstring workDir; // working directory for the child process
    std::wstring outFile; // temp file that captures stdout+stderr
    HANDLE hOut;          // handle of the output file (inherited by child)
};

// 显示用截断：命令由用户在「编译设置」里任意填写，直接拼进对话框会撑爆窗口，
// 所以长文本只留前 N 个字符再加省略标记。
static std::wstring ClampForDisplay(const std::wstring &text, size_t maxLen = 2000)
{
    if (text.size() <= maxLen)
        return text;
    return text.substr(0, maxLen) + L"…（命令过长，已截断显示）";
}

// 唯一的临时输出文件名：进程 ID + 递增计数 + 毫秒时间，配 CREATE_NEW 原子创建，
// 既不会撞上别人预置的同名文件（避免跟随重解析点），也不会让多开实例互相覆盖。
static std::wstring MakeUniqueTempPath()
{
    wchar_t tmpPath[MAX_PATH] = {0};
    GetTempPathW(MAX_PATH, tmpPath);
    static volatile LONG counter = 0;
    const LONG seq = InterlockedIncrement(&counter);
    const unsigned long long now = GetTickCount64();
    std::wstring leaf = L"qingxinotepad_build_" +
                        std::to_wstring(GetCurrentProcessId()) + L"_" +
                        std::to_wstring(now) + L"_" +
                        std::to_wstring(seq) + L".tmp";
    return std::wstring(tmpPath) + leaf;
}

static DWORD WINAPI CompileWorker(LPVOID param)
{
    CompileJob *job = static_cast<CompileJob *>(param);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdError = si.hStdOutput = job->hOut; // file handle, valid on this thread
    PROCESS_INFORMATION pi = {};
    std::vector<wchar_t> buf(job->cmd.begin(), job->cmd.end());
    buf.push_back(L'\0');
    const wchar_t *workDir = job->workDir.empty() ? nullptr : job->workDir.c_str();

    CompileResult *res = new CompileResult();
    BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, workDir, &si, &pi);
    if (!ok)
    {
        DWORD err = GetLastError();
        std::wstring msg = L"无法启动编译器命令。\n错误码: " + std::to_wstring(err) +
                           L"\n\n命令:\n" + ClampForDisplay(job->cmd);
        res->output = msg;
        res->success = false;
        CloseHandle(job->hOut);
        DeleteFileW(job->outFile.c_str());
        PostMessageW(job->hwndMain, WM_APP_COMPILE_DONE, reinterpret_cast<WPARAM>(res), 0);
        delete job;
        return 0;
    }

    DWORD waitRes = WaitForSingleObject(pi.hProcess, 60000);
    res->timedOut = (waitRes == WAIT_TIMEOUT);
    if (res->timedOut)
        TerminateProcess(pi.hProcess, 1);

    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(job->hOut);

    HANDLE hIn = CreateFileW(job->outFile.c_str(), GENERIC_READ, 0, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    std::vector<BYTE> data;
    if (hIn != INVALID_HANDLE_VALUE)
    {
        DWORD sz = GetFileSize(hIn, nullptr);
        if (sz == INVALID_FILE_SIZE)
            sz = 0;
        // 编译输出也要有上限：失控的编译器可能吐出几个 G 的日志
        if (sz > 32u * 1024u * 1024u)
            sz = 32u * 1024u * 1024u;
        data.resize(sz);
        DWORD rd = 0;
        if (sz > 0 && !ReadFile(hIn, data.data(), sz, &rd, nullptr))
            rd = 0;
        data.resize(rd);
        CloseHandle(hIn);
    }
    DeleteFileW(job->outFile.c_str());

    std::wstring output = BytesToWide(data);
    if (res->timedOut)
        output = (output.empty() ? L"" : output + L"\n\n") + L"编译超时（60 秒），已终止进程。";
    res->success = (!res->timedOut) && (exitCode == 0);
    if (res->success && output.empty())
        output = L"编译成功。";
    res->output = output;

    PostMessageW(job->hwndMain, WM_APP_COMPILE_DONE, reinterpret_cast<WPARAM>(res), 0);
    delete job;
    return 0;
}

void BuildCompileLang(const std::wstring &id)
{
    // Re-entry guard: a compile is already running on its own thread.
    if (InterlockedCompareExchange(&g_compileBusy, 1, 0) != 0)
        return;

    // 1. Ensure we have a file on disk to compile (UI-thread work only).
    if (g_state.filePath.empty())
    {
        FileSaveAs();
        if (g_state.filePath.empty())
        {
            g_ignoreCheck = false;
            InterlockedExchange(&g_compileBusy, 0);
            return;
        }
    }
    if (g_state.modified)
    {
        FileSave();
        if (g_state.modified)
        {
            g_ignoreCheck = false;
            InterlockedExchange(&g_compileBusy, 0);
            return; // save failed / cancelled
        }
    }

    std::wstring cmd = CompilerCommandFor(id);
    if (cmd.empty())
    {
        MessageBoxW(g_hwndMain, L"该语言尚未配置编译器命令。\n请通过菜单 编译 → 编译设置... 进行设置。",
                    L"编译", MB_ICONINFORMATION | MB_OK);
        g_ignoreCheck = false;
        InterlockedExchange(&g_compileBusy, 0);
        return;
    }

    // 2. Substitute placeholders.
    g_compileTarget = g_state.filePath;
    std::wstring dir, name;
    SplitPath(g_state.filePath, dir, name);
    std::wstring out = dir + name + L".exe";
    g_compileRunPath = out;
    cmd = ReplaceAll(cmd, L"{file}", g_state.filePath);
    cmd = ReplaceAll(cmd, L"{dir}", dir);
    cmd = ReplaceAll(cmd, L"{name}", name);
    cmd = ReplaceAll(cmd, L"{out}", out);
    cmd = ApplyLinkLibs(cmd, id);

    // 3. Redirect output to a temp file with a unique name, created atomically
    //    (CREATE_NEW) so a pre-planted file or reparse point at a fixed path
    //    cannot be followed/truncated, and parallel instances never share one.
    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;
    std::wstring outFile = MakeUniqueTempPath();
    HANDLE hOut = CreateFileW(outFile.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa,
                              CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (hOut == INVALID_HANDLE_VALUE)
    {
        ShowCompileResult(g_hwndMain, L"无法创建临时输出文件。", false);
        g_ignoreCheck = false;
        InterlockedExchange(&g_compileBusy, 0);
        return;
    }

    // 4. Spawn the worker; the UI thread returns immediately.
    CompileJob *job = new CompileJob();
    job->hwndMain = g_hwndMain;
    job->cmd = cmd;
    job->workDir = dir;
    job->outFile = outFile;
    job->hOut = hOut;

    HANDLE hThread = CreateThread(nullptr, 0, CompileWorker, job, 0, nullptr);
    if (!hThread)
    {
        DWORD err = GetLastError();
        CloseHandle(hOut);
        DeleteFileW(outFile.c_str());
        delete job;
        ShowCompileResult(g_hwndMain,
                          L"无法创建编译线程。\n错误码: " + std::to_wstring(err), false);
        g_ignoreCheck = false;
        InterlockedExchange(&g_compileBusy, 0);
        return;
    }
    CloseHandle(hThread);

    // Disable the compile commands while a build runs.
    HMENU hMenu = GetMenu(g_hwndMain);
    if (hMenu)
    {
        EnableMenuItem(hMenu, IDM_BUILD_COMPILE, MF_BYCOMMAND | MF_GRAYED);
        for (int i = 0; i < LanguageCount(); ++i)
        {
            const LanguageDef *L = LanguageByIndex(i);
            if (L && L->id && id == L->id)
                EnableMenuItem(hMenu, IDM_BUILD_LANG_BASE + i, MF_BYCOMMAND | MF_GRAYED);
        }
    }
}

void BuildCompile()
{
    const LanguageDef *L = LanguageFromPath(g_state.filePath);
    std::wstring id = (L && L->id) ? std::wstring(L->id) : L"text";
    BuildCompileLang(id);
}

// 解释型语言：没有「编译产物」，直接交给解释器跑。
bool CompilerRunsDirectly(const std::wstring &id)
{
    static const wchar_t *kDirect[] = {L"py",  L"js",   L"ts",  L"php", L"lua", L"sh",
                                       L"ruby", L"perl", L"r",   L"julia", L"dart", L"elixir",
                                       L"ocaml", L"ps",  L"scala", L"groovy", L"fsharp"};
    for (const wchar_t *one : kDirect)
        if (id == one)
            return true;
    return false;
}

// 运行并打开：保存文件，然后把「解释器 + 源文件」直接丢进命令行窗口。
// 不走编译流程，也不弹结果对话框 —— 输出实时刷在命令行里。
static void RunCurrentFileDirect(HWND hwndMain)
{
    if (g_state.filePath.empty())
    {
        FileSaveAs();
        if (g_state.filePath.empty())
            return;
    }
    if (g_state.modified)
    {
        FileSave();
        if (g_state.modified)
            return;
    }

    const LanguageDef *L = LanguageFromPath(g_state.filePath);
    const std::wstring id = (L && L->id) ? std::wstring(L->id) : L"text";
    std::wstring cmd = CompilerCommandFor(id);
    if (cmd.empty())
    {
        MessageBoxW(hwndMain, L"该语言尚未配置运行命令。\n请通过菜单 编译 → 编译器命令设置… 进行设置。",
                    L"运行", MB_ICONINFORMATION | MB_OK);
        return;
    }

    std::wstring dir, name;
    SplitPath(g_state.filePath, dir, name);
    const std::wstring out = dir + name + L".exe";
    cmd = ReplaceAll(cmd, L"{file}", g_state.filePath);
    cmd = ReplaceAll(cmd, L"{dir}", dir);
    cmd = ReplaceAll(cmd, L"{name}", name);
    cmd = ReplaceAll(cmd, L"{out}", out);
    ConsoleRunLine(cmd);
}

// 编译并运行：正常编译一次，成功后在命令行窗口里执行编译产物。
void BuildCompileRun()
{
    // 解释型语言没有产物可跑，直接"运行并打开"
    const LanguageDef *cur = LanguageFromPath(g_state.filePath);
    const std::wstring curId = (cur && cur->id) ? std::wstring(cur->id) : L"text";
    if (CompilerRunsDirectly(curId))
    {
        RunCurrentFileDirect(g_hwndMain);
        return;
    }

    // 已有编译在跑就不排队，避免两个产物抢同一个输出文件
    if (InterlockedCompareExchange(&g_compileBusy, 0, 0) != 0)
        return;
    g_runAfterCompile = true;
    BuildCompile();
    // BuildCompileLang 的所有提前返回都会把 busy 清回 0，据此判断没真正开始
    if (InterlockedCompareExchange(&g_compileBusy, 0, 0) == 0)
        g_runAfterCompile = false;
}

// "Ignore checks, force compile": build the current file while suppressing
// the debounced code-check popup for the duration of the build.
void BuildCompileForce()
{
    g_ignoreCheck = true;                // suppress check popups for the build
    CE_SuppressPendingCheck(g_hwndEditor); // cancel the already-pending check popup
    BuildCompile();
    // g_ignoreCheck is cleared again when the build finishes (CompileNotifyDone)
    // or when a compile fails to start (every early return in BuildCompileLang).
}

// 「编译」菜单里的代码检查开关：拨一下全局关 / 开，并记住选择。
void BuildToggleCodeCheck()
{
    // 已经「禁止代码检查」时这个开关失效，不能绕过禁止
    if (g_state.noCodeCheck)
    {
        MessageBoxW(g_hwndMain, L"已勾选「禁止代码检查」，请先取消它再打开代码检查。",
                    L"代码检查", MB_OK | MB_ICONINFORMATION);
        return;
    }
    g_state.codeCheck = !g_state.codeCheck;
    StorageSetDword(COMP_KEY, L"CodeCheck", g_state.codeCheck ? 1u : 0u);
    HMENU hMenu = GetMenu(g_hwndMain);
    if (hMenu)
    {
        CheckMenuItem(hMenu, IDM_BUILD_CODECHECK,
                      MF_BYCOMMAND | (g_state.codeCheck ? MF_CHECKED : MF_UNCHECKED));
        DrawMenuBar(g_hwndMain);
    }
    CE_SetCodeCheck(g_hwndEditor);
}

// 「编译」菜单里的「禁止代码检查」：勾上就强制关闭检查，并让上面的开关置灰；
// 取消勾选后检查开关恢复可用（是否真的开启仍由那个开关决定）。
void BuildToggleNoCodeCheck()
{
    g_state.noCodeCheck = !g_state.noCodeCheck;
    if (g_state.noCodeCheck)
    {
        g_state.codeCheck = false;
        CE_SuppressPendingCheck(g_hwndEditor);
    }
    StorageSetDword(COMP_KEY, L"NoCodeCheck", g_state.noCodeCheck ? 1u : 0u);
    RebuildBuildMenu();
    CE_SetCodeCheck(g_hwndEditor);
}

// Called from the main window's WndProc on WM_APP_COMPILE_DONE.
void CompileNotifyDone(HWND hwnd, WPARAM wParam)
{
    g_ignoreCheck = false; // force-compile window over
    CompileResult *res = reinterpret_cast<CompileResult *>(wParam);
    if (res)
    {
        const bool ok = res->success != FALSE;
        std::wstring shown;
        if (!g_compileTarget.empty())
            shown = L"编译目标：" + g_compileTarget + L"\r\n\r\n";
        shown += res->output;
        ShowCompileResult(hwnd, shown, ok);
        const bool runIt = g_runAfterCompile && ok;
        delete res;

        // 编译并运行：编译成功后把刚产出的可执行文件交给命令行窗口，
        // 工作目录就是源文件所在目录（与控制台窗口的启动目录一致）。
        if (runIt)
        {
            g_runAfterCompile = false;
            if (!g_compileRunPath.empty())
                ConsoleRunBuiltExe(g_compileRunPath);
        }
    }
    g_runAfterCompile = false;
    InterlockedExchange(&g_compileBusy, 0);
    HMENU hMenu = GetMenu(hwnd);
    if (hMenu)
    {
        EnableMenuItem(hMenu, IDM_BUILD_COMPILE, MF_BYCOMMAND | MF_ENABLED);
        for (int i = 0; i < LanguageCount(); ++i)
            EnableMenuItem(hMenu, IDM_BUILD_LANG_BASE + i, MF_BYCOMMAND | MF_ENABLED);
    }
}

/* ------------------------------------------------------------------ */
/*  Compiler settings dialog                                           */
/* ------------------------------------------------------------------ */

static std::wstring EditText(HWND hEdit)
{
    int len = GetWindowTextLengthW(hEdit);
    std::wstring s(len, L'\0');
    GetWindowTextW(hEdit, &s[0], len + 1);
    return s;
}

static std::wstring EffectiveCommand(const std::wstring &id)
{
    auto it = g_compEdited.find(id);
    if (it != g_compEdited.end())
        return it->second;
    return CompilerCommandFor(id);
}

static void CompDlgLoadCurrent(HWND hwnd)
{
    (void)hwnd;
    SetWindowTextW(g_compEdit, EffectiveCommand(g_compCurrentId).c_str());
}

static void CompDlgCommitCurrent()
{
    if (!g_compCurrentId.empty())
        g_compEdited[g_compCurrentId] = EditText(g_compEdit);
}

static void CompDlgSelect(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(g_compIds.size()))
        return;
    CompDlgCommitCurrent();
    g_compCurrentId = g_compIds[idx];
    CompDlgLoadCurrent(nullptr);
}

/* ---------- 链接库面板 ---------- */

static void FillSelectedLibs()
{
    if (!g_compSelList)
        return;
    SendMessageW(g_compSelList, LB_RESETCONTENT, 0, 0);
    for (const std::wstring &l : g_linkLibs)
        SendMessageW(g_compSelList, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(l.c_str()));
}

static void FilterLibs()
{
    if (!g_compLibList)
        return;
    const std::wstring q = Lower(Trimmed(EditText(g_compSearch)));
    g_libShown.clear();
    SendMessageW(g_compLibList, LB_RESETCONTENT, 0, 0);
    const std::vector<LinkLibInfo> all = LinkLibCatalog();
    for (const LinkLibInfo &i : all)
    {
        const std::wstring key = Lower(i.name + L" " + i.headers + L" " + i.note);
        if (!q.empty() && key.find(q) == std::wstring::npos)
            continue;
        g_libShown.push_back(i);
        std::wstring line = i.name + L"    [" + i.headers + L"]    " + i.note;
        SendMessageW(g_compLibList, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line.c_str()));
    }
    if (!g_libShown.empty())
        SendMessageW(g_compLibList, LB_SETCURSEL, 0, 0);
}

static void ReloadLibsForLang()
{
    g_linkLibs = LinkLibsFor(g_compCurrentId);
    FillSelectedLibs();
}

// 「自定义头文件 → 库」小对话框：两个输入框（头文件、库名）
struct LibMapDlgState
{
    HWND dlg = nullptr;
    HWND hHeader = nullptr;
    HWND hLib = nullptr;
    bool ok = false;
};

static const wchar_t *kLibMapClass = L"QingxiLibMapDlg";

static LRESULT CALLBACK LibMapDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    LibMapDlgState *st = reinterpret_cast<LibMapDlgState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg)
    {
    case WM_CREATE:
    {
        CREATESTRUCTW *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        st = static_cast<LibMapDlgState *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->dlg = hwnd;
        const int w = 560;
        st->hHeader = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                                      14, 40, w - 28, 24, hwnd, reinterpret_cast<HMENU>(101), nullptr, nullptr);
        st->hLib = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                                   14, 86, w - 28, 24, hwnd, reinterpret_cast<HMENU>(102), nullptr, nullptr);
        CreateWindowExW(0, L"STATIC", L"头文件（例如 mylib/mylib.h 或 mylib.h）", WS_CHILD | WS_VISIBLE,
                        14, 22, w - 28, 18, hwnd, nullptr, nullptr, nullptr);
        CreateWindowExW(0, L"STATIC", L"需要链接的库名（gcc 填 mylib → -lmylib；MSVC 填 mylib → mylib.lib）",
                        WS_CHILD | WS_VISIBLE, 14, 68, w - 28, 18, hwnd, nullptr, nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"确定", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, w - 14 - 70 - 12 - 70,
                        124, 70, 26, hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, w - 14 - 70, 124, 70, 26,
                        hwnd, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
        EnumChildWindows(hwnd, [](HWND h, LPARAM lp) -> BOOL
                         {
                             SendMessageW(h, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
                             return TRUE;
                         },
                         reinterpret_cast<LPARAM>(UiFont()));
        SetFocus(st->hHeader);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK)
        {
            if (st)
            {
                st->ok = !Trimmed(EditText(st->hHeader)).empty() && !Trimmed(EditText(st->hLib)).empty();
                if (st->ok)
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            return 0;
        }
        if (LOWORD(wParam) == IDCANCEL)
        {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static bool PromptLibMap(HWND owner, std::wstring &header, std::wstring &lib)
{
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = LibMapDlgProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kLibMapClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    LibMapDlgState st;
    RECT rcOwner = {};
    GetWindowRect(owner, &rcOwner);
    const int w = 594, h = 195;
    HWND dlg = CreateWindowExW(0, kLibMapClass, L"自定义头文件 → 链接库",
                               WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                               rcOwner.left + 80, rcOwner.top + 80, w, h, owner, nullptr, wc.hInstance, &st);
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
    if (st.ok)
    {
        header = Trimmed(EditText(st.hHeader));
        lib = Trimmed(EditText(st.hLib));
    }
    return st.ok;
}

// 从当前编辑器源码自动识别库
static void DoAutoCheckLibs()
{
    if (g_compCurrentId.empty())
        return;
    const std::wstring source = g_hwndEditor ? CE_GetText(g_hwndEditor) : std::wstring();
    std::vector<std::wstring> unmatched;
    const std::vector<std::wstring> found = LinkLibAutoCheck(g_compCurrentId, source, unmatched);
    for (const std::wstring &l : found)
    {
        LinkLibAdd(g_compCurrentId, l);
    }
    g_linkLibs = LinkLibsFor(g_compCurrentId);
    FillSelectedLibs();

    std::wstring msg;
    if (found.empty())
        msg = L"当前代码的 #include 没有匹配到已知库。";
    else
    {
        msg = L"已自动勾选 " + std::to_wstring(found.size()) + L" 个链接库：\n\n";
        for (const std::wstring &l : found)
            msg += L"  " + l + L"\n";
    }
    if (!unmatched.empty())
    {
        msg += L"\n以下头文件还不认识（可点「自定义头文件…」建立映射）：\n";
        int shown = 0;
        for (const std::wstring &h : unmatched)
        {
            if (shown++ >= 12)
            {
                msg += L"  …\n";
                break;
            }
            msg += L"  " + h + L"\n";
        }
    }
    MessageBoxW(g_compDlg, msg.c_str(), L"自动检查链接库", MB_OK | MB_ICONINFORMATION);
}

LRESULT CALLBACK CompilerDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        HFONT hFont = UiFont();
        const std::wstring hintText = L"占位符: {file}=文件完整路径   {dir}=所在目录   {name}=文件名(不含扩展名)   {out}=输出程序路径   {libs}=已勾选的链接库参数";
        const std::wstring defText = L"恢复默认";
        const std::wstring okText = L"确定";
        const std::wstring cancelText = L"取消";
        const int defW = FitButtonWidth(hFont, defText, 30, 90);
        const int okW = FitButtonWidth(hFont, okText, 30, 70);
        const int cancelW = FitButtonWidth(hFont, cancelText, 30, 70);
        // 全部尺寸按实测字体高度排布，再按非客户区反推窗口大小，
        // 否则高 DPI 下固定 175 像素会把底部按钮切掉
        int fontH = 16;
        {
            HDC dc = GetDC(hwnd);
            if (dc)
            {
                HGDIOBJ old = SelectObject(dc, hFont);
                TEXTMETRICW tm = {};
                if (GetTextMetricsW(dc, &tm))
                    fontH = tm.tmHeight + tm.tmExternalLeading;
                SelectObject(dc, old);
                ReleaseDC(hwnd, dc);
            }
        }
        const int padY = 14;
        const int gap = 8;
        const int ctlH = fontH + 8;
        const int btnH = fontH + 12;

        int hintW = FitLabelWidth(hFont, hintText, 24);
        if (hintW < 520)
            hintW = 520;
        const int contentW = hintW + 28;
        const int btnRowW = defW + 20 + okW + 12 + cancelW;
        int dlgW = contentW;
        if (dlgW < 920)
            dlgW = 920;
        if (dlgW < btnRowW + 28)
            dlgW = btnRowW + 28;
        const int editW = dlgW - 28;

        const int yCombo = padY;
        const int yEdit = yCombo + ctlH + gap;
        const int yHint = yEdit + ctlH + gap;
        // 链接库面板：左边搜索结果，右边该语言已勾选的库
        const int yLibLbl = yHint + fontH + 4 + gap;
        const int ySearch = yLibLbl + fontH + 2;
        const int yListLbl = ySearch + ctlH + 6;
        const int yLists = yListLbl + fontH + 2;
        const int libListH = 112;
        const int yLibBtn = yLists + libListH + 10;
        const int yBtn = yLibBtn + btnH + gap;
        const int clientH = yBtn + btnH + padY;

        RECT rc = {0, 0, dlgW, clientH};
        const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
        const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
        AdjustWindowRectEx(&rc, style, FALSE, exStyle);
        SetWindowPos(hwnd, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

        g_compCombo = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                      14, yCombo, editW, 300, hwnd, reinterpret_cast<HMENU>(IDC_COMP_COMBO), nullptr, nullptr);
        g_compEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                                     14, yEdit, editW, ctlH, hwnd, reinterpret_cast<HMENU>(IDC_COMP_EDIT), nullptr, nullptr);
        HWND hHint = CreateWindowExW(0, L"STATIC", hintText.c_str(),
                                     WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP, 14, yHint, hintW, fontH + 4, hwnd, nullptr, nullptr, nullptr);

        // 链接库：标题 + 搜索框 + 结果列表 + 已勾选列表 + 操作按钮
        const int leftW = (editW - 12) * 3 / 5;
        const int rightX = 14 + leftW + 12;
        const int rightW = dlgW - 14 - rightX;
        HWND hLibLbl = CreateWindowExW(0, L"STATIC",
                                       L"链接库：勾选后会加到编译命令末尾（支持按库名 / 头文件名搜索）",
                                       WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP, 14, yLibLbl, editW, fontH + 2,
                                       hwnd, nullptr, nullptr, nullptr);
        g_compSearch = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                                       14, ySearch, leftW, ctlH, hwnd, reinterpret_cast<HMENU>(IDC_COMP_SEARCH), nullptr, nullptr);
        HWND hLbl1 = CreateWindowExW(0, L"STATIC", L"搜索库（名字 / 头文件 / 说明）", WS_CHILD | WS_VISIBLE,
                                     14, yListLbl, leftW, fontH + 2, hwnd, nullptr, nullptr, nullptr);
        g_compLibList = CreateWindowExW(0, L"LISTBOX", L"",
                                        WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_NOTIFY,
                                        14, yLists, leftW, libListH, hwnd, reinterpret_cast<HMENU>(IDC_COMP_LIBLIST), nullptr, nullptr);
        HWND hLbl2 = CreateWindowExW(0, L"STATIC", L"该语言已链接的库", WS_CHILD | WS_VISIBLE,
                                     rightX, yListLbl, rightW, fontH + 2, hwnd, nullptr, nullptr, nullptr);
        g_compSelList = CreateWindowExW(0, L"LISTBOX", L"",
                                        WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_NOTIFY,
                                        rightX, yLists, rightW, libListH, hwnd, reinterpret_cast<HMENU>(IDC_COMP_SELLIST), nullptr, nullptr);

        const std::wstring addText = L"添加链接库";
        const std::wstring autoText = L"自动检查";
        const std::wstring remText = L"移除";
        const std::wstring mapText = L"自定义头文件…";
        const std::wstring clearText = L"清空";
        const int addW = FitButtonWidth(hFont, addText, 30, 100);
        const int autoW = FitButtonWidth(hFont, autoText, 30, 90);
        const int remW = FitButtonWidth(hFont, remText, 30, 64);
        const int mapW = FitButtonWidth(hFont, mapText, 30, 110);
        const int clearW = FitButtonWidth(hFont, clearText, 30, 64);
        int lx = 14;
        HWND hAdd = CreateWindowExW(0, L"BUTTON", addText.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                    lx, yLibBtn, addW, btnH, hwnd, reinterpret_cast<HMENU>(IDC_COMP_ADDLIB), nullptr, nullptr);
        lx += addW + 8;
        HWND hAuto = CreateWindowExW(0, L"BUTTON", autoText.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                     lx, yLibBtn, autoW, btnH, hwnd, reinterpret_cast<HMENU>(IDC_COMP_AUTO), nullptr, nullptr);
        lx += autoW + 8;
        HWND hRem = CreateWindowExW(0, L"BUTTON", remText.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                    lx, yLibBtn, remW, btnH, hwnd, reinterpret_cast<HMENU>(IDC_COMP_REMLIB), nullptr, nullptr);
        lx += remW + 8;
        HWND hMap = CreateWindowExW(0, L"BUTTON", mapText.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                    lx, yLibBtn, mapW, btnH, hwnd, reinterpret_cast<HMENU>(IDC_COMP_MAP), nullptr, nullptr);
        lx += mapW + 8;
        HWND hClr = CreateWindowExW(0, L"BUTTON", clearText.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                    lx, yLibBtn, clearW, btnH, hwnd, reinterpret_cast<HMENU>(IDC_COMP_CLEARLIBS), nullptr, nullptr);

        HWND hDef = CreateWindowExW(0, L"BUTTON", defText.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                    14, yBtn, defW, btnH, hwnd, reinterpret_cast<HMENU>(IDC_COMP_DEFAULT), nullptr, nullptr);
        HWND hOk = CreateWindowExW(0, L"BUTTON", okText.c_str(), WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                   dlgW - 14 - cancelW - 12 - okW, yBtn, okW, btnH, hwnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
        HWND hCancel = CreateWindowExW(0, L"BUTTON", cancelText.c_str(), WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                       dlgW - 14 - cancelW, yBtn, cancelW, btnH, hwnd, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);
        for (HWND h : {g_compCombo, g_compEdit, hHint, g_compSearch, g_compLibList, g_compSelList,
                       hLibLbl, hLbl1, hLbl2, hAdd, hAuto, hRem, hMap, hClr, hDef, hOk, hCancel})
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), TRUE);

        // Fill the language list and select the current file's language.
        g_compIds.clear();
        for (int i = 0; i < LanguageCount(); ++i)
        {
            const LanguageDef *L = LanguageByIndex(i);
            if (!L || !L->id || !L->display)
                continue;
            g_compIds.push_back(L->id);
            SendMessageW(g_compCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L->display));
        }
        g_compEdited.clear();
        g_compCurrentId.clear();

        int sel = 0;
        std::wstring curId;
        if (!g_state.filePath.empty())
        {
            const LanguageDef *cur = LanguageFromPath(g_state.filePath);
            if (cur && cur->id)
                curId = cur->id;
        }
        for (size_t i = 0; i < g_compIds.size(); ++i)
            if (g_compIds[i] == curId)
            {
                sel = static_cast<int>(i);
                break;
            }
        SendMessageW(g_compCombo, CB_SETCURSEL, sel, 0);
        CompDlgSelect(sel);
        FilterLibs();
        ReloadLibsForLang();
        SetFocus(g_compEdit);
        return 0;
    }
    case WM_COMMAND:
    {
        WORD id = LOWORD(wParam);
        WORD code = HIWORD(wParam);
        if (id == IDC_COMP_COMBO && code == CBN_SELCHANGE)
        {
            int idx = static_cast<int>(SendMessageW(g_compCombo, CB_GETCURSEL, 0, 0));
            CompDlgSelect(idx);
            ReloadLibsForLang();
            FilterLibs();
            return 0;
        }
        if (id == IDC_COMP_EDIT && code == EN_CHANGE)
        {
            if (!g_compCurrentId.empty())
                g_compEdited[g_compCurrentId] = EditText(g_compEdit);
            return 0;
        }
        if (id == IDC_COMP_DEFAULT)
        {
            g_compEdited[g_compCurrentId] = DefaultCommandFor(g_compCurrentId);
            SetWindowTextW(g_compEdit, g_compEdited[g_compCurrentId].c_str());
            return 0;
        }
        if (id == IDC_COMP_SEARCH && code == EN_CHANGE)
        {
            FilterLibs();
            return 0;
        }
        if (id == IDC_COMP_ADDLIB)
        {
            const int selIdx = static_cast<int>(SendMessageW(g_compLibList, LB_GETCURSEL, 0, 0));
            if (selIdx < 0 || selIdx >= static_cast<int>(g_libShown.size()))
            {
                MessageBoxW(hwnd, L"请先在上面搜索结果里选中一个库。", L"链接库", MB_OK | MB_ICONINFORMATION);
                return 0;
            }
            LinkLibAdd(g_compCurrentId, g_libShown[static_cast<size_t>(selIdx)].name);
            ReloadLibsForLang();
            return 0;
        }
        if (id == IDC_COMP_REMLIB)
        {
            const int selIdx = static_cast<int>(SendMessageW(g_compSelList, LB_GETCURSEL, 0, 0));
            if (selIdx < 0 || selIdx >= static_cast<int>(g_linkLibs.size()))
            {
                MessageBoxW(hwnd, L"请先在右侧「已链接的库」里选中要移除的库。", L"链接库",
                            MB_OK | MB_ICONINFORMATION);
                return 0;
            }
            LinkLibRemove(g_compCurrentId, g_linkLibs[static_cast<size_t>(selIdx)]);
            ReloadLibsForLang();
            return 0;
        }
        if (id == IDC_COMP_AUTO)
        {
            DoAutoCheckLibs();
            return 0;
        }
        if (id == IDC_COMP_MAP)
        {
            std::wstring header, lib;
            if (PromptLibMap(hwnd, header, lib))
            {
                LinkLibAddCustomHeader(header, lib);
                std::wstring mapMsg = L"已记住：包含该头文件时自动链接 " + lib;
                MessageBoxW(hwnd, mapMsg.c_str(), L"链接库", MB_OK | MB_ICONINFORMATION);
            }
            return 0;
        }
        if (id == IDC_COMP_CLEARLIBS)
        {
            for (const std::wstring &l : LinkLibsFor(g_compCurrentId))
                LinkLibRemove(g_compCurrentId, l);
            ReloadLibsForLang();
            return 0;
        }
        if (id == IDOK)
        {
            CompDlgCommitCurrent();
            for (const auto &kv : g_compEdited)
                SetCompilerCommand(kv.first, kv.second);
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDCANCEL)
        {
            DestroyWindow(hwnd);
            return 0;
        }
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_compDlg = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void BuildShowSettings()
{
    if (g_compDlg)
    {
        SetForegroundWindow(g_compDlg);
        return;
    }
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = CompilerDlgProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kCompDlgClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    HWND owner = g_hwndMain;
    EnableWindow(owner, FALSE);
    g_compDlg = CreateWindowExW(0, kCompDlgClass, L"编译器命令设置",
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, 640, 175, owner, nullptr, wc.hInstance, nullptr);
    if (!g_compDlg)
    {
        EnableWindow(owner, TRUE);
        return;
    }
    // Center over the owner.
    RECT rcDlg, rcOwner;
    GetWindowRect(g_compDlg, &rcDlg);
    GetWindowRect(owner, &rcOwner);
    int cx = rcOwner.left + (rcOwner.right - rcOwner.left - (rcDlg.right - rcDlg.left)) / 2;
    int cy = rcOwner.top + (rcOwner.bottom - rcOwner.top - (rcDlg.bottom - rcDlg.top)) / 2;
    SetWindowPos(g_compDlg, nullptr, cx, cy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_SHOWWINDOW);

    MSG msg;
    while (IsWindow(g_compDlg) && GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        if (!IsDialogMessageW(g_compDlg, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
}
