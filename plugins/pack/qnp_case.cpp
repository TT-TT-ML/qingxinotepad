// 大小写与命名风格插件
#include "qnp_api.h"
#include <cwctype>
#include <vector>

static void Apply(const std::wstring &s, bool sel)
{
    if (s.empty())
    {
        QnpMsg(L"没有可转换的文字。");
        return;
    }
    QnpApply(s, sel);
}

static void OnUpper(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    for (wchar_t &c : s)
        c = static_cast<wchar_t>(towupper(c));
    Apply(s, sel);
}

static void OnLower(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    for (wchar_t &c : s)
        c = static_cast<wchar_t>(towlower(c));
    Apply(s, sel);
}

static void OnToggle(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    for (wchar_t &c : s)
    {
        if (iswupper(c))
            c = static_cast<wchar_t>(towlower(c));
        else if (iswlower(c))
            c = static_cast<wchar_t>(towupper(c));
    }
    Apply(s, sel);
}

static void OnTitle(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    bool start = true;
    for (wchar_t &c : s)
    {
        if (iswalpha(c) || iswdigit(c))
        {
            c = start ? static_cast<wchar_t>(towupper(c)) : static_cast<wchar_t>(towlower(c));
            start = false;
        }
        else
            start = true;
    }
    Apply(s, sel);
}

static std::wstring JoinWords(const std::wstring &s, wchar_t sep, bool upperFirst)
{
    std::wstring out;
    bool cap = upperFirst;
    for (size_t i = 0; i < s.size(); ++i)
    {
        wchar_t c = s[i];
        if (iswspace(c) || c == L'_' || c == L'-' || c == L'\t')
        {
            if (!out.empty() && out.back() != sep)
                out += sep;
            cap = true;
            continue;
        }
        if (iswupper(c) && i > 0 && !out.empty() && out.back() != sep && iswlower(s[i - 1]))
        {
            out += sep;
            cap = true;
        }
        if (cap)
        {
            c = static_cast<wchar_t>(toupper(c));
            cap = false;
        }
        else
            c = static_cast<wchar_t>(tolower(c));
        out += c;
    }
    while (!out.empty() && out.back() == sep)
        out.pop_back();
    return out;
}

static void OnSnake(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    Apply(JoinWords(s, L'_', false), sel);
}

static void OnCamel(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    // 下划线风格 -> 首字母小写，其余单词首字母大写
    std::wstring t = JoinWords(s, L'_', false);
    std::wstring out;
    bool up = false;
    for (wchar_t c : t)
    {
        if (c == L'_')
        {
            up = true;
            continue;
        }
        out += up ? static_cast<wchar_t>(towupper(c)) : c;
        up = false;
    }
    Apply(out, sel);
}

static void OnTrimLines(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    std::wstring out;
    size_t i = 0;
    while (i <= s.size())
    {
        size_t e = s.find(L'\n', i);
        if (e == std::wstring::npos)
            e = s.size();
        std::wstring line = s.substr(i, e - i);
        while (!line.empty() && (line.back() == L' ' || line.back() == L'\t'))
            line.pop_back();
        out += line;
        if (e < s.size())
            out += L'\n';
        i = e + 1;
    }
    Apply(out, sel);
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;
    qnp.Menu(L"转大写", OnUpper, nullptr);
    qnp.Menu(L"转小写", OnLower, nullptr);
    qnp.Menu(L"反转大小写", OnToggle, nullptr);
    qnp.Menu(L"每个单词首字母大写", OnTitle, nullptr);
    qnp.Menu(L"改下划线命名 snake_case", OnSnake, nullptr);
    qnp.Menu(L"改驼峰命名 camelCase", OnCamel, nullptr);
    qnp.Menu(L"删除每行末尾空白", OnTrimLines, nullptr);
    return 1;
}
