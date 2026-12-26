#include "core/clip.h"

#include <cstring>

namespace clip {

bool ReadText(HWND owner, std::wstring &out)
{
    out.clear();
    if (!OpenClipboard(owner))
        return false;
    if (IsClipboardFormatAvailable(CF_UNICODETEXT))
    {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
        {
            if (const wchar_t *p = static_cast<const wchar_t *>(GlobalLock(h)))
            {
                out.assign(p); // 直到遇到结尾零，剪贴板缓冲区总是零结尾
                GlobalUnlock(h);
            }
        }
    }
    CloseClipboard();
    return !out.empty();
}

bool WriteText(HWND owner, const std::wstring &s)
{
    if (!OpenClipboard(owner))
        return false;
    EmptyClipboard();
    const size_t bytes = (s.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!h)
    {
        CloseClipboard();
        return false;
    }
    bool ok = false;
    if (void *p = GlobalLock(h))
    {
        std::memcpy(p, s.c_str(), bytes);
        GlobalUnlock(h);
        // 成功后所有权归系统，不能再释放句柄
        ok = (SetClipboardData(CF_UNICODETEXT, h) != nullptr);
    }
    if (!ok)
        GlobalFree(h);
    CloseClipboard();
    return ok;
}

} // namespace clip
