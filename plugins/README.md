# 插件说明（4.3.0）

插件就是一个普通 DLL，放在程序目录的 `plugins\` 文件夹里，启动时自动扫描加载。
加载失败或回调崩溃都不会拖垮主程序：菜单/事件/文件处理回调都有 SEH 隔离。

插件必须导出：

```cpp
extern "C" __declspec(dllexport) int QNP_PluginInit();
```

## 基础 API（4.2.0）

```cpp
auto addMenu    = (void (*)(const wchar_t*, void(*)(void*), void*))         GetProcAddress(host, "QNP_AddMenuItem");
auto addHook    = (void (*)(int, void(*)(const wchar_t*,void*), void*))     GetProcAddress(host, "QNP_AddEventHook");   // 0=打开 1=保存 2=内容变化 3=切换标签
auto addHl      = (void (*)(const wchar_t*, const wchar_t*, unsigned int))  GetProcAddress(host, "QNP_AddHighlight");   // 语言 id、单词、0xRRGGBB
auto insertText = (void (*)(const wchar_t*))                               GetProcAddress(host, "QNP_InsertText");
auto getSel     = (int (*)(wchar_t*, int))                                 GetProcAddress(host, "QNP_GetSelection");
auto curFile    = (const wchar_t *(*)())                                   GetProcAddress(host, "QNP_CurrentFile");
auto log        = (void (*)(const wchar_t*))                               GetProcAddress(host, "QNP_Log");
auto hostVer    = (const wchar_t *(*)())                                   GetProcAddress(host, "QNP_HostVersion");
```

菜单命令 id 从 40000 起按注册顺序分配，不需要插件自己管。

## 语言扩展（4.3.0）

```cpp
struct QNP_LanguageSpec {
    const wchar_t *id;          // "mylang"，唯一
    const wchar_t *display;     // 状态栏/语言菜单显示名
    const wchar_t *extensions;  // "foo,bar"，不带点
    const wchar_t *keywords;    // 逗号或换行分隔
    const wchar_t *types;
    const wchar_t *literals;
    const wchar_t *lineComment; // 例如 "#"
    const wchar_t *blockStart;  // 例如 "<!--"
    const wchar_t *blockEnd;    // 例如 "-->"
    int flags;                  // bit0 双引号串 1 单引号串 2 反引号串 3 三引号串 4 预处理器
};
int (*RegisterLanguage)(const QNP_LanguageSpec *) = GetProcAddress(host, "QNP_RegisterLanguage"); // 返回 1 成功
```

注册后，打开 `.foo` 文件会自动用这套关键字/注释规则高亮；扩展名与内置冲突时插件优先。

## 文件操作扩展（4.3.0）

```cpp
typedef int (*QNP_LoadFn)(const wchar_t *path, const unsigned char *data, int size,
                          wchar_t *out, int cap, void *user);   // 返回写入 out 的字符数，0=不处理
typedef int (*QNP_SaveFn)(const wchar_t *path, const wchar_t *text, void *user); // 返回 1 成功
int (*AddFileHandler)(const wchar_t *ext, QNP_LoadFn, QNP_SaveFn, void *user)
    = GetProcAddress(host, "QNP_AddFileHandler");
```

登记某个扩展名后：
- 打开文件：插件先把原始字节转成文本（自定义编码/加密/压缩都能做），没转成功才走内置编码识别。
- 保存文件：插件自己写盘；返回 0 表示失败，程序提示错误且不改文件名状态。

## UI 套件（4.3.0）

```cpp
HWND (*UiPanel)(HWND parent, int x, int y, int w, int h)      = "QNP_UiPanel";
void (*UiSetLayout)(HWND panel, int mode, int padding, int gap, int cols) = "QNP_UiSetLayout"; // mode: 0 不排 1 横排 2 竖排 3 网格
void (*UiRelayout)(HWND panel)                                 = "QNP_UiRelayout";
HWND (*UiButton)(HWND panel, const wchar_t *text, int id)      = "QNP_UiButton";
HWND (*UiLabel)(HWND panel, const wchar_t *text)               = "QNP_UiLabel";
HWND (*UiEdit)(HWND panel, const wchar_t *text, int id, int multiline) = "QNP_UiEdit";
HWND (*UiCheck)(HWND panel, const wchar_t *text, int id)       = "QNP_UiCheck";
HWND (*UiCombo)(HWND panel, int id)                            = "QNP_UiCombo";
HWND (*UiList)(HWND panel, int id)                             = "QNP_UiList";
```

面板是自绘容器：底色与文字色自动跟随浅/深色主题，字体与主界面一致；新控件加入后自动按当前布局重排。
控件发来的 `WM_COMMAND` 会送到面板的父窗口（也就是插件的子窗口），插件在那里处理即可。

## 子窗口（4.3.0）

```cpp
HWND (*CreateChildWindow)(const wchar_t *title, int w, int h)  = "QNP_CreateChildWindow";
int  (*SubclassChildWindow)(HWND hwnd, WNDPROC proc)          = "QNP_SubclassChildWindow";
```

`QNP_CreateChildWindow` 创建一个以主窗口为 owner 的浮动工具窗口（标题栏可拖动、可调大小），
用 `QNP_SubclassChildWindow` 挂上自己的窗口过程处理消息（返回 0 表示交给默认处理）。
在子窗口里建 `QNP_UiPanel` 会和客户区同尺寸。

## 语言 id（内置）

`text` / `c` / `cpp` / `py` / `js` …（见 `src\modules\syntax.cpp` 的静态表）。

## 示例插件

`sample\sample.cpp` 一次演示四类扩展：菜单命令 + 事件钩子 + 单词高亮、注册 `.todo` 语言、
`.qd` 倒序文本的读写接管、子窗口里的自绘面板（标签/输入框/复选框/按钮）。

编译（x64，任选其一）：

```
cl /LD /EHsc /O2 sample.cpp /link /OUT:sample.dll
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
```

把 `sample.dll` 复制到 `<程序目录>\plugins\`，重启程序，菜单栏最右边出现「插件 / Plugins」。
测试用的 `test.todo` 会按 TODO/DONE 关键字高亮；`test.qd` 内容按字节倒序存放也能正常读出。
