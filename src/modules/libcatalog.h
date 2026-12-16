/*
  Library catalogue + download resolution.

  C++  : vcpkg port list (names + baseline versions) from the selected mirror;
         a port's upstream archive is resolved from its portfile.cmake.
  Python: full PyPI simple index from the selected mirror; per-package metadata
         and file URL come from the mirror's JSON API (official PyPI as fallback).
*/

#pragma once

#include <string>
#include <vector>

enum class LibLang;

struct LibEntry
{
    std::wstring name;
    std::wstring version;
    std::wstring summary;
};

// Loads (and caches for 24h) the whole list of that language.
bool LibLoadList(LibLang lang, const std::wstring &base, std::vector<LibEntry> &out,
                 std::wstring &err, bool forceRefresh = false);

// Fills version/summary of a Python package (no-op for C++).
bool LibFetchInfo(LibLang lang, const std::wstring &base, LibEntry &entry, std::wstring &err);

// Resolves the archive to download for that entry.
bool LibResolveDownload(LibLang lang, const std::wstring &base, const LibEntry &entry,
                        std::wstring &url, std::wstring &fileName, std::wstring &err);

// Creates and returns the download folder for that language.
std::wstring LibDownloadDir(LibLang lang);

// Folder holding the fetched lists.
std::wstring LibCacheDir();

// 解压下载下来的库压缩包（zip / tar.gz / tar.xz / tgz …），解到 destDir。
// 只处理系统 tar.exe 认识且库包常用的格式；遇到 .7z 之类返回 false 并给原因。
bool LibExtractArchive(const std::wstring &archive, const std::wstring &destDir,
                       std::wstring &err);

// 把库名/版本整理成能当目录名的样子（去掉 \ / : * ? " < > | 和首尾点/空格）。
std::wstring LibSafeName(const std::wstring &s);

// 成品目录：<程序目录>\bin\bin_lib（程序目录写不动时退到数据目录同名结构）。
std::wstring LibArtifactDir();

// C++ 库自动构建：CMake 工程就配置 + 编译 + 安装到 bin\bin_lib\<库名-版本>\，
// 纯头文件库直接拷到 include\。outDir 回传成品目录，err 回传失败原因。
bool LibBuildArtifacts(const std::wstring &srcDir, const std::wstring &name,
                       const std::wstring &version, std::wstring &outDir, std::wstring &err);

// 把 bin\bin_lib 里已经构建好的库接进工程：
//   CMake 工程  → 生成 qingxi_libs.cmake（include 目录 + 库文件）并在 CMakeLists.txt 里 include；
//   MSBuild 工程 → 生成 Directory.Build.props（附加包含目录 / 库目录 / 依赖）。
// 返回是否找到了可配置的工程，msg 回传具体做了什么。
bool LibAutoConfigureProject(const std::wstring &projectRoot, std::wstring &msg);

// 上次拉取记录：名字、版本、时间（MM-DD HH:MM）、结果说明（成品目录或失败原因）。
struct LibPullRecord
{
    std::wstring name;
    std::wstring version;
    std::wstring when;
    std::wstring note;
};

// 按语言读写 libs\<lang>\pulls.txt，最新的在前，最多留 40 条。
std::vector<LibPullRecord> LibLoadPulls(LibLang lang);
void LibAppendPull(LibLang lang, const LibPullRecord &rec);
