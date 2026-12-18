// JSON 工具插件：格式化、压缩、简单校验
#include "qnp_api.h"
#include <cwctype>

static bool FormatJson(const std::wstring &in, int indent, std::wstring &out)
{
    out.clear();
    size_t i = 0;
    bool inStr = false;
    int depth = 0;
    auto newline = [&](int d)
    {
        out += L"\r\n";
        for (int k = 0; k < d * indent; ++k)
            out += L' ';
    };
    while (i < in.size())
    {
        wchar_t c = in[i];
        if (inStr)
        {
            out += c;
            if (c == L'\\' && i + 1 < in.size())
            {
                out += in[i + 1];
                i += 2;
                continue;
            }
            if (c == L'"')
                inStr = false;
            ++i;
            continue;
        }
        if (c == L'"')
        {
            inStr = true;
            out += c;
            ++i;
            continue;
        }
        if (c == L'{' || c == L'[')
        {
            out += c;
            ++depth;
            size_t j = i + 1;
            while (j < in.size() && iswspace(in[j]))
                ++j;
            if (j < in.size() && (in[j] == L'}' || in[j] == L']'))
            {
                i = j;
                continue;
            }
            newline(depth);
            ++i;
            continue;
        }
        if (c == L'}' || c == L']')
        {
            --depth;
            if (depth < 0)
                return false;
            newline(depth);
            out += c;
            ++i;
            continue;
        }
        if (c == L',')
        {
            out += c;
            newline(depth);
            ++i;
            continue;
        }
        if (c == L':')
        {
            out += L": ";
            ++i;
            continue;
        }
        if (iswspace(c))
        {
            ++i;
            continue;
        }
        out += c;
        ++i;
    }
    return !inStr && depth == 0;
}

static bool MinifyJson(const std::wstring &in, std::wstring &out)
{
    out.clear();
    bool inStr = false;
    for (size_t i = 0; i < in.size(); ++i)
    {
        wchar_t c = in[i];
        if (inStr)
        {
            out += c;
            if (c == L'\\' && i + 1 < in.size())
            {
                out += in[i + 1];
                ++i;
            }
            else if (c == L'"')
                inStr = false;
            continue;
        }
        if (c == L'"')
        {
            inStr = true;
            out += c;
            continue;
        }
        if (iswspace(c))
            continue;
        out += c;
    }
    return !inStr;
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;

    qnp.Menu(L"JSON 格式化（2 空格缩进）", [](void *)
    {
        bool sel = false;
        std::wstring s = QnpTarget(sel);
        std::wstring out;
        if (!FormatJson(s, 2, out))
        {
            QnpMsg(L"这段文字不是合法 JSON。");
            return;
        }
        QnpApply(out, sel);
    }, nullptr);

    qnp.Menu(L"JSON 压缩成一行", [](void *)
    {
        bool sel = false;
        std::wstring s = QnpTarget(sel);
        std::wstring out;
        if (!MinifyJson(s, out))
        {
            QnpMsg(L"这段文字不是合法 JSON。");
            return;
        }
        QnpApply(out, sel);
    }, nullptr);

    qnp.Menu(L"JSON 检查括号/引号是否配对", [](void *)
    {
        bool sel = false;
        std::wstring s = QnpTarget(sel);
        std::wstring out;
        if (FormatJson(s, 2, out))
            QnpMsg(L"看起来是合法 JSON。");
        else
            QnpMsg(L"发现未闭合的引号或括号。");
    }, nullptr);
    return 1;
}
