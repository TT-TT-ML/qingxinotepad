#pragma once

/*  统一剪贴板读写。
    以前 codeeditor / consolewindow / compilewindow / advanced 和插件 API 里各
    自写了一份 OpenClipboard → GlobalAlloc → GlobalLock → memcpy 的流程，六份
    重复代码里全都漏了 GlobalLock 可能返回空指针这一层，插件一旦在剪贴板被别的
    进程锁住时写入就会直接把宿主写崩。这里收敛成一处实现。                */

#include <string>
#include <windows.h>

namespace clip {

// 读取剪贴板里的 Unicode 文本；没有文本或打不开剪贴板时返回 false，out 清空。
bool ReadText(HWND owner, std::wstring &out);

// 把 s 写进剪贴板（CF_UNICODETEXT）。成功返回 true。
bool WriteText(HWND owner, const std::wstring &s);

} // namespace clip
