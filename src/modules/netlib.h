/*
  Minimal WinHTTP helpers for the library browser:
    - GET a URL into memory (UTF-8 bytes)
    - GET a URL into a file, reporting progress
    - measure the latency of a URL (time until the first response byte)
*/

#pragma once

#include <windows.h>
#include <string>

typedef void (*NetProgressFn)(void *ctx, unsigned long long got, unsigned long long total);

// Returns false on failure and fills err with a short Chinese description.
bool NetGetString(const std::wstring &url, std::string &out, std::wstring &err, DWORD timeoutMs = 20000);

bool NetDownloadFile(const std::wstring &url, const std::wstring &path, std::wstring &err,
                     NetProgressFn progress = nullptr, void *ctx = nullptr, DWORD timeoutMs = 0);

// Milliseconds until the response headers arrive; -1 when the URL is unreachable.
long NetLatency(const std::wstring &url, DWORD timeoutMs = 6000);

// 拉一小段测速：返回字节/秒，失败返回 0。status 带回 HTTP 状态码（200/206 才算通）。
// 用来替代「系统 curl -r 0-524287 -w %{speed_download}」那一套：Windows 7/8 和
// 精简版系统根本没有 curl.exe，下载工具链不应该依赖它。
double NetProbeSpeed(const std::wstring &url, int &status, DWORD probeBytes = 512u * 1024u,
                     DWORD timeoutMs = 7000);

// 跟随重定向后的总字节数，读不到返回 0。
unsigned long long NetContentLength(const std::wstring &url, DWORD timeoutMs = 20000);

// 0 when the file exists and is readable, otherwise the Win32 error code.
DWORD NetReadLocalFile(const std::wstring &path, std::string &out);
