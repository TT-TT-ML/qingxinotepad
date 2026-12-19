/*
  Compiler toolchain manager.

  Toolchains are laid out on disk as:

      <cp root>/<language id>/<vendor>/<version>/...

  <cp root> defaults to "cp" next to the executable and can be overridden
  (stored in the registry / ini), so a portable copy can keep its compilers
  on another drive.

  Everything here is UI-free: download, unpack, scan, delete and the command
  templates. The dialog lives in toolchainui.cpp and the per-language command
  storage in compiler.cpp.
*/

#pragma once

#include <windows.h>
#include <string>
#include <vector>

struct ToolchainEntry
{
    std::wstring lang;    // language id, e.g. L"cpp"
    std::wstring vendor;  // vendor folder, e.g. L"MinGW-w64"
    std::wstring version; // version folder, e.g. L"14.2.0"
    std::wstring root;    // absolute path of the version folder
    std::wstring exe;     // detected compiler executable (absolute, may be empty)
};

// 可拉取的「语言 + 发行方」组合。
struct ToolVendor
{
    std::wstring lang;
    std::wstring vendor;
};

// <exe>\cp unless overridden.
std::wstring ToolchainRoot();
void ToolchainSetRoot(const std::wstring &dir); // empty = back to default
std::wstring ToolchainDefaultRoot();

// Every (language, vendor) pair this build knows how to download.
std::vector<ToolVendor> ToolchainVendorList();

// Everything already installed under the root (one level of <lang>/<vendor>/<version>).
std::vector<ToolchainEntry> ToolchainScan();

// 「自定义…」手动指定的编译器：记进列表（不复制目录），下次打开仍然显示。
void ToolchainAddCustom(const std::wstring &lang, const std::wstring &dir, const std::wstring &exe);
bool ToolchainRemoveCustom(const std::wstring &root); // 只移除列表记录，不删目录
bool ToolchainIsCustomRoot(const std::wstring &root);

// Finds the compiler executable of a language inside a toolchain folder.
std::wstring ToolchainFindExe(const std::wstring &lang, const std::wstring &root);

// Downloads the newest release of (lang, vendor) and unpacks it into
// <root>/<lang>/<vendor>/<version>. progress may be null.
typedef void (*ToolchainProgressFn)(void *ctx, int percent, const std::wstring &stage);

// 本机的 Visual Studio（MSVC）工具集：只检测，不下载。
bool ToolchainDetectMsvc(std::wstring &exe, std::wstring &version);

// 只查最新版本和下载地址，不落盘（对话框用来预显版本号）。
bool ToolchainProbe(const std::wstring &lang, const std::wstring &vendor, std::wstring &version,
                    std::wstring &url, std::wstring &err);

// 目标目录是否可写（写入测试文件）。不可写时调用方应提权后再拉取。
bool ToolchainDirWritable(const std::wstring &dir, std::wstring &err);

bool ToolchainFetch(const std::wstring &lang, const std::wstring &vendor, ToolchainEntry &out,
                    std::wstring &err, ToolchainProgressFn progress = nullptr, void *ctx = nullptr);

// Recursively removes a toolchain folder.
bool ToolchainDelete(const std::wstring &root, std::wstring &err);

// Compile command for a language using a specific executable. Returns an empty
// string when the language has no known template.
std::wstring ToolchainCommandFor(const std::wstring &lang, const std::wstring &exe);

// Human readable language name for a language id (falls back to the id itself).
std::wstring ToolchainLanguageName(const std::wstring &lang);