// 插件 API —— 方向二：文件操作（50 个）
// QNP_File*：读写、编码、路径、哈希、INI、剪贴板、对话框、目录轮询监控。
#include "file.h"
#include "core/storage.h"
#include "core/types.h"
#include "core/globals.h"

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cstring>
#include <string>
#include <vector>

namespace
{
std::wstring Join(const wchar_t *a, const wchar_t *b)
{
    std::wstring p = a ? a : L"";
    if (!p.empty() && b && *b)
        p += L"\\";
    p += b ? b : L"";
    return p;
}

bool ReadFileBytes(const std::wstring &path, std::vector<BYTE> *out)
{
    out->clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER sz = {};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 256ll * 1024 * 1024)
    {
        CloseHandle(h);
        return sz.QuadPart == 0;
    }
    out->resize(static_cast<size_t>(sz.QuadPart));
    DWORD got = 0;
    const BOOL ok = ReadFile(h, out->data(), static_cast<DWORD>(out->size()), &got, nullptr);
    CloseHandle(h);
    if (!ok)
    {
        out->clear();
        return false;
    }
    out->resize(got);
    return true;
}

bool WriteFileBytes(const std::wstring &path, const void *data, size_t len, bool append)
{
    HANDLE h = CreateFileW(path.c_str(), append ? FILE_APPEND_DATA : GENERIC_WRITE, 0, nullptr,
                           append ? OPEN_ALWAYS : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD put = 0;
    const BOOL ok = (len == 0) || WriteFile(h, data, static_cast<DWORD>(len), &put, nullptr);
    CloseHandle(h);
    return ok != FALSE && put == static_cast<DWORD>(len);
}

std::wstring ExeFolder()
{
    return StorageExeDir();
}

struct Watcher
{
    std::wstring path;
    FILETIME stamp = {};
};

std::vector<Watcher> g_watchers;

bool DirStamp(const std::wstring &path, FILETIME *out)
{
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad))
        return false;
    *out = fad.ftLastWriteTime;
    return true;
}

unsigned Crc32Table[256];
bool g_crcReady = false;

void CrcInit()
{
    if (g_crcReady)
        return;
    g_crcReady = true;
    for (unsigned i = 0; i < 256; ++i)
    {
        unsigned c = i;
        for (int k = 0; k < 8; ++k)
            c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        Crc32Table[i] = c;
    }
}

unsigned Crc32(const BYTE *p, size_t n)
{
    CrcInit();
    unsigned c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i)
        c = Crc32Table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

std::wstring ClipTextRead()
{
    std::wstring s;
    if (!OpenClipboard(nullptr))
        return s;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
    {
        const wchar_t *p = static_cast<const wchar_t *>(GlobalLock(h));
        if (p)
        {
            s = p;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return s;
}

bool ClipTextWrite(const std::wstring &s)
{
    if (!OpenClipboard(nullptr))
        return false;
    EmptyClipboard();
    const HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * sizeof(wchar_t));
    if (!h)
    {
        CloseClipboard();
        return false;
    }
    void *p = GlobalLock(h);
    memcpy(p, s.c_str(), (s.size() + 1) * sizeof(wchar_t));
    GlobalUnlock(h);
    SetClipboardData(CF_UNICODETEXT, h);
    CloseClipboard();
    return true;
}

std::vector<std::wstring> SplitLines(const wchar_t *s)
{
    std::vector<std::wstring> out;
    std::wstring cur;
    for (const wchar_t *p = s; p && *p; ++p)
    {
        if (*p == L'\r')
            continue;
        if (*p == L'\n')
        {
            if (!cur.empty())
                out.push_back(cur);
            cur.clear();
        }
        else
        {
            cur.push_back(*p);
        }
    }
    if (!cur.empty())
        out.push_back(cur);
    return out;
}

bool CopyIntoBuf(const std::wstring &s, wchar_t *buf, int cap, int *written)
{
    if (!buf || cap <= 0)
        return false;
    const int n = (cap - 1 < static_cast<int>(s.size())) ? cap - 1 : static_cast<int>(s.size());
    if (n > 0)
        memcpy(buf, s.c_str(), static_cast<size_t>(n) * sizeof(wchar_t));
    buf[n > 0 ? n : 0] = 0;
    *written = n;
    return true;
}
} // namespace

extern "C" __declspec(dllexport) int QNP_FileExists(const wchar_t *path)
{
    if (!path)
        return 0;
    const DWORD a = GetFileAttributesW(path);
    return (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY)) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileIsDir(const wchar_t *path)
{
    if (!path)
        return 0;
    const DWORD a = GetFileAttributesW(path);
    return (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) ? 1 : 0;
}

extern "C" __declspec(dllexport) __int64 QNP_FileSize(const wchar_t *path)
{
    if (!path)
        return -1;
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fad))
        return -1;
    return (static_cast<__int64>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
}

extern "C" __declspec(dllexport) __int64 QNP_FileModifiedTime(const wchar_t *path)
{
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (!path || !GetFileAttributesExW(path, GetFileExInfoStandard, &fad))
        return 0;
    return (static_cast<__int64>(fad.ftLastWriteTime.dwHighDateTime) << 32) | fad.ftLastWriteTime.dwLowDateTime;
}

extern "C" __declspec(dllexport) __int64 QNP_FileCreateTime(const wchar_t *path)
{
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (!path || !GetFileAttributesExW(path, GetFileExInfoStandard, &fad))
        return 0;
    return (static_cast<__int64>(fad.ftCreationTime.dwHighDateTime) << 32) | fad.ftCreationTime.dwLowDateTime;
}

extern "C" __declspec(dllexport) int QNP_FileReadAllText(const wchar_t *path, wchar_t *buf, int cap)
{
    if (!path || !buf || cap <= 0)
        return 0;
    std::vector<BYTE> data;
    if (!ReadFileBytes(path, &data))
    {
        buf[0] = 0;
        return 0;
    }
    const std::pair<Encoding, LineEnding> det = DetectEncoding(data);
    const std::wstring text = DecodeText(data, det.first);
    int n = 0;
    CopyIntoBuf(text, buf, cap, &n);
    return n;
}

extern "C" __declspec(dllexport) int QNP_FileReadAllBytes(const wchar_t *path, unsigned char *buf, int cap)
{
    if (!path || !buf || cap <= 0)
        return 0;
    std::vector<BYTE> data;
    if (!ReadFileBytes(path, &data))
        return 0;
    const int n = (cap < static_cast<int>(data.size())) ? cap : static_cast<int>(data.size());
    if (n > 0)
        memcpy(buf, data.data(), static_cast<size_t>(n));
    return n;
}

extern "C" __declspec(dllexport) int QNP_FileWriteAllText(const wchar_t *path, const wchar_t *text)
{
    if (!path)
        return 0;
    const std::wstring t = text ? text : L"";
    const std::vector<BYTE> d = EncodeText(t, Encoding::UTF8, LineEnding::CRLF);
    return WriteFileBytes(path, d.data(), d.size(), false) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileWriteAllBytes(const wchar_t *path, const unsigned char *data, int len)
{
    if (!path || len < 0)
        return 0;
    return WriteFileBytes(path, data, static_cast<size_t>(len), false) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileAppendText(const wchar_t *path, const wchar_t *text)
{
    if (!path)
        return 0;
    const std::wstring t = text ? text : L"";
    const std::vector<BYTE> d = EncodeText(t, Encoding::UTF8, LineEnding::CRLF);
    return WriteFileBytes(path, d.data(), d.size(), true) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileReadTextEnc(const wchar_t *path, int enc, wchar_t *buf, int cap)
{
    if (!path || !buf || cap <= 0)
        return 0;
    std::vector<BYTE> data;
    if (!ReadFileBytes(path, &data))
    {
        buf[0] = 0;
        return 0;
    }
    if (enc < 0 || enc > 4)
        enc = static_cast<int>(DetectEncoding(data).first);
    const std::wstring text = DecodeText(data, static_cast<Encoding>(enc));
    int n = 0;
    CopyIntoBuf(text, buf, cap, &n);
    return n;
}

extern "C" __declspec(dllexport) int QNP_FileWriteTextEnc(const wchar_t *path, const wchar_t *text, int enc, int le)
{
    if (!path)
        return 0;
    if (enc < 0 || enc > 4)
        enc = static_cast<int>(Encoding::UTF8);
    if (le < 0 || le > 2)
        le = static_cast<int>(LineEnding::CRLF);
    const std::vector<BYTE> d = EncodeText(text ? std::wstring(text) : std::wstring(),
                                           static_cast<Encoding>(enc), static_cast<LineEnding>(le));
    return WriteFileBytes(path, d.data(), d.size(), false) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileDetectEncoding(const wchar_t *path)
{
    std::vector<BYTE> data;
    if (!path || !ReadFileBytes(path, &data))
        return -1;
    return static_cast<int>(DetectEncoding(data).first);
}

extern "C" __declspec(dllexport) int QNP_FileCopy(const wchar_t *src, const wchar_t *dst, int overwrite)
{
    if (!src || !dst)
        return 0;
    return CopyFileW(src, dst, overwrite ? FALSE : TRUE) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileMove(const wchar_t *src, const wchar_t *dst)
{
    if (!src || !dst)
        return 0;
    return MoveFileExW(src, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileDelete(const wchar_t *path)
{
    if (!path)
        return 0;
    return DeleteFileW(path) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileMakeDir(const wchar_t *path)
{
    if (!path)
        return 0;
    return CreateDirectoryW(path, nullptr) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileRemoveDir(const wchar_t *path)
{
    if (!path)
        return 0;
    return RemoveDirectoryW(path) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileListDir(const wchar_t *path, int index,
                                                     wchar_t *nameBuf, int nameCap, int *isDir)
{
    if (!path || index < 0)
        return 0;
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((Join(path, L"*").c_str()), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    int seen = 0;
    bool found = false;
    do
    {
        if (fd.cFileName[0] == L'.' && (fd.cFileName[1] == 0 ||
            (fd.cFileName[1] == L'.' && fd.cFileName[2] == 0)))
            continue;
        if (seen++ != index)
            continue;
        int n = 0;
        CopyIntoBuf(fd.cFileName, nameBuf, nameCap, &n);
        if (isDir)
            *isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 1 : 0;
        found = true;
        break;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileExeDir(wchar_t *buf, int cap)
{
    int n = 0;
    return CopyIntoBuf(ExeFolder(), buf, cap, &n) ? n : 0;
}

extern "C" __declspec(dllexport) int QNP_FileDataDir(wchar_t *buf, int cap)
{
    int n = 0;
    return CopyIntoBuf(StorageDataRoot(), buf, cap, &n) ? n : 0;
}

extern "C" __declspec(dllexport) int QNP_FilePluginsDir(wchar_t *buf, int cap)
{
    int n = 0;
    return CopyIntoBuf(StorageExeDir() + L"\\plugins", buf, cap, &n) ? n : 0;
}

extern "C" __declspec(dllexport) int QNP_FileTempDir(wchar_t *buf, int cap)
{
    wchar_t tmp[MAX_PATH] = {};
    if (!GetTempPathW(MAX_PATH, tmp))
        return 0;
    int n = 0;
    return CopyIntoBuf(tmp, buf, cap, &n) ? n : 0;
}

extern "C" __declspec(dllexport) int QNP_FileHomeDir(wchar_t *buf, int cap)
{
    wchar_t tmp[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"USERPROFILE", tmp, MAX_PATH))
        return 0;
    int n = 0;
    return CopyIntoBuf(tmp, buf, cap, &n) ? n : 0;
}

namespace
{
std::wstring LeafName(const wchar_t *path)
{
    std::wstring s = path ? path : L"";
    const size_t p = s.find_last_of(L"\\/");
    return p == std::wstring::npos ? s : s.substr(p + 1);
}
} // namespace

extern "C" __declspec(dllexport) int QNP_FileName(const wchar_t *path, wchar_t *buf, int cap)
{
    int n = 0;
    return CopyIntoBuf(LeafName(path), buf, cap, &n) ? n : 0;
}

extern "C" __declspec(dllexport) int QNP_FileExt(const wchar_t *path, wchar_t *buf, int cap)
{
    const std::wstring leaf = LeafName(path);
    const size_t dot = leaf.find_last_of(L'.');
    int n = 0;
    return CopyIntoBuf(dot == std::wstring::npos ? std::wstring() : leaf.substr(dot + 1), buf, cap, &n) ? n : 0;
}

extern "C" __declspec(dllexport) int QNP_FileDirName(const wchar_t *path, wchar_t *buf, int cap)
{
    const std::wstring s = path ? path : L"";
    const size_t p = s.find_last_of(L"\\/");
    int n = 0;
    return CopyIntoBuf(p == std::wstring::npos ? std::wstring() : s.substr(0, p), buf, cap, &n) ? n : 0;
}

extern "C" __declspec(dllexport) int QNP_FileJoin(const wchar_t *a, const wchar_t *b, wchar_t *buf, int cap)
{
    int n = 0;
    return CopyIntoBuf(Join(a, b), buf, cap, &n) ? n : 0;
}

extern "C" __declspec(dllexport) int QNP_FileNormalize(const wchar_t *path, wchar_t *buf, int cap)
{
    if (!path || !buf || cap <= 0)
        return 0;
    wchar_t full[MAX_PATH * 2] = {};
    if (!GetFullPathNameW(path, MAX_PATH * 2, full, nullptr))
        return 0;
    int n = 0;
    CopyIntoBuf(full, buf, cap, &n);
    return n;
}

extern "C" __declspec(dllexport) int QNP_FileMakeBackup(const wchar_t *path, wchar_t *outBuf, int outCap)
{
    if (!path)
        return 0;
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    wchar_t stamp[32] = {};
    swprintf_s(stamp, L"%04u%02u%02u_%02u%02u%02u", st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute, st.wSecond);
    const std::wstring bk = std::wstring(path) + L"." + stamp + L".bak";
    if (!CopyFileW(path, bk.c_str(), FALSE))
        return 0;
    if (outBuf)
    {
        int n = 0;
        CopyIntoBuf(bk, outBuf, outCap, &n);
    }
    return 1;
}

extern "C" __declspec(dllexport) unsigned int QNP_FileHashCRC32(const wchar_t *path)
{
    std::vector<BYTE> data;
    if (!path || !ReadFileBytes(path, &data))
        return 0;
    return Crc32(data.empty() ? nullptr : data.data(), data.size());
}

extern "C" __declspec(dllexport) unsigned int QNP_FileHashBytesCRC32(const unsigned char *data, int len)
{
    if (!data || len <= 0)
        return 0;
    return Crc32(data, static_cast<size_t>(len));
}

extern "C" __declspec(dllexport) unsigned int QNP_FileHashTextFNV(const wchar_t *text)
{
    unsigned h = 2166136261u;
    for (const wchar_t *p = text; p && *p; ++p)
    {
        h ^= static_cast<unsigned>(*p & 0xFF);
        h *= 16777619u;
        h ^= static_cast<unsigned>((*p >> 8) & 0xFF);
        h *= 16777619u;
    }
    return h;
}

extern "C" __declspec(dllexport) int QNP_FileIniGet(const wchar_t *section, const wchar_t *key, wchar_t *buf, int cap)
{
    std::wstring v;
    if (!StorageGetString(section, key, &v))
        return 0;
    int n = 0;
    CopyIntoBuf(v, buf, cap, &n);
    return n;
}

extern "C" __declspec(dllexport) int QNP_FileIniSet(const wchar_t *section, const wchar_t *key, const wchar_t *value)
{
    if (!section || !key)
        return 0;
    StorageSetString(section, key, value ? value : L"");
    return 1;
}

extern "C" __declspec(dllexport) int QNP_FileIniGetInt(const wchar_t *section, const wchar_t *key, int def)
{
    DWORD v = 0;
    if (!StorageGetDword(section, key, &v))
        return def;
    return static_cast<int>(v);
}

extern "C" __declspec(dllexport) int QNP_FileIniSetInt(const wchar_t *section, const wchar_t *key, int value)
{
    if (!section || !key)
        return 0;
    StorageSetDword(section, key, static_cast<DWORD>(value));
    return 1;
}

extern "C" __declspec(dllexport) int QNP_FileReadChunk(const wchar_t *path, __int64 offset, unsigned char *buf, int cap)
{
    if (!path || !buf || cap <= 0)
        return 0;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    LARGE_INTEGER li = {};
    li.QuadPart = offset;
    if (!SetFilePointerEx(h, li, nullptr, FILE_BEGIN))
    {
        CloseHandle(h);
        return 0;
    }
    DWORD got = 0;
    const BOOL ok = ReadFile(h, buf, static_cast<DWORD>(cap), &got, nullptr);
    CloseHandle(h);
    return ok ? static_cast<int>(got) : 0;
}

extern "C" __declspec(dllexport) int QNP_FileWriteChunk(const wchar_t *path, __int64 offset, const unsigned char *data, int len)
{
    if (!path || len < 0)
        return 0;
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    LARGE_INTEGER li = {};
    li.QuadPart = offset;
    if (!SetFilePointerEx(h, li, nullptr, FILE_BEGIN))
    {
        CloseHandle(h);
        return 0;
    }
    DWORD put = 0;
    const BOOL ok = (len == 0) || WriteFile(h, data, static_cast<DWORD>(len), &put, nullptr);
    CloseHandle(h);
    return ok ? static_cast<int>(put) : 0;
}

extern "C" __declspec(dllexport) int QNP_ClipboardGetText(wchar_t *buf, int cap)
{
    int n = 0;
    CopyIntoBuf(ClipTextRead(), buf, cap, &n);
    return n;
}

extern "C" __declspec(dllexport) int QNP_ClipboardSetText(const wchar_t *text)
{
    return ClipTextWrite(text ? std::wstring(text) : std::wstring()) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_ClipboardGetFiles(wchar_t *buf, int cap)
{
    std::wstring all;
    if (OpenClipboard(nullptr))
    {
        if (HANDLE h = GetClipboardData(CF_HDROP))
        {
            const HDROP drop = static_cast<HDROP>(h);
            const UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < n; ++i)
            {
                wchar_t one[MAX_PATH] = {};
                if (DragQueryFileW(drop, i, one, MAX_PATH))
                {
                    if (!all.empty())
                        all += L"\n";
                    all += one;
                }
            }
        }
        CloseClipboard();
    }
    int n = 0;
    CopyIntoBuf(all, buf, cap, &n);
    return n;
}

extern "C" __declspec(dllexport) int QNP_ClipboardSetFiles(const wchar_t *paths)
{
    const std::vector<std::wstring> list = SplitLines(paths);
    if (list.empty())
        return 0;
    size_t bytes = sizeof(DROPFILES) + sizeof(wchar_t);
    for (const std::wstring &p : list)
        bytes += (p.size() + 1) * sizeof(wchar_t);
    const HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    if (!h)
        return 0;
    BYTE *base = static_cast<BYTE *>(GlobalLock(h));
    if (!base)
    {
        GlobalFree(h);
        return 0;
    }
    DROPFILES *df = reinterpret_cast<DROPFILES *>(base);
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    wchar_t *p = reinterpret_cast<wchar_t *>(base + sizeof(DROPFILES));
    for (const std::wstring &one : list)
    {
        memcpy(p, one.c_str(), one.size() * sizeof(wchar_t));
        p += one.size();
        *p++ = 0;
    }
    *p = 0;
    GlobalUnlock(h);
    if (!OpenClipboard(nullptr))
    {
        GlobalFree(h);
        return 0;
    }
    EmptyClipboard();
    SetClipboardData(CF_HDROP, h);
    CloseClipboard();
    return 1;
}

namespace
{
bool RunFileDialog(bool save, const wchar_t *title, const wchar_t *filter, const wchar_t *defName,
                   wchar_t *buf, int cap)
{
    wchar_t file[MAX_PATH] = {};
    if (defName)
        wcsncpy_s(file, defName, _TRUNCATE);
    OPENFILENAMEW ofn = {};
    ofn.hwndOwner = g_hwndMain;
    ofn.lpstrFilter = filter && *filter ? filter : L"所有文件\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = title ? title : (save ? L"保存文件" : L"打开文件");
    ofn.Flags = save ? (OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST)
                     : (OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST);
    const BOOL ok = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (!ok)
        return false;
    int n = 0;
    CopyIntoBuf(file, buf, cap, &n);
    return true;
}
} // namespace

extern "C" __declspec(dllexport) int QNP_FileOpenDialog(const wchar_t *title, const wchar_t *filter, wchar_t *buf, int cap)
{
    return RunFileDialog(false, title, filter, nullptr, buf, cap) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileSaveDialog(const wchar_t *title, const wchar_t *filter,
                                                        const wchar_t *defName, wchar_t *buf, int cap)
{
    return RunFileDialog(true, title, filter, defName, buf, cap) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileShellOpen(const wchar_t *path)
{
    if (!path)
        return 0;
    return static_cast<int>(reinterpret_cast<INT_PTR>(
               ShellExecuteW(g_hwndMain, L"open", path, nullptr, nullptr, SW_SHOWNORMAL))) > 32 ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileReveal(const wchar_t *path)
{
    if (!path)
        return 0;
    std::wstring args = L"/select,\"";
    args += path;
    args += L"\"";
    return static_cast<int>(reinterpret_cast<INT_PTR>(
               ShellExecuteW(g_hwndMain, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL))) > 32 ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileWatchStart(const wchar_t *dirPath)
{
    if (!dirPath || !*dirPath)
        return -1;
    Watcher w;
    w.path = dirPath;
    if (!DirStamp(w.path, &w.stamp))
        return -1;
    g_watchers.push_back(w);
    return static_cast<int>(g_watchers.size()) - 1;
}

extern "C" __declspec(dllexport) int QNP_FileWatchPoll(int id)
{
    if (id < 0 || id >= static_cast<int>(g_watchers.size()))
        return 0;
    Watcher &w = g_watchers[static_cast<size_t>(id)];
    FILETIME now = {};
    if (!DirStamp(w.path, &now))
        return 0;
    const bool changed = CompareFileTime(&now, &w.stamp) != 0;
    if (changed)
        w.stamp = now;
    return changed ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_FileWatchStop(int id)
{
    if (id < 0 || id >= static_cast<int>(g_watchers.size()))
        return 0;
    g_watchers.erase(g_watchers.begin() + static_cast<long long>(id));
    return 1;
}
