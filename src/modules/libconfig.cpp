#include "libcatalog.h"

#include <windows.h>
#include <algorithm>
#include <string>
#include <vector>

namespace
{
bool DirExists2(const std::wstring &p)
{
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

std::wstring Join2(const std::wstring &a, const std::wstring &b)
{
    if (a.empty())
        return b;
    if (b.empty())
        return a;
    if (a.back() == L'\\' || a.back() == L'/')
        return a + b;
    return a + L"\\" + b;
}

void ListNames(const std::wstring &dir, bool wantDirs, std::vector<std::wstring> &out)
{
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((Join2(dir, L"*")).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (fd.cFileName[0] == L'.')
            continue;
        const bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (isDir == wantDirs)
            out.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

std::wstring SlashPath(std::wstring p)
{
    std::replace(p.begin(), p.end(), L'\\', L'/');
    return p;
}

std::string ToUtf8(const std::wstring &s)
{
    if (s.empty())
        return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0,
                                  nullptr, nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len, nullptr,
                        nullptr);
    return out;
}

std::wstring FromUtf8(const std::string &s)
{
    if (s.empty())
        return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

bool WriteUtf8(const std::wstring &path, const std::wstring &text)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    const std::string bytes = ToUtf8(text);
    DWORD wrote = 0;
    bool ok = WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &wrote, nullptr) &&
              wrote == bytes.size();
    CloseHandle(h);
    return ok;
}

bool ReadUtf8(const std::wstring &path, std::wstring &text)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size = {};
    GetFileSizeEx(h, &size);
    std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    bool ok = bytes.empty() || (ReadFile(h, &bytes[0], static_cast<DWORD>(bytes.size()), &read,
                                         nullptr) && read == bytes.size());
    CloseHandle(h);
    if (!ok)
        return false;
    // 去掉 UTF-8 BOM
    if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF)
        bytes.erase(0, 3);
    text = FromUtf8(bytes);
    return true;
}

bool FileExists2(const std::wstring &p)
{
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool HasExtension(const std::wstring &name, const wchar_t *ext)
{
    const size_t n = wcslen(ext);
    if (name.size() <= n)
        return false;
    std::wstring tail = name.substr(name.size() - n);
    for (wchar_t &c : tail)
        c = static_cast<wchar_t>(towlower(c));
    return tail == ext;
}

struct Entry
{
    std::wstring include;
    std::wstring lib;
    std::vector<std::wstring> libFiles;
};

void Collect(const std::wstring &artifactRoot, std::vector<Entry> &out)
{
    std::vector<std::wstring> dirs;
    ListNames(artifactRoot, true, dirs);
    for (const std::wstring &d : dirs)
    {
        Entry e;
        const std::wstring base = Join2(artifactRoot, d);
        const std::wstring inc = Join2(base, L"include");
        const std::wstring lib = Join2(base, L"lib");
        if (DirExists2(inc))
            e.include = inc;
        if (DirExists2(lib))
        {
            e.lib = lib;
            std::vector<std::wstring> files;
            ListNames(lib, false, files);
            for (const std::wstring &f : files)
            {
                if (HasExtension(f, L".lib") || HasExtension(f, L".a"))
                    e.libFiles.push_back(Join2(lib, f));
            }
        }
        if (!e.include.empty() || !e.libFiles.empty())
            out.push_back(e);
    }
}
} // namespace

bool LibAutoConfigureProject(const std::wstring &projectRoot, std::wstring &msg)
{
    msg.clear();
    if (projectRoot.empty() || !DirExists2(projectRoot))
    {
        msg = L"没有打开工程，跳过自动配置";
        return false;
    }
    const std::wstring artifactRoot = LibArtifactDir();
    std::vector<Entry> entries;
    Collect(artifactRoot, entries);
    if (entries.empty())
    {
        msg = L"bin\\bin_lib 里还没有构建好的库，跳过自动配置";
        return false;
    }

    // CMake 工程：生成 qingxi_libs.cmake，并在 CMakeLists.txt 里 include 一次。
    const std::wstring cmakeLists = Join2(projectRoot, L"CMakeLists.txt");
    if (FileExists2(cmakeLists))
    {
        std::wstring cmake = L"# 由晴溪notepad 库管理器自动生成，重新下载/构建库后会被覆盖。\r\n";
        cmake += L"# 想手工调整就把 CMakeLists.txt 里的 include(...) 去掉，本文件不再生效。\r\n";
        cmake += L"set(QX_LIB_ROOT \"" + SlashPath(artifactRoot) + L"\")\r\n";
        cmake += L"file(GLOB QX_LIB_ENTRIES \"${QX_LIB_ROOT}/*\")\r\n";
        cmake += L"foreach(qx_dir ${QX_LIB_ENTRIES})\r\n";
        cmake += L"  if(IS_DIRECTORY \"${qx_dir}/include\")\r\n";
        cmake += L"    include_directories(\"${qx_dir}/include\")\r\n";
        cmake += L"  endif()\r\n";
        cmake += L"  if(IS_DIRECTORY \"${qx_dir}/lib\")\r\n";
        cmake += L"    link_directories(\"${qx_dir}/lib\")\r\n";
        cmake += L"    file(GLOB qx_libs \"${qx_dir}/lib/*.lib\" \"${qx_dir}/lib/*.a\")\r\n";
        cmake += L"    foreach(qx_lib ${qx_libs})\r\n";
        cmake += L"      link_libraries(\"${qx_lib}\")\r\n";
        cmake += L"    endforeach()\r\n";
        cmake += L"  endif()\r\n";
        cmake += L"endforeach()\r\n";
        const std::wstring cmakeFile = Join2(projectRoot, L"qingxi_libs.cmake");
        if (!WriteUtf8(cmakeFile, cmake))
        {
            msg = L"写 qingxi_libs.cmake 失败（工程目录不可写？）";
            return false;
        }

        std::wstring text;
        if (!ReadUtf8(cmakeLists, text))
        {
            msg = L"qingxi_libs.cmake 已生成，但读不了 CMakeLists.txt";
            return true;
        }
        if (text.find(L"qingxi_libs.cmake") == std::wstring::npos)
        {
            const std::wstring inc =
                L"\r\n# 晴溪notepad：自动接入 bin\\bin_lib 里构建好的开发库\r\n"
                L"include(\"${CMAKE_CURRENT_LIST_DIR}/qingxi_libs.cmake\")\r\n";
            size_t pos = std::wstring::npos;
            const size_t proj = text.find(L"project(");
            if (proj != std::wstring::npos)
            {
                const size_t close = text.find(L')', proj);
                if (close != std::wstring::npos)
                {
                    const size_t nl = text.find(L'\n', close);
                    pos = (nl == std::wstring::npos) ? text.size() : nl + 1;
                }
            }
            if (pos == std::wstring::npos)
                pos = 0;
            text.insert(pos, inc);
            if (!WriteUtf8(cmakeLists, text))
            {
                msg = L"qingxi_libs.cmake 已生成，但写 CMakeLists.txt 失败";
                return true;
            }
        }
        msg = L"已自动配置 CMake 工程：生成 qingxi_libs.cmake（" +
              std::to_wstring(entries.size()) + L" 个库），并写进 CMakeLists.txt";
        return true;
    }

    // MSBuild 工程：项目根放 Directory.Build.props，vcxproj 会沿目录树自动导入。
    std::vector<std::wstring> names;
    ListNames(projectRoot, false, names);
    bool msbuild = false;
    for (const std::wstring &n : names)
    {
        if (HasExtension(n, L".sln") || HasExtension(n, L".slnx") || HasExtension(n, L".vcxproj"))
        {
            msbuild = true;
            break;
        }
    }
    if (!msbuild)
    {
        msg = L"工程里没找到 CMakeLists.txt / .sln / .slnx / .vcxproj，无法自动配置";
        return false;
    }

    std::wstring incs, libdirs, deps;
    for (const Entry &e : entries)
    {
        if (!e.include.empty())
            incs += (incs.empty() ? L"" : L";") + e.include;
        if (!e.lib.empty())
            libdirs += (libdirs.empty() ? L"" : L";") + e.lib;
        for (const std::wstring &f : e.libFiles)
            deps += (deps.empty() ? L"" : L";") + f;
    }

    std::wstring xml = L"<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n";
    xml += L"<!-- 由晴溪notepad 库管理器自动生成，重新下载/构建库后会被覆盖 -->\r\n<Project>\r\n";
    xml += L"  <ItemDefinitionGroup>\r\n";
    xml += L"    <ClCompile>\r\n      <AdditionalIncludeDirectories>%(AdditionalIncludeDirectories)";
    if (!incs.empty())
        xml += L";" + incs;
    xml += L"</AdditionalIncludeDirectories>\r\n    </ClCompile>\r\n";
    xml += L"    <Link>\r\n      <AdditionalLibraryDirectories>%(AdditionalLibraryDirectories)";
    if (!libdirs.empty())
        xml += L";" + libdirs;
    xml += L"</AdditionalLibraryDirectories>\r\n      <AdditionalDependencies>%(AdditionalDependencies)";
    if (!deps.empty())
        xml += L";" + deps;
    xml += L"</AdditionalDependencies>\r\n    </Link>\r\n";
    xml += L"  </ItemDefinitionGroup>\r\n</Project>\r\n";

    if (!WriteUtf8(Join2(projectRoot, L"Directory.Build.props"), xml))
    {
        msg = L"写 Directory.Build.props 失败（工程目录不可写？）";
        return false;
    }
    msg = L"已自动配置 MSBuild 工程：生成 Directory.Build.props（" +
          std::to_wstring(entries.size()) + L" 个库）";
    return true;
}
