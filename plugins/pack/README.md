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
## 4.19.0 新增：250 个扩展接口（5 个方向 × 50）

全部通过宿主导出 `QNP_GetProc(name)` 按名字取，按需取用、不用改旧表：

```cpp
void *(*Proc)(const char *) = GetProcAddress(host, "QNP_GetProc");
auto EdTextLen = reinterpret_cast<int (*)()>(Proc("QNP_EdTextLen"));
// 或者用 qnp_api.h 里的模板：auto f = QnpFn<int (*)()>("QNP_EdTextLen");
```

### 1. 语言扩展 `QNP_Lang*`（50）

- 查询：`LangCount / LangId / LangDisplay / LangFind / LangFromPath / LangCurrent / LangDetect / LangTokenize / LangTokenTypeName`
- 关键字：`LangAddKeyword / LangRemoveKeyword / LangKeywordCount / LangKeywordAt / LangClearKeywords`
- 类型：`LangAddType / LangRemoveType / LangTypeCount / LangTypeAt`
- 字面量：`LangAddLiteral / LangRemoveLiteral / LangLiteralCount / LangLiteralAt`
- 规则：`LangRegister / LangSetLineComment / LangSetBlockComment / LangGetLineComment / LangGetBlockStart / LangGetBlockEnd / LangSetFlags / LangGetFlags`
- 扩展名：`LangAddExtension / LangRemoveExtension / LangExtensionCount / LangExtensionAt`
- 颜色：`LangSetColor / LangGetColor / LangResetColor / LangApplyCurrent / LangNotifyChanged`
- 标识符：`LangIsIdentStart / LangIsIdentChar / LangSetWordChars / LangGetWordChars`
- 结构：`LangAddBracketPair / LangBracketPairCount / LangBracketPairAt / LangAddFoldStart / LangAddFoldEnd / LangFoldCount / LangFoldAt`

内置语言第一次被改写时宿主自动克隆一份，不影响原始定义；`LangSetColor` 的 token 编号 0~7 与 `LangTokenTypeName` 对应。

### 2. 文件操作 `QNP_File*`（46）+ `QNP_Clipboard*`（4）

- 判断：`FileExists / FileIsDir / FileSize / FileModifiedTime / FileCreateTime / FileDetectEncoding`
- 读写：`FileReadAllText / FileReadAllBytes / FileWriteAllText / FileWriteAllBytes / FileAppendText / FileReadTextEnc / FileWriteTextEnc / FileReadChunk / FileWriteChunk`
- 目录：`FileMakeDir / FileRemoveDir / FileListDir / FileExeDir / FileDataDir / FilePluginsDir / FileTempDir / FileHomeDir`
- 路径：`FileName / FileExt / FileDirName / FileJoin / FileNormalize / FileCopy / FileMove / FileDelete`
- 其它：`FileMakeBackup / FileHashCRC32 / FileHashBytesCRC32 / FileHashTextFNV / FileIniGet / FileIniSet / FileIniGetInt / FileIniSetInt / FileOpenDialog / FileSaveDialog / FileShellOpen / FileReveal`
- 监控：`FileWatchStart / FileWatchPoll / FileWatchStop`（按目录最后写入时间轮询，不需要线程）
- 剪贴板：`ClipboardGetText / ClipboardSetText / ClipboardGetFiles / ClipboardSetFiles`

### 3. 界面控件 `QNP_Ui*`（50）

- 容器与布局：`UiPanel / UiSetLayout / UiRelayout / UiGroup / UiSpacer / UiSeparator`
- 文本与输入：`UiLabel / UiEdit / UiTextEdit / UiPassword / UiSpin / UiSlider`
- 选择：`UiCheck / UiRadio / UiCombo / UiComboAdd / UiComboClear / UiComboCount / UiComboSelected / UiComboSetSelected`
- 列表与容器控件：`UiList / UiListAdd / UiListClear / UiListCount / UiListSelected / UiListSetSelected / UiTab / UiTabAdd / UiTabCurrent / UiTabSelect / UiTree / UiTreeAdd / UiTreeClear / UiTreeSelected`
- 状态与外观：`UiButton / UiToolButton / UiProgress / UiProgressSet / UiSetEnabled / UiSetVisible / UiSetText / UiGetText / UiSetFontSize / UiSetColors / UiInvalidate / UiThemeColor / UiDpiScale`
- 对话框：`UiMessageBox / UiPrompt / UiColorDialog`

`UiThemeColor`：0 背景、1 文字、2 边框、3 强调色、4 选中背景、其它返回次要文字色。
`UiTabAdd` 返回该页的面板句柄，子控件直接建在这个页上。

### 4. 窗口与停靠 `QNP_Win*`（50）

- 句柄：`WinMain / WinEditor / WinStatus / WinTabBar / WinFindChild / WinChildCount`
- 创建销毁：`WinCreate / WinCreateChild / WinDestroy / WinClose / WinIsAlive`
- 显示：`WinShow / WinHide / WinIsVisible / WinBringToFront / WinSendToBack / WinFlash / WinSetOpacity / WinSetTopMost / WinIsTopMost / WinSetResizable`
- 几何：`WinSetSize / WinGetSize / WinSetPos / WinGetPos / WinGetRect / WinCenter / WinSetMinTrack / WinSetMaxTrack`
- 外观：`WinSetTitle / WinGetTitle / WinSetDarkTitle / WinSetBgColor / WinInvalidate`
- 屏幕与 DPI：`WinGetDpi / WinScaleDpi / WinScreenWidth / WinScreenHeight / WinWorkArea / WinMonitorCount / WinMonitorRect`
- 消息与模态：`WinMessageBox / WinConfirm / WinPrompt / WinRunModal / WinEndModal / WinSubclass / WinUnsubclass / WinSetTimer / WinKillTimer`

`WinCreate` 建的是宿主自绘的顶层窗口（跟随主题背景色），`WinSubclass` 会把原窗口过程记在属性里，`WinUnsubclass` 还原。

### 5. 编辑器 `QNP_Ed*`（50）

- 全文：`EdTextLen / EdGetText / EdSetText / EdLineCount / EdLineLength / EdGetLine`
- 光标选区：`EdCaretLine / EdCaretPos / EdSetCaretPos / EdSelectionStart / EdSelectionEnd / EdSetSelection / EdSelectionText / EdSelectAll / EdSelectLine / EdSelectWord / EdClearSelection / EdWordAtCaret`
- 编辑：`EdInsertText / EdInsertAt / EdDeleteRange / EdReplaceRange / EdReplaceAll`
- 查找：`EdFind / EdCount`
- 撤销书签：`EdUndo / EdRedo / EdCanUndo / EdToggleBookmark / EdBookmarkCount / EdNextBookmark`
- 导航：`EdGotoLine / EdScrollCaret / EdLineFromPos / EdPosFromLine / EdLineColFromPos`
- 行处理：`EdIndent / EdToggleComment / EdCase / EdSortLines / EdJoinLines / EdTrimTrailing / EdFormat`
- 文档属性：`EdGetWordWrap / EdSetWordWrap / EdGetModified / EdSetModified / EdSetLanguage / EdSetFontSize / EdRefresh`

所有位置/长度都是 UTF-16 字符下标（与编辑器内部一致），不是字节偏移。

## 4.20.0 新增：宿主集成 31 个接口

插件照旧用 `Proc("名字")` 或 `qnp_api.h` 的模板取地址，不需要重编译宿主结构体。

### 6. 标签页 `QNP_Tab*`（7）

`TabCount / TabActive / TabSwitch(idx) / TabClose(idx) / TabRefresh / TabPath(idx, buf, cap) / TabIsModified(idx)`

`TabPath` 往缓冲区写当前路径，返回写入长度（0 表示未命名文档）；`TabClose` 关掉指定标签，`TabSwitch` 切到指定标签。

### 7. 控制台 `QNP_Con*`（10）

`ConOpen / ConClose / ConClear / ConIsOpen / ConRun(cmd) / ConRunIn(dir, cmd) / ConRunExe(exe, args) / ConSetSize(cols, rows) / ConRows / ConCols`

### 8. 工程 `QNP_Proj*`（8）

`ProjIsOpen / ProjRoot(buf, cap) / ProjOpen(path) / ProjOpenDialog / ProjClose / ProjVisible / ProjSetVisible(show) / ProjSearch(text)`

### 9. 宿主命令 `QNP_App*`（4）

`AppRunCommand(cmdId)` 直接执行任一 `IDM_*` 菜单命令（例如 `AppRunCommand(40175)` = 复制行），`AppFlash` 让主窗口闪一下引起注意，`AppDpi` 返回当前 DPI 缩放，`AppStatusText(part, text)` 改状态栏某一段的文字。

