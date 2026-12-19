/*
   ▄████████  ▄██████▄     ▄████████  ▄█        ▄██████▄   ▄██████▄     ▄███████▄
  ███    ███ ███    ███   ███    ███ ███       ███    ███ ███    ███   ███    ███
  ███    █▀  ███    ███   ███    ███ ███       ███    ███ ███    ███   ███    ███
 ▄███▄▄▄     ███    ███  ▄███▄▄▄▄██▀ ███       ███    ███ ███    ███   ███    ███
▀▀███▀▀▀     ███    ███ ▀▀███▀▀▀▀▀   ███       ███    ███ ███    ███ ▀█████████▀
  ███        ███    ███ ▀███████████ ███       ███    ███ ███    ███   ███
  ███        ███    ███   ███    ███ ███▌    ▄ ███    ███ ███    ███   ███
  ███         ▀██████▀    ███    ███ █████▄▄██  ▀██████▀   ▀██████▀   ▄████▀

  Syntax highlighting definitions and a lightweight tokenizer.
  Maps file extensions to language definitions and tokenizes lines into
  typed spans (keywords, strings, comments, numbers, preprocessor, ...).
  Multi-line block states (block comments / triple-quoted strings) are
  tracked per line so any line can be tokenized independently.
*/

#pragma once
#include <windows.h>
#include <string>
#include <vector>

enum class TokType
{
    Default,
    Keyword,
    Type,
    Literal,
    String,
    Comment,
    Number,
    Preprocessor
};

// Block state inherited across line boundaries.
// LBS_RawString 及以上的值表示「未闭合的 C++ 原始字符串」，具体值 = 结束
// 标记（)delim"）在 tokenizer 内部登记表中的槽号，见 syntax.cpp。
enum LineBlockState : unsigned char
{
    LBS_None = 0,
    LBS_BlockComment,
    LBS_TripleDouble,
    LBS_TripleSingle,
    LBS_RawString       // + slot index
};

struct LanguageDef
{
    const wchar_t *id;        // internal id, e.g. "cpp"
    const wchar_t *display;   // display name, e.g. "C/C++"
    const wchar_t *const *keywords; // null-terminated
    const wchar_t *const *types;    // null-terminated
    const wchar_t *const *literals; // null-terminated (true/false/null/None...)
    const wchar_t *lineComment;     // nullptr if none, e.g. "//"
    const wchar_t *blockStart;      // nullptr if none, e.g. "/*"
    const wchar_t *blockEnd;        // nullptr if none, e.g. "*/"
    bool stringDouble;   // "..." string
    bool stringSingle;   // '...' string
    bool stringBacktick; // `...` string
    bool tripleString;   // """ ... """ / ''' ... ''' (Python, Rust)
    bool preprocessor;   // '#' first-non-space starts preprocessor line
};

struct LineToken
{
    TokType type;
    size_t start; // inclusive, in line coordinates
    size_t length;
};

// Find the language definition for a file path (by extension).
const LanguageDef *LanguageFromPath(const std::wstring &path);
const LanguageDef *LanguageById(const wchar_t *id);
int LanguageCount();
const LanguageDef *LanguageByIndex(int index);

// 插件注册语言（4.3.0）：字符串用逗号/换行分隔，flags 见下。
// bit0 双引号字符串，bit1 单引号，bit2 反引号，bit3 三引号，bit4 # 预处理行。
struct PluginLanguageSpec
{
    const wchar_t *id;
    const wchar_t *display;
    const wchar_t *extensions; // "foo,bar"
    const wchar_t *keywords;
    const wchar_t *types;
    const wchar_t *literals;
    const wchar_t *lineComment;
    const wchar_t *blockStart;
    const wchar_t *blockEnd;
    int flags;
};
bool LanguageRegisterPlugin(const PluginLanguageSpec &spec);

// Tokenize one logical line. stateIn is the block state at line start;
// stateOut receives the block state at line end. Line must NOT contain
// '\n' (the caller strips the newline). A trailing '\r' is allowed.
void TokenizeLine(const LanguageDef *lang, const std::wstring &line,
                  unsigned char stateIn, unsigned char &stateOut,
                  std::vector<LineToken> &tokens);

bool IsIdentifierStart(wchar_t c);
bool IsIdentifierChar(wchar_t c);

// 插件语言扩展（4.19.0）：运行时改写任意语言（内置语言首次改写时克隆一份，
// 之后一直用克隆的版本）。kind：0 关键字，1 类型，2 字面量。
LanguageDef *LangMutable(const wchar_t *id);
bool LangAddWord(const wchar_t *id, int kind, const wchar_t *word);
bool LangRemoveWord(const wchar_t *id, int kind, const wchar_t *word);
void LangClearWords(const wchar_t *id, int kind);
int LangWordCount(const wchar_t *id, int kind);
const wchar_t *LangWordAt(const wchar_t *id, int kind, int index);
bool LangSetLineComment(const wchar_t *id, const wchar_t *s);
bool LangSetBlockComment(const wchar_t *id, const wchar_t *open, const wchar_t *close);
bool LangSetFlags(const wchar_t *id, int flags);
int LangGetFlags(const wchar_t *id);
bool LangAddExtension(const wchar_t *id, const wchar_t *ext);
bool LangRemoveExtension(const wchar_t *id, const wchar_t *ext);
int LangExtensionCount(const wchar_t *id);
const wchar_t *LangExtensionAt(const wchar_t *id, int index);
bool LangTokenColor(const wchar_t *id, int tokType, COLORREF *out);
void LangSetColor(const wchar_t *id, int tokType, COLORREF c);
void LangResetColor(const wchar_t *id, int tokType);
const wchar_t *LangGuessFromText(const wchar_t *text);
