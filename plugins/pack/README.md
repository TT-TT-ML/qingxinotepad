# 晴溪插件包（4.10.0）

十个独立插件，全部是普通 DLL，放到程序目录的 `plugins\` 里重启即生效，菜单栏最右边出现「插件 / Plugins」。

| 文件 | 名称 | 功能 |
|---|---|---|
| qnp_time.dll | 时间戳 | 插入 ISO 日期时间、日期、时间、中文日期、Unix 时间戳，自定义 strftime 格式面板 |
| qnp_case.dll | 大小写与命名 | 转大写/小写/反转大小写/单词首字母大写，snake_case、camelCase，删行尾空白 |
| qnp_lines.dll | 行处理 | 行排序升降序、去重、反转行序、删空行、加/去行号、整体缩进/反缩进 |
| qnp_json.dll | JSON 工具 | 格式化（2 空格）、压缩成一行、括号引号配对检查 |
| qnp_base64.dll | Base64 | UTF-8 文本的 Base64 编码与解码 |
| qnp_escape.dll | 转义工具 | 中文转 \uXXXX 及还原、URL 编码/解码、HTML 实体转义 |
| qnp_regex.dll | 正则替换 | 面板输入正则与替换串（支持 $1 分组），可只处理选区或全文 |
| qnp_stats.dll | 文本统计 | 面板实时显示字符（含/不含空白）、单词、行、UTF-8 字节、选区字符数 |
| qnp_todo.dll | 待办清单 | 扫描 TODO/FIXME/HACK/XXX/待办，列表展示，双击跳到对应行，可复制清单 |
| qnp_table.dll | Markdown 表格 | 指定行列数与是否带表头，一键生成表格骨架插入光标处 |

除「正则替换 / 文本统计 / 待办清单 / Markdown 表格 / 自定义时间格式」是面板外，其余都是「插件」菜单里的直接命令。
没有选区时，大小写/行处理/JSON/Base64/转义类命令会作用于整篇文档；有选区则只改选区。

## 从源码编译

```
cmake -S . -B build_v -G "Visual Studio 18 2026" -A x64
cmake --build build_v --config Release
```

产物在 `build_v\Release\qnp_*.dll`。

## 依赖的宿主 API

基础菜单/高亮/选区/插入来自 4.2.0；面板与子窗口来自 4.3.0；全文读取 `QNP_GetEditorTextLen / QNP_GetEditorText` 与 `QNP_SetEditorText` 来自 4.10.0。
在更老的宿主上，需要整篇处理的命令会退化为只处理选区。

## 4.18.0 新增：窗口 / 主题 / 侧栏面板

```cpp
HWND (*Main)()            = GetProcAddress(host, "QNP_GetMainWindow");
int  (*Dark)()            = GetProcAddress(host, "QNP_IsDarkTheme");        // 1=深色
int  (*RegPanel)(const wchar_t *id, HWND child, int widthPct) =
                           GetProcAddress(host, "QNP_RegisterSidePanel");   // 注册右侧面板，child 必须是主窗口子窗口
int  (*TogglePanel)(const wchar_t *id)  = GetProcAddress(host, "QNP_ToggleSidePanel");
int  (*PanelVis)(const wchar_t *id)     = GetProcAddress(host, "QNP_SidePanelVisible");
int  (*SetCheck)(int menuIndex, int on) = GetProcAddress(host, "QNP_SetMenuCheck"); // QNP_AddMenuItem 的返回值
void (*Relayout)()                      = GetProcAddress(host, "QNP_Relayout");
```

事件：`0=打开 1=保存 2=内容变化 3=切换标签 4=主题切换`。

面板由宿主负责显示/隐藏、占宽度和布局，插件只负责面板窗口自己的绘制；插件卸载前宿主会先销毁面板窗口，不会留下悬空窗口过程。

参考实现：`qnp_mdpreview.cpp`（Markdown 预览面板，含 LaTeX 子集公式排版）、`qnp_math.cpp`（独立公式渲染窗口）。