// 插件 API —— 方向一：语言扩展（50 个）
// QNP_Lang* 系列：注册/查询语言，追加关键字、类型、字面量，改注释符、字符串
// 规则、扩展名、分词颜色、括号对、折叠标记、检测启发式等。
#include "plugin.h"
#include "syntax.h"
#include "codeeditor.h"
#include "menu.h"
#include "core/globals.h"

#include <windows.h>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace
{
struct LangExtra
{
    std::vector<std::pair<std::wstring, std::wstring>> brackets;
    std::vector<std::wstring> foldStart;
    std::vector<std::wstring> foldEnd;
    std::wstring wordChars;
};
std::map<std::wstring, LangExtra> g_extra;

LangExtra &Extra(const wchar_t *id)
{
    return g_extra[id ? id : L""];
}

int KindOf(int kind)
{
    return (kind < 0 || kind > 2) ? 0 : kind;
}
} // namespace

extern "C" __declspec(dllexport) int QNP_LangCount()
{
    return LanguageCount();
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangId(int index)
{
    return LanguageByIndex(index)->id;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangDisplay(int index)
{
    return LanguageByIndex(index)->display;
}

extern "C" __declspec(dllexport) int QNP_LangFind(const wchar_t *id)
{
    if (!id)
        return -1;
    const int n = LanguageCount();
    for (int i = 0; i < n; ++i)
        if (wcscmp(LanguageByIndex(i)->id, id) == 0)
            return i;
    return -1;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangFromPath(const wchar_t *path)
{
    return LanguageFromPath(path ? std::wstring(path) : std::wstring())->id;
}

extern "C" __declspec(dllexport) int QNP_LangRegister(const PluginLanguageSpec *spec)
{
    if (!spec)
        return 0;
    return LanguageRegisterPlugin(*spec) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_LangAddKeyword(const wchar_t *id, const wchar_t *word)
{
    if (!LangAddWord(id, 0, word))
        return 0;
    return LangWordCount(id, 0);
}

extern "C" __declspec(dllexport) int QNP_LangRemoveKeyword(const wchar_t *id, const wchar_t *word)
{
    LangRemoveWord(id, 0, word);
    return LangWordCount(id, 0);
}

extern "C" __declspec(dllexport) int QNP_LangKeywordCount(const wchar_t *id)
{
    return LangWordCount(id, 0);
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangKeywordAt(const wchar_t *id, int index)
{
    return LangWordAt(id, 0, index);
}

extern "C" __declspec(dllexport) void QNP_LangClearKeywords(const wchar_t *id)
{
    LangClearWords(id, 0);
}

extern "C" __declspec(dllexport) int QNP_LangAddType(const wchar_t *id, const wchar_t *word)
{
    LangAddWord(id, 1, word);
    return LangWordCount(id, 1);
}

extern "C" __declspec(dllexport) int QNP_LangRemoveType(const wchar_t *id, const wchar_t *word)
{
    LangRemoveWord(id, 1, word);
    return LangWordCount(id, 1);
}

extern "C" __declspec(dllexport) int QNP_LangTypeCount(const wchar_t *id)
{
    return LangWordCount(id, 1);
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangTypeAt(const wchar_t *id, int index)
{
    return LangWordAt(id, 1, index);
}

extern "C" __declspec(dllexport) int QNP_LangAddLiteral(const wchar_t *id, const wchar_t *word)
{
    LangAddWord(id, 2, word);
    return LangWordCount(id, 2);
}

extern "C" __declspec(dllexport) int QNP_LangRemoveLiteral(const wchar_t *id, const wchar_t *word)
{
    LangRemoveWord(id, 2, word);
    return LangWordCount(id, 2);
}

extern "C" __declspec(dllexport) int QNP_LangLiteralCount(const wchar_t *id)
{
    return LangWordCount(id, 2);
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangLiteralAt(const wchar_t *id, int index)
{
    return LangWordAt(id, 2, index);
}

extern "C" __declspec(dllexport) int QNP_LangSetLineComment(const wchar_t *id, const wchar_t *s)
{
    return LangSetLineComment(id, s) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_LangSetBlockComment(const wchar_t *id, const wchar_t *open, const wchar_t *close)
{
    return LangSetBlockComment(id, open, close) ? 1 : 0;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangGetLineComment(const wchar_t *id)
{
    return LanguageById(id)->lineComment;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangGetBlockStart(const wchar_t *id)
{
    return LanguageById(id)->blockStart;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangGetBlockEnd(const wchar_t *id)
{
    return LanguageById(id)->blockEnd;
}

extern "C" __declspec(dllexport) int QNP_LangSetFlags(const wchar_t *id, int flags)
{
    return LangSetFlags(id, flags) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_LangGetFlags(const wchar_t *id)
{
    return LangGetFlags(id);
}

extern "C" __declspec(dllexport) int QNP_LangAddExtension(const wchar_t *id, const wchar_t *ext)
{
    LangAddExtension(id, ext);
    return LangExtensionCount(id);
}

extern "C" __declspec(dllexport) int QNP_LangRemoveExtension(const wchar_t *id, const wchar_t *ext)
{
    LangRemoveExtension(id, ext);
    return LangExtensionCount(id);
}

extern "C" __declspec(dllexport) int QNP_LangExtensionCount(const wchar_t *id)
{
    return LangExtensionCount(id);
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangExtensionAt(const wchar_t *id, int index)
{
    return LangExtensionAt(id, index);
}

extern "C" __declspec(dllexport) int QNP_LangSetColor(const wchar_t *id, int tokType, unsigned int rgb)
{
    if (!id || tokType < 0 || tokType > 7)
        return 0;
    LangSetColor(id, tokType, RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF));
    return 1;
}

extern "C" __declspec(dllexport) unsigned int QNP_LangGetColor(const wchar_t *id, int tokType)
{
    COLORREF c = 0;
    if (!LangTokenColor(id, tokType, &c))
        return 0xFFFFFFFFu;
    return (static_cast<unsigned int>(GetRValue(c)) << 16) |
           (static_cast<unsigned int>(GetGValue(c)) << 8) |
           static_cast<unsigned int>(GetBValue(c));
}

extern "C" __declspec(dllexport) void QNP_LangResetColor(const wchar_t *id, int tokType)
{
    LangResetColor(id, tokType);
}

extern "C" __declspec(dllexport) int QNP_LangApplyCurrent(const wchar_t *id)
{
    if (!g_hwndEditor)
        return 0;
    CE_SetLanguage(g_hwndEditor, LanguageById(id));
    CE_Refresh(g_hwndEditor);
    return 1;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangCurrent(wchar_t *buf, int cap)
{
    if (!buf || cap <= 1)
        return nullptr;
    const LanguageDef *d = LanguageFromPath(g_state.filePath);
    const int n = (cap - 1 < static_cast<int>(wcslen(d->id))) ? cap - 1 : static_cast<int>(wcslen(d->id));
    memcpy(buf, d->id, static_cast<size_t>(n) * sizeof(wchar_t));
    buf[n] = 0;
    return buf;
}

extern "C" __declspec(dllexport) int QNP_LangTokenize(const wchar_t *text, int stateIn,
                                                     int *types, int *starts, int *lens, int cap)
{
    if (!text || !types || !starts || !lens || cap <= 0)
        return 0;
    std::wstring line(text);
    unsigned char out = 0;
    std::vector<LineToken> tok;
    TokenizeLine(LanguageFromPath(g_state.filePath), line, static_cast<unsigned char>(stateIn), out, tok);
    const int n = (cap < static_cast<int>(tok.size())) ? cap : static_cast<int>(tok.size());
    for (int i = 0; i < n; ++i)
    {
        types[i] = static_cast<int>(tok[static_cast<size_t>(i)].type);
        starts[i] = static_cast<int>(tok[static_cast<size_t>(i)].start);
        lens[i] = static_cast<int>(tok[static_cast<size_t>(i)].length);
    }
    return n;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangTokenTypeName(int type)
{
    static const wchar_t *names[] = {L"default", L"keyword", L"type", L"literal",
                                     L"string", L"comment", L"number", L"preprocessor"};
    if (type < 0 || type > 7)
        return L"default";
    return names[type];
}

extern "C" __declspec(dllexport) int QNP_LangIsIdentStart(wchar_t ch)
{
    return IsIdentifierStart(ch) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_LangIsIdentChar(wchar_t ch)
{
    return IsIdentifierChar(ch) ? 1 : 0;
}

extern "C" __declspec(dllexport) int QNP_LangAddBracketPair(const wchar_t *id, const wchar_t *open, const wchar_t *close)
{
    if (!id || !open || !*open || !close)
        return 0;
    LangExtra &ex = Extra(id);
    for (size_t i = 0; i < ex.brackets.size(); ++i)
        if (ex.brackets[i].first == open)
        {
            ex.brackets[i].second = close;
            return static_cast<int>(ex.brackets.size());
        }
    ex.brackets.push_back(std::make_pair(std::wstring(open), std::wstring(close)));
    return static_cast<int>(ex.brackets.size());
}

extern "C" __declspec(dllexport) int QNP_LangBracketPairCount(const wchar_t *id)
{
    return static_cast<int>(Extra(id).brackets.size());
}

extern "C" __declspec(dllexport) int QNP_LangBracketPairAt(const wchar_t *id, int index,
                                                           wchar_t *openBuf, int openCap,
                                                           wchar_t *closeBuf, int closeCap)
{
    LangExtra &ex = Extra(id);
    if (index < 0 || index >= static_cast<int>(ex.brackets.size()) || !openBuf || !closeBuf)
        return 0;
    const std::pair<std::wstring, std::wstring> &p = ex.brackets[static_cast<size_t>(index)];
    const int on = (openCap - 1 < static_cast<int>(p.first.size())) ? openCap - 1 : static_cast<int>(p.first.size());
    const int cn = (closeCap - 1 < static_cast<int>(p.second.size())) ? closeCap - 1 : static_cast<int>(p.second.size());
    if (on > 0)
        memcpy(openBuf, p.first.c_str(), static_cast<size_t>(on) * sizeof(wchar_t));
    openBuf[on > 0 ? on : 0] = 0;
    if (cn > 0)
        memcpy(closeBuf, p.second.c_str(), static_cast<size_t>(cn) * sizeof(wchar_t));
    closeBuf[cn > 0 ? cn : 0] = 0;
    return 1;
}

extern "C" __declspec(dllexport) int QNP_LangAddFoldStart(const wchar_t *id, const wchar_t *token)
{
    if (!id || !token || !*token)
        return 0;
    Extra(id).foldStart.push_back(token);
    return static_cast<int>(Extra(id).foldStart.size());
}

extern "C" __declspec(dllexport) int QNP_LangAddFoldEnd(const wchar_t *id, const wchar_t *token)
{
    if (!id || !token || !*token)
        return 0;
    Extra(id).foldEnd.push_back(token);
    return static_cast<int>(Extra(id).foldEnd.size());
}

extern "C" __declspec(dllexport) int QNP_LangFoldCount(const wchar_t *id, int which)
{
    LangExtra &ex = Extra(id);
    return which == 0 ? static_cast<int>(ex.foldStart.size()) : static_cast<int>(ex.foldEnd.size());
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangFoldAt(const wchar_t *id, int which, int index)
{
    LangExtra &ex = Extra(id);
    if (index < 0)
        return nullptr;
    if (which == 0)
        return index < static_cast<int>(ex.foldStart.size()) ? ex.foldStart[static_cast<size_t>(index)].c_str() : nullptr;
    return index < static_cast<int>(ex.foldEnd.size()) ? ex.foldEnd[static_cast<size_t>(index)].c_str() : nullptr;
}

extern "C" __declspec(dllexport) int QNP_LangSetWordChars(const wchar_t *id, const wchar_t *extra)
{
    if (!id)
        return 0;
    Extra(id).wordChars = extra ? extra : L"";
    return static_cast<int>(Extra(id).wordChars.size());
}

extern "C" __declspec(dllexport) int QNP_LangGetWordChars(const wchar_t *id, wchar_t *buf, int cap)
{
    const std::wstring &s = Extra(id).wordChars;
    if (!buf || cap <= 0)
        return 0;
    const int n = (cap - 1 < static_cast<int>(s.size())) ? cap - 1 : static_cast<int>(s.size());
    if (n > 0)
        memcpy(buf, s.c_str(), static_cast<size_t>(n) * sizeof(wchar_t));
    buf[n > 0 ? n : 0] = 0;
    return n;
}

extern "C" __declspec(dllexport) const wchar_t *QNP_LangDetect(const wchar_t *text)
{
    return LangGuessFromText(text);
}

extern "C" __declspec(dllexport) void QNP_LangNotifyChanged()
{
    if (g_hwndEditor)
        CE_Refresh(g_hwndEditor);
    UpdateLanguageMenu();
}
