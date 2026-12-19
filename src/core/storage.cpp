#include "core/storage.h"
#include <windows.h>
#include <cwchar>

/*
   Settings live next to the program, inside a writable "data" folder:

     <exe folder>\data\settings.ini      all user settings (UTF-16 INI)
     <exe folder>\data\...               downloaded compilers / libraries / symbol cache

   The installer puts the program in %LOCALAPPDATA%\qingxinotepad (writable for the
   current user) and keeps "data" across updates (keepDirs) and uninstalls (keepData),
   so settings survive both. The portable build behaves the same way.

   Old installs kept everything in HKCU\Software\LegacyNotepad; the first run after
   this change imports those values into settings.ini once.
*/

static std::wstring g_exeDir;
static std::wstring g_dataRoot;
static int g_portable = -1;
static int g_migrated = -1;

std::wstring StorageExeDir()
{
    if (!g_exeDir.empty())
        return g_exeDir;
    wchar_t path[MAX_PATH * 2] = {};
    DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(sizeof(path) / sizeof(path[0])));
    if (n == 0 || n >= sizeof(path) / sizeof(path[0]))
    {
        g_exeDir = L".";
        return g_exeDir;
    }
    std::wstring full(path, static_cast<size_t>(n));
    const size_t slash = full.find_last_of(L"\\/");
    g_exeDir = (slash == std::wstring::npos) ? std::wstring(L".") : full.substr(0, slash);
    return g_exeDir;
}

static bool FileExistsAt(const std::wstring &path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool StorageIsPortable()
{
    if (g_portable >= 0)
        return g_portable != 0;
    const std::wstring dir = StorageExeDir();
    g_portable = (FileExistsAt(dir + L"\\qingxinotepad.portable") || FileExistsAt(dir + L"\\portable.txt")) ? 1 : 0;
    return g_portable != 0;
}

std::wstring StorageDataRoot()
{
    if (!g_dataRoot.empty())
        return g_dataRoot;

    // <exe>\data is the normal home. If the program sits in a read-only place
    // (e.g. an old install inside Program Files), fall back to %LOCALAPPDATA%
    // so settings still persist.
    std::wstring dir = StorageExeDir() + L"\\data";
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring probe = dir + L"\\.write_test";
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY, nullptr);
    bool writable = (h != INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE)
    {
        CloseHandle(h);
        DeleteFileW(probe.c_str());
    }
    if (!writable)
    {
        wchar_t buf[MAX_PATH] = {};
        if (GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH) > 0)
        {
            dir = std::wstring(buf) + L"\\LegacyNotepad";
            CreateDirectoryW(dir.c_str(), nullptr);
        }
    }
    g_dataRoot = dir;
    return g_dataRoot;
}

std::wstring StorageIniPath()
{
    return StorageDataRoot() + L"\\settings.ini";
}

// INI values live on a single line, so newlines and backslashes are escaped:
//   "\" -> "\\",  newline -> "\n" (decoded back as CRLF).
static std::wstring EncodeValue(const std::wstring &v)
{
    std::wstring out;
    out.reserve(v.size() + 8);
    for (wchar_t c : v)
    {
        if (c == L'\\')
            out += L"\\\\";
        else if (c == L'\r')
            continue;
        else if (c == L'\n')
            out += L"\\n";
        else
            out += c;
    }
    return out;
}

static std::wstring DecodeValue(const std::wstring &v)
{
    std::wstring out;
    out.reserve(v.size());
    for (size_t i = 0; i < v.size(); ++i)
    {
        if (v[i] == L'\\' && i + 1 < v.size())
        {
            if (v[i + 1] == L'n')
            {
                out += L"\r\n";
                ++i;
                continue;
            }
            if (v[i + 1] == L'\\')
            {
                out += L'\\';
                ++i;
                continue;
            }
        }
        out += v[i];
    }
    return out;
}

// Only one key is ever used by the program ("Software\LegacyNotepad"); the part after
// the last backslash becomes the INI section name.
static std::wstring SectionOf(const wchar_t *key)
{
    std::wstring k = (key && *key) ? key : L"Software\\LegacyNotepad";
    const size_t p = k.find_last_of(L'\\');
    if (p != std::wstring::npos && p + 1 < k.size())
        return k.substr(p + 1);
    return k;
}

// Create settings.ini as UTF-16LE (with BOM) so the profile APIs store real Unicode,
// and import the old registry values exactly once.
static void EnsureSettingsFile()
{
    if (g_migrated >= 0)
        return;
    g_migrated = 1;
    const std::wstring ini = StorageIniPath();
    if (FileExistsAt(ini))
        return;

    HANDLE h = CreateFileW(ini.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE)
    {
        const unsigned char bom[2] = {0xFF, 0xFE};
        DWORD written = 0;
        WriteFile(h, bom, 2, &written, nullptr);
        CloseHandle(h);
    }

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\LegacyNotepad", 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return;
    const std::wstring sec = L"LegacyNotepad";
    for (DWORD idx = 0;; ++idx)
    {
        wchar_t name[512] = {};
        DWORD nameLen = 512;
        DWORD type = 0;
        BYTE data[8192] = {};
        DWORD dataLen = sizeof(data);
        const LONG r = RegEnumValueW(hKey, idx, name, &nameLen, nullptr, &type, data, &dataLen);
        if (r == ERROR_NO_MORE_ITEMS)
            break;
        if (r != ERROR_SUCCESS)
            continue;
        if (type == REG_DWORD && dataLen == sizeof(DWORD))
        {
            DWORD v = 0;
            memcpy(&v, data, sizeof(v));
            wchar_t buf[32] = {};
            _ultow_s(static_cast<unsigned long>(v), buf, 32, 10);
            WritePrivateProfileStringW(sec.c_str(), name, buf, ini.c_str());
        }
        else if ((type == REG_SZ || type == REG_EXPAND_SZ) && dataLen >= sizeof(wchar_t))
        {
            std::wstring s(reinterpret_cast<const wchar_t *>(data));
            WritePrivateProfileStringW(sec.c_str(), name, EncodeValue(s).c_str(), ini.c_str());
        }
    }
    RegCloseKey(hKey);
}

bool StorageGetDword(const wchar_t *key, const wchar_t *name, DWORD *out)
{
    if (!name || !out)
        return false;
    EnsureSettingsFile();
    std::wstring sec = SectionOf(key);
    wchar_t buf[64] = {};
    GetPrivateProfileStringW(sec.c_str(), name, L"", buf, 64, StorageIniPath().c_str());
    if (!buf[0])
        return false;
    wchar_t *end = nullptr;
    const unsigned long v = wcstoul(buf, &end, 10);
    if (!end || *end != L'\0')
        return false;
    *out = static_cast<DWORD>(v);
    return true;
}

bool StorageGetString(const wchar_t *key, const wchar_t *name, std::wstring *out)
{
    if (!name || !out)
        return false;
    EnsureSettingsFile();
    std::wstring sec = SectionOf(key);
    // 8K 宽字符放堆上：原来 16KB 的栈帧在深调用链里容易碰栈上限
    std::wstring buf(8192, L'\0');
    const DWORD got = GetPrivateProfileStringW(sec.c_str(), name, L"", &buf[0], 8192, StorageIniPath().c_str());
    if (got == 0)
        return false;
    out->assign(DecodeValue(std::wstring(buf.c_str(), static_cast<size_t>(got))));
    return true;
}

void StorageSetDword(const wchar_t *key, const wchar_t *name, DWORD value)
{
    if (!name)
        return;
    EnsureSettingsFile();
    std::wstring sec = SectionOf(key);
    wchar_t buf[32] = {};
    _ultow_s(static_cast<unsigned long>(value), buf, 32, 10);
    WritePrivateProfileStringW(sec.c_str(), name, buf, StorageIniPath().c_str());
}

void StorageSetString(const wchar_t *key, const wchar_t *name, const std::wstring &value)
{
    if (!name)
        return;
    EnsureSettingsFile();
    std::wstring sec = SectionOf(key);
    WritePrivateProfileStringW(sec.c_str(), name, EncodeValue(value).c_str(), StorageIniPath().c_str());
}
