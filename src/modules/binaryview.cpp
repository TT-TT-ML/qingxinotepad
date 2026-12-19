#include "binaryview.h"

#include "../core/storage.h"
#include "../resource.h"
#include "textfit.h"

#include <windows.h>

#include <string>
#include <vector>
#include <algorithm>
#include <cwctype>

namespace
{
const wchar_t *kStoreKey = L"Software\\LegacyNotepad";
const wchar_t *kThreePaneValue = L"BinaryThreePane";

// 三栏视图最多渲染这么多字节，超出部分只保留原始数据（禁止编辑，避免截断后误存）
const size_t kDisplayLimit = 256 * 1024;

bool g_threePane = false;
bool g_threePaneLoaded = false;

/* ---------- 小工具 ---------- */

std::string ToUtf8(const std::wstring &s)
{
    if (s.empty())
        return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len, nullptr, nullptr);
    return out;
}

std::wstring FromUtf8(const std::vector<BYTE> &data, size_t off, size_t n)
{
    if (n == 0)
        return std::wstring();
    std::string s(reinterpret_cast<const char *>(data.data() + off), n);
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out;
    if (len > 0)
    {
        out.resize(static_cast<size_t>(len));
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    }
    else
    {
        // 不是合法 UTF-8 就按 ANSI 解，至少能看见内容
        len = MultiByteToWideChar(CP_ACP, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        if (len > 0)
        {
            out.resize(static_cast<size_t>(len));
            MultiByteToWideChar(CP_ACP, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
        }
    }
    return out;
}

bool WriteBytes(const std::wstring &path, const std::vector<BYTE> &data)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD wrote = 0;
    bool ok = data.empty() || (WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &wrote, nullptr) &&
                               wrote == data.size());
    CloseHandle(h);
    return ok;
}

bool WriteText(const std::wstring &path, const std::wstring &text)
{
    std::vector<BYTE> bytes = [&]()
    {
        std::string u = ToUtf8(text);
        return std::vector<BYTE>(u.begin(), u.end());
    }();
    return WriteBytes(path, bytes);
}

/* ---------- 文本生成 ---------- */

std::wstring BuildHex(const std::vector<BYTE> &data, size_t limit, bool *truncated)
{
    std::wstring out;
    const size_t n = data.size() < limit ? data.size() : limit;
    if (truncated)
        *truncated = data.size() > limit;
    out.reserve(n * 3 + n / 32 * 2 + 64);
    wchar_t buf[8];
    for (size_t i = 0; i < n; ++i)
    {
        _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%02X", data[i]);
        out += buf;
        out += (i + 1 == n) ? L"" : L" ";
        if ((i + 1) % 32 == 0 && i + 1 != n)
            out += L"\r\n";
    }
    if (data.size() > limit)
        out += L"\r\n\r\n……（超过 256 KB，编辑已停用，保存时按原始字节处理）";
    return out;
}

std::wstring BuildBits(const std::vector<BYTE> &data, size_t limit, bool *truncated)
{
    std::wstring out;
    const size_t n = data.size() < limit ? data.size() : limit;
    if (truncated)
        *truncated = data.size() > limit;
    out.reserve(n * 9 + 64);
    for (size_t i = 0; i < n; ++i)
    {
        for (int b = 7; b >= 0; --b)
            out += ((data[i] >> b) & 1) ? L'1' : L'0';
        out += (i + 1 == n) ? L"" : L" ";
        if ((i + 1) % 8 == 0 && i + 1 != n)
            out += L"\r\n";
    }
    if (data.size() > limit)
        out += L"\r\n\r\n……（超过 256 KB，编辑已停用，保存时按原始字节处理）";
    return out;
}

std::wstring BuildAscii(const std::vector<BYTE> &data, size_t limit)
{
    std::wstring out;
    const size_t n = data.size() < limit ? data.size() : limit;
    out.reserve(n + n / 64 + 8);
    for (size_t i = 0; i < n; ++i)
    {
        const BYTE b = data[i];
        out += (b >= 0x20 && b < 0x7F) ? static_cast<wchar_t>(b) : L'.';
        if ((i + 1) % 64 == 0 && i + 1 != n)
            out += L"\r\n";
    }
    return out;
}

std::wstring BuildUnicode(const std::vector<BYTE> &data, size_t limit)
{
    std::wstring out;
    const size_t n = data.size() < limit ? data.size() : limit;
    for (size_t i = 0; i + 1 < n; i += 2)
    {
        const wchar_t c = static_cast<wchar_t>(data[i] | (data[i + 1] << 8));
        if (c >= 32 && c != 0x7F && c != 0xFFFD)
            out += c;
        else
            out += L'.';
    }
    return out;
}

/* ---------- 解析 ---------- */

bool ParseHex(const std::wstring &text, std::vector<BYTE> &out)
{
    out.clear();
    int hi = -1;
    for (wchar_t c : text)
    {
        int v = -1;
        if (c >= L'0' && c <= L'9')
            v = c - L'0';
        else if (c >= L'a' && c <= L'f')
            v = c - L'a' + 10;
        else if (c >= L'A' && c <= L'F')
            v = c - L'A' + 10;
        if (v < 0)
            continue; // 空白、换行、提示文字都跳过
        if (hi < 0)
            hi = v;
        else
        {
            out.push_back(static_cast<BYTE>((hi << 4) | v));
            hi = -1;
        }
    }
    return true;
}

bool ParseBits(const std::wstring &text, std::vector<BYTE> &out)
{
    out.clear();
    int bit = 0;
    BYTE cur = 0;
    for (wchar_t c : text)
    {
        if (c != L'0' && c != L'1')
            continue;
        cur = static_cast<BYTE>((cur << 1) | (c == L'1' ? 1 : 0));
        if (++bit == 8)
        {
            out.push_back(cur);
            bit = 0;
            cur = 0;
        }
    }
    return true;
}

std::wstring ReadPaneText(HWND pane)
{
    const int len = GetWindowTextLengthW(pane);
    if (len <= 0)
        return std::wstring();
    std::wstring t(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(pane, &t[0], len + 1);
    t.resize(static_cast<size_t>(len));
    return t;
}

// ASCII 栏：每个可见字符回到一个字节；换行只是排版，忽略
void EncodeAscii(const std::wstring &text, std::vector<BYTE> &out)
{
    out.clear();
    for (wchar_t c : text)
    {
        if (c == L'\r' || c == L'\n')
            continue;
        out.push_back(static_cast<BYTE>(c <= 0xFF ? c : L'?'));
    }
}

// Unicode 栏：按 UTF-16LE 编码回字节
void EncodeUnicode(const std::wstring &text, std::vector<BYTE> &out)
{
    out.clear();
    for (wchar_t c : text)
    {
        out.push_back(static_cast<BYTE>(c & 0xFF));
        out.push_back(static_cast<BYTE>((c >> 8) & 0xFF));
    }
}

// 原文栏：按 UTF-8 编码回字节
void EncodeUtf8(const std::wstring &text, std::vector<BYTE> &out)
{
    out.clear();
    std::string u = ToUtf8(text);
    out.assign(u.begin(), u.end());
}

std::wstring BuildRaw(const std::vector<BYTE> &data, size_t limit)
{
    return FromUtf8(data, 0, (std::min)(data.size(), limit));
}

/* ---------- 窗口状态 ---------- */

struct Viewer
{
    HWND hwnd = nullptr;
    HWND title = nullptr;
    HWND strLabel = nullptr;
    HWND strPane = nullptr;
    HWND asciiLabel = nullptr;
    HWND asciiPane = nullptr;
    HWND uniLabel = nullptr;
    HWND uniPane = nullptr;
    HWND rawLabel = nullptr;
    HWND rawPane = nullptr;
    HWND status = nullptr;
    HWND btnSave = nullptr;
    HWND btnClose = nullptr;
    HFONT font = nullptr;
    std::wstring path;
    std::vector<BYTE> data;
    BinaryOpenMode mode = BinaryOpenMode::Hex;
    bool dirty = false;
    bool loading = false;
    bool truncated = false;
    HWND pendingEdit = nullptr;
    bool pendingPosted = false;
};

const int kIdSave = 40001;
const int kIdClose = 40002;
const int kIdSaveWrite = 41001;
const int kIdSaveExport0x = 41002;
const int kIdSaveExport0b = 41003;
const int kIdSaveBoth = 41004;

std::wstring ModeName(BinaryOpenMode m)
{
    switch (m)
    {
    case BinaryOpenMode::Bits:
        return L"二进制字符串";
    case BinaryOpenMode::Text:
        return L"普通文本三栏";
    default:
        return L"十六进制";
    }
}

void SetPaneText(Viewer *v, HWND pane, const std::wstring &text)
{
    v->loading = true;
    SetWindowTextW(pane, text.c_str());
    v->loading = false;
}

std::wstring StrPaneText(const Viewer *v, const std::vector<BYTE> &bytes)
{
    if (v->mode == BinaryOpenMode::Bits)
        return BuildBits(bytes, kDisplayLimit, nullptr);
    if (v->mode == BinaryOpenMode::Hex)
        return BuildHex(bytes, kDisplayLimit, nullptr);
    return BuildRaw(bytes, kDisplayLimit);
}

// source 为触发编辑的栏；其余三栏按最新字节重刷（不动 source，避免打断光标）
void RefreshPanes(Viewer *v, HWND source)
{
    wchar_t status[256] = {};
    _snwprintf_s(status, _countof(status), _TRUNCATE, L"%s · %llu 字节 · %s%s",
                 v->path.c_str(), static_cast<unsigned long long>(v->data.size()), ModeName(v->mode).c_str(),
                 v->truncated ? L" · 仅预览前 256 KB" : L"");
    SetWindowTextW(v->status, status);

    if (source != v->strPane && v->mode != BinaryOpenMode::Text)
        SetPaneText(v, v->strPane, StrPaneText(v, v->data));
    if (source != v->strPane && v->mode == BinaryOpenMode::Text)
        SetPaneText(v, v->strPane, BuildRaw(v->data, kDisplayLimit));
    if (source != v->asciiPane)
        SetPaneText(v, v->asciiPane, BuildAscii(v->data, kDisplayLimit));
    if (source != v->uniPane)
        SetPaneText(v, v->uniPane, BuildUnicode(v->data, kDisplayLimit));
    if (source != v->rawPane)
        SetPaneText(v, v->rawPane, BuildRaw(v->data, kDisplayLimit));
}

void ApplyPaneEdit(Viewer *v, HWND source)
{
    if (v->truncated || v->loading)
        return;
    const std::wstring text = ReadPaneText(source);
    std::vector<BYTE> bytes;
    if (source == v->strPane)
    {
        if (v->mode == BinaryOpenMode::Hex)
            ParseHex(text, bytes);
        else if (v->mode == BinaryOpenMode::Bits)
            ParseBits(text, bytes);
        else
            EncodeUtf8(text, bytes);
    }
    else if (source == v->asciiPane)
        EncodeAscii(text, bytes);
    else if (source == v->uniPane)
        EncodeUnicode(text, bytes);
    else
        EncodeUtf8(text, bytes);

    v->data = bytes;
    v->dirty = true;
    RefreshPanes(v, source);
    SetWindowTextW(v->hwnd, (L"二进制视图 * - " + v->path).c_str());
}

/* EN_CHANGE 是延后处理的：保存 / 关闭之前必须先把队列里的最后一次编辑同步进去，
   否则会保存（或丢掉）上一次的内容。 */
void FlushPendingEdit(Viewer *v)
{
    if (!v || !v->pendingEdit)
        return;
    HWND h = v->pendingEdit;
    v->pendingEdit = nullptr;
    v->pendingPosted = false;
    ApplyPaneEdit(v, h);
}

/* ---------- 保存 ---------- */

struct SaveDlgState
{
    int result = 0;
    bool done = false;
};

SaveDlgState *g_saveDlg = nullptr;

LRESULT CALLBACK SaveDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_COMMAND:
    {
        const int id = static_cast<int>(LOWORD(wp));
        if (g_saveDlg && id >= kIdSaveWrite && id <= kIdSaveBoth)
        {
            g_saveDlg->result = id - kIdSaveWrite + 1;
            g_saveDlg->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == IDCANCEL)
        {
            if (g_saveDlg)
                g_saveDlg->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        if (g_saveDlg)
            g_saveDlg->done = true;
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int AskSaveChoice(HWND owner)
{
    // 四个按钮的小对话框（MessageBox 最多三个按钮）
    static bool registered = false;
    if (!registered)
    {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = SaveDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = L"QingxiSaveDlg";
        RegisterClassExW(&wc);
        registered = true;
    }

    SaveDlgState st;
    const int w = 440, h = 330;
    RECT rc{};
    GetWindowRect(owner, &rc);
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"QingxiSaveDlg", L"保存方式",
                                WS_POPUP | WS_CAPTION | WS_SYSMENU,
                                rc.left + ((rc.right - rc.left) - w) / 2,
                                rc.top + ((rc.bottom - rc.top) - h) / 2, w, h, owner, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!hwnd)
        return 0;
    g_saveDlg = &st;
    HFONT font = UiFont();
    HWND tip = CreateWindowExW(0, L"STATIC", L"已修改的内容要怎么保存？（导出扩展名跟在原文件名后面）",
                               WS_CHILD | WS_VISIBLE, 16, 14, w - 32, 40, hwnd, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
    SendMessageW(tip, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);

    const wchar_t *texts[4] = {L"写入原文件", L"导出 .0x 文件", L"导出 .0b 文件", L"导出并写入原文件"};
    for (int i = 0; i < 4; ++i)
    {
        HWND btn = CreateWindowExW(0, L"BUTTON", texts[i], WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 16,
                                   58 + i * 52, w - 32, 40, hwnd,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSaveWrite + i)),
                                   GetModuleHandleW(nullptr), nullptr);
        SendMessageW(btn, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }

    EnableWindow(owner, FALSE);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd);

    MSG msg = {};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (IsWindow(hwnd))
        DestroyWindow(hwnd);
    g_saveDlg = nullptr;
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    return st.result;
}

void DoSave(Viewer *v)
{
    FlushPendingEdit(v);
    // 每次编辑都会把字节写回 v->data，这里直接取用（截断预览时也保持原字节）
    std::vector<BYTE> bytes = v->data;

    const int choice = AskSaveChoice(v->hwnd);
    if (choice == 0)
        return;

    const std::wstring hexPath = v->path + L".0x";
    const std::wstring bitsPath = v->path + L".0b";
    bool ok = true;
    std::wstring what;
    switch (choice)
    {
    case 1: // 原文件
        ok = WriteBytes(v->path, bytes);
        what = L"已写入 " + v->path;
        break;
    case 2: // 导出 .0x
        ok = WriteText(hexPath, BuildHex(bytes, bytes.size(), nullptr));
        what = L"已导出 " + hexPath;
        break;
    case 3: // 导出 .0b
        ok = WriteText(bitsPath, BuildBits(bytes, bytes.size(), nullptr));
        what = L"已导出 " + bitsPath;
        break;
    case 4: // 导出 + 写原文件
    {
        ok = WriteBytes(v->path, bytes);
        if (ok)
            ok = WriteText(hexPath, BuildHex(bytes, bytes.size(), nullptr));
        if (ok)
            ok = WriteText(bitsPath, BuildBits(bytes, bytes.size(), nullptr));
        what = L"已写入原文件并导出 .0x / .0b";
        break;
    }
    default:
        break;
    }
    if (!ok)
    {
        MessageBoxW(v->hwnd, L"保存失败：文件可能被占用或没有写权限。", L"二进制视图", MB_ICONERROR);
        return;
    }
    v->data = bytes;
    v->dirty = false;
    SetWindowTextW(v->hwnd, (L"二进制视图 - " + v->path).c_str());
    MessageBoxW(v->hwnd, what.c_str(), L"二进制视图", MB_ICONINFORMATION);
}

/* ---------- 布局 ---------- */

void Layout(Viewer *v)
{
    RECT rc;
    GetClientRect(v->hwnd, &rc);
    const int w = rc.right, h = rc.bottom;
    const int btnH = 30, statusH = 20, labelH = 18, pad = 8;
    const int top = pad;
    MoveWindow(v->title, pad, top, w - pad * 2, labelH, TRUE);
    const int paneTop = top + labelH + 2;
    const int btnY = h - pad - btnH;
    const int statusY = btnY - statusH - 4;
    const int paneBottom = statusY - 4;

    const int colW = (w - pad * 5) / 4;

    MoveWindow(v->strLabel, pad, paneTop, colW, labelH, TRUE);
    MoveWindow(v->asciiLabel, pad * 2 + colW, paneTop, colW, labelH, TRUE);
    MoveWindow(v->uniLabel, pad * 3 + colW * 2, paneTop, colW, labelH, TRUE);
    MoveWindow(v->rawLabel, pad * 4 + colW * 3, paneTop, colW, labelH, TRUE);
    const int editTop = paneTop + labelH + 2;
    const int editH = paneBottom - editTop;
    MoveWindow(v->strPane, pad, editTop, colW, editH, TRUE);
    MoveWindow(v->asciiPane, pad * 2 + colW, editTop, colW, editH, TRUE);
    MoveWindow(v->uniPane, pad * 3 + colW * 2, editTop, colW, editH, TRUE);
    MoveWindow(v->rawPane, pad * 4 + colW * 3, editTop, colW, editH, TRUE);

    MoveWindow(v->status, pad, statusY, w - pad * 2, statusH, TRUE);
    MoveWindow(v->btnSave, w - pad - 96, btnY, 92, 28, TRUE);
    MoveWindow(v->btnClose, w - pad - 96 - 6 - 92, btnY, 92, 28, TRUE);
}

LRESULT CALLBACK ViewerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    Viewer *v = reinterpret_cast<Viewer *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg)
    {
    case WM_COMMAND:
        if (!v)
            break;
        if (static_cast<int>(LOWORD(wp)) == kIdSave)
        {
            DoSave(v);
            return 0;
        }
        if (static_cast<int>(LOWORD(wp)) == kIdClose)
        {
            SendMessageW(hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        if (HIWORD(wp) == EN_CHANGE && !v->loading)
        {
            HWND h = reinterpret_cast<HWND>(lp);
            if (h == v->strPane || h == v->asciiPane || h == v->uniPane || h == v->rawPane)
            {
                // EN_CHANGE 可能早于控件文本更新，投递到消息队列里再读
                v->pendingEdit = h;
                if (!v->pendingPosted)
                {
                    v->pendingPosted = true;
                    PostMessageW(hwnd, WM_APP + 1, 0, 0);
                }
                return 0;
            }
        }
        break;
    case WM_APP + 1:
        if (v && v->pendingEdit)
        {
            v->pendingPosted = false;
            HWND src = v->pendingEdit;
            v->pendingEdit = nullptr;
            ApplyPaneEdit(v, src);
        }
        return 0;
    case WM_SIZE:
        if (v)
            Layout(v);
        break;
    case WM_CLOSE:
        if (v)
            FlushPendingEdit(v);
        if (v && v->dirty)
        {
            if (MessageBoxW(hwnd, L"内容已修改，还没有保存。确定关闭？", L"二进制视图",
                            MB_YESNO | MB_ICONWARNING) != IDYES)
                return 0;
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (v)
        {
            if (v->font)
                DeleteObject(v->font);
            delete v;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
} // namespace

bool BinaryLooksBinary(const std::vector<BYTE> &data)
{
    if (data.empty())
        return false;
    // UTF-16 文本按 BOM 识别，不当作二进制
    if (data.size() >= 2)
    {
        if ((data[0] == 0xFF && data[1] == 0xFE) || (data[0] == 0xFE && data[1] == 0xFF))
            return false;
    }
    size_t bad = 0;
    for (BYTE b : data)
    {
        // 只统计真正的控制字符：UTF-8 续字节 0x80–0xA0 是中文字符的一部分，不能算“不可见”
        if ((b < 0x20 && b != 0x09 && b != 0x0A && b != 0x0D && b != 0x0C) || b == 0x7F)
            ++bad;
    }
    return (bad * 100) / data.size() >= 20;
}

bool BinaryThreePaneEnabled()
{
    if (!g_threePaneLoaded)
    {
        DWORD v = 0;
        if (StorageGetDword(kStoreKey, kThreePaneValue, &v))
            g_threePane = v != 0;
        g_threePaneLoaded = true;
    }
    return g_threePane;
}

void BinarySetThreePaneEnabled(bool on)
{
    g_threePane = on;
    g_threePaneLoaded = true;
    StorageSetDword(kStoreKey, kThreePaneValue, on ? 1 : 0);
}

bool BinaryAskOpenMode(HWND owner, const std::wstring &path, BinaryOpenMode *mode)
{
    std::wstring msg = L"「" + path + L"」不是纯文本（不可见字符超过 20%）。\n\n"
                       L"是 = 以十六进制字符串打开\n否 = 以二进制字符串（0/1）打开\n取消 = 不打开";
    const int r = MessageBoxW(owner, msg.c_str(), L"二进制文件", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDYES)
    {
        *mode = BinaryOpenMode::Hex;
        return true;
    }
    if (r == IDNO)
    {
        *mode = BinaryOpenMode::Bits;
        return true;
    }
    return false;
}

void BinaryShowWindow(HWND owner, const std::wstring &path, std::vector<BYTE> data, BinaryOpenMode mode)
{

    static bool registered = false;
    if (!registered)
    {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ViewerProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = L"QingxiBinaryView";
        RegisterClassExW(&wc);
        registered = true;
    }

    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, L"QingxiBinaryView", L"二进制视图",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1280,
                                660, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd)
        return;

    Viewer *v = new Viewer();
    v->hwnd = hwnd;
    v->path = path;
    v->data = std::move(data);
    v->mode = mode;
    v->font = UiFont();
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(v));

    v->title = CreateWindowExW(0, L"STATIC", (L"文件：" + path).c_str(), WS_CHILD | WS_VISIBLE,
                               0, 0, 10, 10, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    v->strLabel = CreateWindowExW(0, L"STATIC",
                                  mode == BinaryOpenMode::Bits ? L"字符串（二进制 0/1）"
                                                               : (mode == BinaryOpenMode::Hex ? L"字符串（十六进制）"
                                                                                              : L"字符串（文本）"),
                                  WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    v->asciiLabel = CreateWindowExW(0, L"STATIC", L"ASCII", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd,
                                    nullptr, GetModuleHandleW(nullptr), nullptr);
    v->uniLabel = CreateWindowExW(0, L"STATIC", L"Unicode（UTF-16LE 解释）", WS_CHILD | WS_VISIBLE,
                                  0, 0, 10, 10, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    v->rawLabel = CreateWindowExW(0, L"STATIC", L"原文（UTF-8 解释）", WS_CHILD | WS_VISIBLE,
                                  0, 0, 10, 10, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);

    const DWORD editStyle = WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_AUTOVSCROLL |
                            ES_AUTOHSCROLL | ES_WANTRETURN;
    v->strPane = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", editStyle, 0, 0, 10, 10, hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(100)), nullptr, nullptr);
    v->asciiPane = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", editStyle, 0, 0, 10, 10, hwnd,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(101)), nullptr, nullptr);
    v->uniPane = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", editStyle, 0, 0, 10, 10, hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(102)), nullptr, nullptr);
    v->rawPane = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", editStyle, 0, 0, 10, 10, hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(103)), nullptr, nullptr);
    v->status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS, 0, 0, 10, 10,
                                hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
    v->btnSave = CreateWindowExW(0, L"BUTTON", L"保存", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10, 10,
                                 hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSave)), nullptr, nullptr);
    v->btnClose = CreateWindowExW(0, L"BUTTON", L"关闭", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10, 10,
                                  hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdClose)), nullptr, nullptr);

    for (HWND c : {v->title, v->strLabel, v->asciiLabel, v->uniLabel, v->rawLabel, v->strPane, v->asciiPane,
                   v->uniPane, v->rawPane, v->status, v->btnSave, v->btnClose})
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(v->font), TRUE);

    v->truncated = v->data.size() > kDisplayLimit;
    if (v->truncated)
        for (HWND c : {v->strPane, v->asciiPane, v->uniPane, v->rawPane})
            SendMessageW(c, EM_SETREADONLY, TRUE, 0);
    SetPaneText(v, v->strPane, StrPaneText(v, v->data));
    RefreshPanes(v, v->strPane);


    Layout(v);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd);
}
