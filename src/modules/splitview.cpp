#include "splitview.h"

#include "../core/globals.h"
#include "../core/storage.h"
#include "binaryview.h"
#include "textfit.h"
#include "ui.h"

#include <windows.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cwctype>

namespace
{
const wchar_t *kClass = L"QingxiSplitView";
const wchar_t *kStoreKey = L"Software\\LegacyNotepad";
const wchar_t *kPanesValue = L"SplitPaneCount";
const size_t kDisplayLimit = 256 * 1024;
const int kMaxPanes = 4;

const wchar_t *const kModeNames[] = {L"0x 十六进制", L"0b 二进制", L"UTF-8", L"UTF-8 BOM",
                                     L"ASCII",      L"UTF-16LE",   L"UTF-16BE", L"ANSI"};
const int kModeCount = 8;

/* ---------- 编解码 ---------- */

std::string ToUtf8(const std::wstring &s)
{
    if (s.empty())
        return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    if (len > 0)
        WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len, nullptr, nullptr);
    return out;
}

std::wstring FromCodePage(const std::vector<BYTE> &data, size_t limit, UINT cp)
{
    const size_t n = (std::min)(data.size(), limit);
    if (n == 0)
        return std::wstring();
    std::string s(reinterpret_cast<const char *>(data.data()), n);
    int len = MultiByteToWideChar(cp, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0)
        return std::wstring();
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(cp, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

std::wstring BuildHex(const std::vector<BYTE> &data, size_t limit)
{
    const size_t n = (std::min)(data.size(), limit);
    std::wstring out;
    out.reserve(n * 3 + 64);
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
        out += L"\r\n\r\n……（超过 256 KB 只预览，保存按原始字节）";
    return out;
}

std::wstring BuildBits(const std::vector<BYTE> &data, size_t limit)
{
    const size_t n = (std::min)(data.size(), limit);
    std::wstring out;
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
        out += L"\r\n\r\n……（超过 256 KB 只预览，保存按原始字节）";
    return out;
}

std::wstring DecodePane(const std::vector<BYTE> &data, int mode, size_t limit, bool *strippedBom = nullptr)
{
    if (strippedBom)
        *strippedBom = false;
    switch (mode)
    {
    case 0:
        return BuildHex(data, limit);
    case 1:
        return BuildBits(data, limit);
    case 4: // ASCII
    {
        const size_t n = (std::min)(data.size(), limit);
        std::wstring out;
        out.reserve(n);
        for (size_t i = 0; i < n; ++i)
            out += (data[i] >= 0x20 && data[i] < 0x7F) ? static_cast<wchar_t>(data[i]) : L'.';
        return out;
    }
    case 5: // UTF-16LE
    case 6: // UTF-16BE
    {
        const size_t n = (std::min)(data.size(), limit);
        std::wstring out;
        out.reserve(n / 2 + 1);
        for (size_t i = 0; i + 1 < n; i += 2)
        {
            const wchar_t c = (mode == 5) ? static_cast<wchar_t>(data[i] | (data[i + 1] << 8))
                                          : static_cast<wchar_t>((data[i] << 8) | data[i + 1]);
            out += (c >= 32 && c != 0x7F) ? c : L'.';
        }
        return out;
    }
    case 7:
        return FromCodePage(data, limit, CP_ACP);
    case 3: // UTF-8 BOM：显示时去掉 BOM
    {
        std::vector<BYTE> copy(data);
        if (copy.size() >= 3 && copy[0] == 0xEF && copy[1] == 0xBB && copy[2] == 0xBF)
        {
            copy.erase(copy.begin(), copy.begin() + 3);
            if (strippedBom)
                *strippedBom = true;
        }
        return FromCodePage(copy, limit, CP_UTF8);
    }
    default:
        return FromCodePage(data, limit, CP_UTF8);
    }
}

void EncodePane(const std::wstring &text, int mode, std::vector<BYTE> &out)
{
    out.clear();
    switch (mode)
    {
    case 0:
    {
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
                continue;
            if (hi < 0)
                hi = v;
            else
            {
                out.push_back(static_cast<BYTE>((hi << 4) | v));
                hi = -1;
            }
        }
        break;
    }
    case 1:
    {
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
        break;
    }
    case 4:
        for (wchar_t c : text)
        {
            if (c == L'\r' || c == L'\n')
                continue;
            out.push_back(static_cast<BYTE>(c <= 0xFF ? c : L'?'));
        }
        break;
    case 5:
    case 6:
        for (wchar_t c : text)
        {
            if (mode == 5)
            {
                out.push_back(static_cast<BYTE>(c & 0xFF));
                out.push_back(static_cast<BYTE>((c >> 8) & 0xFF));
            }
            else
            {
                out.push_back(static_cast<BYTE>((c >> 8) & 0xFF));
                out.push_back(static_cast<BYTE>(c & 0xFF));
            }
        }
        break;
    case 7:
    {
        int len = WideCharToMultiByte(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        if (len > 0)
        {
            out.resize(static_cast<size_t>(len));
            WideCharToMultiByte(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()), reinterpret_cast<char *>(out.data()), len,
                                nullptr, nullptr);
        }
        break;
    }
    case 3:
        out.push_back(0xEF);
        out.push_back(0xBB);
        out.push_back(0xBF);
        [[fallthrough]];
    default:
    {
        std::string u = ToUtf8(text);
        out.insert(out.end(), u.begin(), u.end());
        break;
    }
    }
}

/* ---------- 状态 ---------- */

struct SplitView
{
    HWND hwnd = nullptr;
    HWND title = nullptr;
    HWND countLabel = nullptr;
    HWND countCombo = nullptr;
    HWND btnSave = nullptr;
    HWND btnClose = nullptr;
    HWND status = nullptr;
    HWND edits[kMaxPanes] = {};
    HWND modeCombos[kMaxPanes] = {};
    int modes[kMaxPanes] = {0, 4, 5, 2};
    int count = 4;
    HFONT font = nullptr;
    std::wstring path;
    std::vector<BYTE> data;
    bool dirty = false;
    bool loading = false;
    bool truncated = false;
    HWND pendingEdit = nullptr;
    bool pendingPosted = false;
    bool closingConfirmed = false;
};

SplitView *g_split = nullptr;

const int kIdCount = 50001;
const int kIdSave = 50002;
const int kIdClose = 50003;
const int kIdModeBase = 50100;
const int kIdEditBase = 50200;
const int kIdSaveWrite = 51001;
const int kIdSaveBoth = 51004;

void SetPaneText(SplitView *v, int idx, const std::wstring &text)
{
    v->loading = true;
    SetWindowTextW(v->edits[idx], text.c_str());
    v->loading = false;
}

std::wstring ReadPaneText(SplitView *v, int idx)
{
    HWND h = v->edits[idx];
    const int len = GetWindowTextLengthW(h);
    if (len <= 0)
        return std::wstring();
    std::wstring t(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(h, &t[0], len + 1);
    t.resize(static_cast<size_t>(len));
    return t;
}

void UpdateStatus(SplitView *v)
{
    wchar_t buf[300] = {};
    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%s · %llu 字节%s%s", v->path.c_str(),
                 static_cast<unsigned long long>(v->data.size()), v->dirty ? L" · 未保存" : L"",
                 v->truncated ? L" · 仅预览前 256 KB" : L"");
    SetWindowTextW(v->status, buf);
    std::wstring cap = v->dirty ? L"*" : L"";
    cap += v->path;
    SetWindowTextW(v->hwnd, cap.c_str());
}

void RefreshPanes(SplitView *v, int source)
{
    for (int i = 0; i < v->count; ++i)
    {
        if (i == source)
            continue;
        SetPaneText(v, i, DecodePane(v->data, v->modes[i], kDisplayLimit));
    }
    UpdateStatus(v);
}

void ApplyEdit(SplitView *v, int idx)
{
    if (v->truncated || v->loading)
        return;
    std::vector<BYTE> bytes;
    EncodePane(ReadPaneText(v, idx), v->modes[idx], bytes);
    v->data = bytes;
    v->dirty = true;
    RefreshPanes(v, idx);
}

/* 最后一次编辑是通过 PostMessage 延后应用的：保存 / 关闭 / 换格式之前
   必须先把它同步落进去，否则丢掉最后敲的字。 */
void FlushPendingEdit(SplitView *v)
{
    if (!v || !v->pendingEdit)
        return;
    HWND h = v->pendingEdit;
    v->pendingEdit = nullptr;
    v->pendingPosted = false; // 已投递的 WM_APP+2 会因 pendingEdit 为空自然跳过
    for (int i = 0; i < kMaxPanes; ++i)
    {
        if (h == v->edits[i])
        {
            ApplyEdit(v, i);
            break;
        }
    }
}

/* ---------- 保存对话框 ---------- */

bool GetSaveChoice(HWND owner, int *choice)
{
    const int r = MessageBoxW(owner,
                              L"保存到原文件？\n\n是 = 写回原文件\n否 = 弹出其它导出选项\n取消 = 放弃保存",
                              L"保存", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDYES)
    {
        *choice = 1;
        return true;
    }
    if (r == IDNO)
    {
        const int r2 = MessageBoxW(owner,
                                   L"导出为文本形式？\n\n是 = 同时导出 .0x 与 .0b 并写回原文件\n否 = 只导出 .0x\n取消 = 只导出 .0b",
                                   L"导出", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r2 == IDYES)
            *choice = 4;
        else if (r2 == IDNO)
            *choice = 2;
        else
            *choice = 3;
        return true;
    }
    return false;
}

bool WriteBytes(const std::wstring &path, const std::vector<BYTE> &data)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD wrote = 0;
    const bool ok = data.empty() || (WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &wrote, nullptr) &&
                                     wrote == data.size());
    CloseHandle(h);
    return ok;
}

bool WriteText(const std::wstring &path, const std::wstring &text)
{
    std::string u = ToUtf8(text);
    std::vector<BYTE> bytes(u.begin(), u.end());
    return WriteBytes(path, bytes);
}

void DoSave(SplitView *v)
{
    FlushPendingEdit(v); // 保存前把排队中的最后编辑落进 v->data
    int choice = 0;
    if (!GetSaveChoice(v->hwnd, &choice))
        return;
    const std::vector<BYTE> bytes = v->data;
    const std::wstring hexPath = v->path + L".0x";
    const std::wstring bitsPath = v->path + L".0b";
    bool ok = true;
    std::wstring what;
    switch (choice)
    {
    case 1:
        ok = WriteBytes(v->path, bytes);
        what = L"已写入 " + v->path;
        break;
    case 2:
        ok = WriteText(hexPath, BuildHex(bytes, bytes.size()));
        what = L"已导出 " + hexPath;
        break;
    case 3:
        ok = WriteText(bitsPath, BuildBits(bytes, bytes.size()));
        what = L"已导出 " + bitsPath;
        break;
    default:
        ok = WriteBytes(v->path, bytes);
        if (ok)
            ok = WriteText(hexPath, BuildHex(bytes, bytes.size()));
        if (ok)
            ok = WriteText(bitsPath, BuildBits(bytes, bytes.size()));
        what = L"已写入原文件并导出 .0x / .0b";
        break;
    }
    if (!ok)
    {
        MessageBoxW(v->hwnd, L"保存失败：文件可能被占用或没有写权限。", L"保存", MB_ICONERROR);
        return;
    }
    v->dirty = false;
    UpdateStatus(v);
    MessageBoxW(v->hwnd, what.c_str(), L"保存", MB_ICONINFORMATION);
}

/* ---------- 布局 ---------- */

int HeaderHeight() { return 36; }

void Layout(SplitView *v)
{
    RECT rc;
    GetClientRect(v->hwnd, &rc);
    const int w = rc.right, h = rc.bottom;
    const int pad = 8;
    const int hdr = HeaderHeight();

    MoveWindow(v->title, pad, 6, (std::max)(80, w - 320), 24, TRUE);
    MoveWindow(v->countLabel, w - 312, 6, 40, 24, TRUE);
    MoveWindow(v->countCombo, w - 268, 5, 62, 220, TRUE);
    MoveWindow(v->btnSave, w - 198, 4, 72, 28, TRUE);
    MoveWindow(v->btnClose, w - 118, 4, 72, 28, TRUE);

    const int n = v->count;
    const int colW = (w - pad * (n + 1)) / n;
    const int top = hdr;
    const int comboH = 24;
    const int editTop = top + comboH + 4;
    const int statusH = 20;
    const int editBottom = h - statusH - 6;
    for (int i = 0; i < kMaxPanes; ++i)
    {
        const bool on = i < n;
        ShowWindow(v->modeCombos[i], on ? SW_SHOW : SW_HIDE);
        ShowWindow(v->edits[i], on ? SW_SHOW : SW_HIDE);
        if (!on)
            continue;
        const int x = pad + i * (colW + pad);
        MoveWindow(v->modeCombos[i], x, top, colW, 200, TRUE);
        MoveWindow(v->edits[i], x, editTop, colW, (std::max)(1, editBottom - editTop), TRUE);
    }
    MoveWindow(v->status, pad, h - statusH - 2, w - pad * 2, statusH, TRUE);

    for (int i = 0; i < kMaxPanes; ++i)
    {
        if (v->modeCombos[i])
            SendMessageW(v->modeCombos[i], CB_SETDROPPEDWIDTH, colW, 0);
    }
}

/* ---------- 窗口过程 ---------- */

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    SplitView *v = g_split;
    switch (msg)
    {
    case WM_COMMAND:
    {
        if (!v)
            break;
        const int id = static_cast<int>(LOWORD(wp));
        const int code = HIWORD(wp);
        if (code == CBN_SELCHANGE && reinterpret_cast<HWND>(lp) == v->countCombo)
        {
            FlushPendingEdit(v); // 换栏数会重排全部格子，先吃掉未应用的输入
            const int sel = static_cast<int>(SendMessageW(v->countCombo, CB_GETCURSEL, 0, 0));
            v->count = sel >= 0 && sel < kMaxPanes ? sel + 1 : 4;
            StorageSetDword(kStoreKey, kPanesValue, static_cast<DWORD>(v->count));
            Layout(v);
            RefreshPanes(v, -1);
            return 0;
        }
        for (int i = 0; i < kMaxPanes; ++i)
        {
            if (code == CBN_SELCHANGE && reinterpret_cast<HWND>(lp) == v->modeCombos[i])
            {
                FlushPendingEdit(v);
                const int sel = static_cast<int>(SendMessageW(v->modeCombos[i], CB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel < kModeCount)
                {
                    v->modes[i] = sel;
                    RefreshPanes(v, -1);
                }
                return 0;
            }
            if (code == EN_CHANGE && reinterpret_cast<HWND>(lp) == v->edits[i] && !v->loading)
            {
                v->pendingEdit = reinterpret_cast<HWND>(lp);
                if (!v->pendingPosted)
                {
                    v->pendingPosted = true;
                    PostMessageW(hwnd, WM_APP + 2, 0, 0);
                }
                return 0;
            }
        }
        if (id == kIdSave)
        {
            DoSave(v);
            return 0;
        }
        if (id == kIdClose)
        {
            if (SplitViewConfirmClose())
                SplitViewClose();
            return 0;
        }
        break;
    }
    case WM_APP + 2:
        if (v && v->pendingEdit)
        {
            v->pendingPosted = false;
            HWND h = v->pendingEdit;
            v->pendingEdit = nullptr;
            for (int i = 0; i < kMaxPanes; ++i)
                if (h == v->edits[i])
                    ApplyEdit(v, i);
        }
        return 0;
    case WM_SIZE:
        if (v)
            Layout(v);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void CreateOnce(HWND parent)
{
    static bool reg = false;
    if (!reg)
    {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kClass;
        RegisterClassExW(&wc);
        reg = true;
    }

    SplitView *v = new SplitView();
    v->hwnd = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 10, 10, parent, nullptr,
                              GetModuleHandleW(nullptr), nullptr);
    v->font = UiFont();
    g_split = v;

    DWORD cnt = 0;
    v->count = StorageGetDword(kStoreKey, kPanesValue, &cnt) && cnt >= 1 && cnt <= kMaxPanes ? static_cast<int>(cnt) : 4;

    v->title = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS, 0, 0, 10, 10, v->hwnd,
                               nullptr, nullptr, nullptr);
    v->countLabel = CreateWindowExW(0, L"STATIC", L"分屏", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, v->hwnd, nullptr,
                                    nullptr, nullptr);
    v->countCombo = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0,
                                    10, 10, v->hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdCount)),
                                    nullptr, nullptr);
    for (int i = 1; i <= kMaxPanes; ++i)
    {
        wchar_t b[16];
        _snwprintf_s(b, _countof(b), _TRUNCATE, L"%d 栏", i);
        SendMessageW(v->countCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(b));
    }
    SendMessageW(v->countCombo, CB_SETCURSEL, v->count - 1, 0);

    v->btnSave = CreateWindowExW(0, L"BUTTON", L"保存", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, v->hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSave)), nullptr, nullptr);
    v->btnClose = CreateWindowExW(0, L"BUTTON", L"关闭", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, v->hwnd,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdClose)), nullptr, nullptr);

    for (int i = 0; i < kMaxPanes; ++i)
    {
        v->modeCombos[i] = CreateWindowExW(0, L"COMBOBOX", L"",
                                           WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 10, 10,
                                           v->hwnd,
                                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdModeBase + i)), nullptr,
                                           nullptr);
        for (int m = 0; m < kModeCount; ++m)
            SendMessageW(v->modeCombos[i], CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kModeNames[m]));
        v->edits[i] = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                      WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_AUTOVSCROLL |
                                          ES_AUTOHSCROLL | ES_WANTRETURN,
                                      0, 0, 10, 10, v->hwnd,
                                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEditBase + i)), nullptr, nullptr);
    }
    v->status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS, 0, 0, 10, 10, v->hwnd,
                                nullptr, nullptr, nullptr);

    for (HWND c : {v->title, v->countLabel, v->countCombo, v->btnSave, v->btnClose, v->status})
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(v->font), TRUE);
    for (int i = 0; i < kMaxPanes; ++i)
    {
        SendMessageW(v->modeCombos[i], WM_SETFONT, reinterpret_cast<WPARAM>(v->font), TRUE);
        SendMessageW(v->edits[i], WM_SETFONT, reinterpret_cast<WPARAM>(v->font), TRUE);
    }
}

void ApplyInitialModes(SplitView *v, PaneMode initial)
{
    switch (initial)
    {
    case PaneMode::Hex:
        v->modes[0] = 0;
        v->modes[1] = 4;
        v->modes[2] = 5;
        v->modes[3] = 2;
        break;
    case PaneMode::Bits:
        v->modes[0] = 1;
        v->modes[1] = 4;
        v->modes[2] = 5;
        v->modes[3] = 2;
        break;
    default: // 普通文本三栏/四栏：文本为主
        v->modes[0] = 2;
        v->modes[1] = 4;
        v->modes[2] = 5;
        v->modes[3] = 0;
        break;
    }
    for (int i = 0; i < kMaxPanes; ++i)
        SendMessageW(v->modeCombos[i], CB_SETCURSEL, v->modes[i], 0);
}

} // namespace

bool SplitViewActive()
{
    return g_split && g_split->hwnd && IsWindowVisible(g_split->hwnd);
}

void SplitViewShow(HWND parent, const std::wstring &path, std::vector<BYTE> data, PaneMode initial)
{
    if (!g_split || !IsWindow(g_split->hwnd))
        CreateOnce(parent);
    SplitView *v = g_split;
    v->path = path;
    v->data = std::move(data);
    v->dirty = false;
    v->pendingEdit = nullptr;
    v->pendingPosted = false;
    v->truncated = v->data.size() > kDisplayLimit;
    ApplyInitialModes(v, initial);

    SetWindowTextW(v->title, (L"文件：" + path).c_str());
    for (int i = 0; i < kMaxPanes; ++i)
        SendMessageW(v->edits[i], EM_SETREADONLY, v->truncated ? TRUE : FALSE, 0);
    for (int i = 0; i < kMaxPanes; ++i)
        SetPaneText(v, i, DecodePane(v->data, v->modes[i], kDisplayLimit));
    UpdateStatus(v);

    RECT re;
    GetWindowRect(g_hwndEditor ? g_hwndEditor : parent, &re);
    POINT tl = {re.left, re.top};
    if (GetParent(v->hwnd))
        ScreenToClient(GetParent(v->hwnd), &tl);
    MoveWindow(v->hwnd, tl.x, tl.y, (std::max)(200, static_cast<int>(re.right - re.left)),
               (std::max)(120, static_cast<int>(re.bottom - re.top)), TRUE);

    Layout(v);
    ShowWindow(v->hwnd, SW_SHOW);
    if (g_hwndEditor)
        ShowWindow(g_hwndEditor, SW_HIDE);
    SetWindowTextW(g_hwndMain, (path + L" - Qingxi Notepad").c_str());
}

void SplitViewLayout(int x, int y, int w, int h)
{
    if (!g_split || !g_split->hwnd)
        return;
    MoveWindow(g_split->hwnd, x, y, w, h, TRUE);
}

bool SplitViewHandleSave()
{
    if (!SplitViewActive())
        return false;
    DoSave(g_split);
    return true;
}

bool SplitViewConfirmClose()
{
    if (!SplitViewActive() || !g_split)
        return true;
    FlushPendingEdit(g_split);
    if (!g_split->dirty)
        return true;
    return MessageBoxW(g_split->hwnd, L"内容已修改，还没有保存。确定关闭？", L"关闭",
                       MB_YESNO | MB_ICONWARNING) == IDYES;
}

void SplitViewClose()
{
    if (!g_split)
        return;
    ShowWindow(g_split->hwnd, SW_HIDE);
    if (g_hwndEditor)
        ShowWindow(g_hwndEditor, SW_SHOW);
    g_split->dirty = false;
    g_split->data.clear();
    g_split->truncated = false;
    g_split->pendingEdit = nullptr;
    g_split->pendingPosted = false;
    // 标题跟着当前活动标签走，不能硬写 Untitled（会让用户以为文档没了）
    UpdateTitle();
    if (g_hwndEditor)
        SetFocus(g_hwndEditor);
}
