// 转义工具插件：Unicode 转义、URL 编码、HTML 实体
#include "qnp_api.h"
#include <cwchar>

static bool IsHex(wchar_t c)
{
    return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F');
}

static int HexVal(wchar_t c)
{
    if (c >= L'0' && c <= L'9')
        return c - L'0';
    if (c >= L'a' && c <= L'f')
        return c - L'a' + 10;
    return c - L'A' + 10;
}

static std::wstring ToUnicodeEscape(const std::wstring &s)
{
    std::wstring out;
    for (wchar_t c : s)
    {
        if (c < 128)
        {
            out += c;
            continue;
        }
        wchar_t buf[8] = {};
        if (c >= 0xD800 && c <= 0xDBFF)
        {
            out += c; // 保留代理对，不拆
            continue;
        }
        swprintf(buf, 8, L"\\u%04X", static_cast<unsigned int>(c));
        out += buf;
    }
    return out;
}

static std::wstring FromUnicodeEscape(const std::wstring &s)
{
    std::wstring out;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] == L'\\' && i + 5 < s.size() && (s[i + 1] == L'u' || s[i + 1] == L'U'))
        {
            bool ok = true;
            for (size_t k = i + 2; k < i + 6; ++k)
                if (!IsHex(s[k]))
                {
                    ok = false;
                    break;
                }
            if (ok)
            {
                unsigned int v = 0;
                for (size_t k = i + 2; k < i + 6; ++k)
                    v = v * 16 + static_cast<unsigned int>(HexVal(s[k]));
                out += static_cast<wchar_t>(v);
                i += 5;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

static std::string UrlEncode(const std::string &in)
{
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    for (char ch : in)
    {
        const unsigned char c = static_cast<unsigned char>(ch);
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~')
            out += ch;
        else if (c == ' ')
            out += '+';
        else
        {
            out += '%';
            out += hex[(c >> 4) & 0xF];
            out += hex[c & 0xF];
        }
    }
    return out;
}

static std::string UrlDecode(const std::string &in)
{
    std::string out;
    for (size_t i = 0; i < in.size(); ++i)
    {
        if (in[i] == '%' && i + 2 < in.size() && IsHex(static_cast<wchar_t>(in[i + 1])) &&
            IsHex(static_cast<wchar_t>(in[i + 2])))
        {
            out += static_cast<char>(HexVal(static_cast<wchar_t>(in[i + 1])) * 16 +
                                     HexVal(static_cast<wchar_t>(in[i + 2])));
            i += 2;
        }
        else if (in[i] == '+')
            out += ' ';
        else
            out += in[i];
    }
    return out;
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;

    qnp.Menu(L"中文转 \\uXXXX 转义", [](void *)
    {
        bool sel = false;
        std::wstring s = QnpTarget(sel);
        qnp.Insert(ToUnicodeEscape(s).c_str());
    }, nullptr);

    qnp.Menu(L"\\uXXXX 转义还原成中文", [](void *)
    {
        bool sel = false;
        std::wstring s = QnpTarget(sel);
        qnp.Insert(FromUnicodeEscape(s).c_str());
    }, nullptr);

    qnp.Menu(L"URL 编码（空格变加号）", [](void *)
    {
        bool sel = false;
        std::wstring s = QnpTarget(sel);
        const std::string enc = UrlEncode(QnpWideToUtf8(s));
        qnp.Insert(QnpUtf8ToWide(enc).c_str());
    }, nullptr);

    qnp.Menu(L"URL 解码", [](void *)
    {
        bool sel = false;
        std::wstring s = QnpTarget(sel);
        const std::string dec = UrlDecode(QnpWideToUtf8(s));
        qnp.Insert(QnpUtf8ToWide(dec).c_str());
    }, nullptr);

    qnp.Menu(L"HTML 特殊字符转实体", [](void *)
    {
        bool sel = false;
        std::wstring s = QnpTarget(sel);
        std::wstring out;
        for (wchar_t c : s)
        {
            switch (c)
            {
            case L'&': out += L"&amp;"; break;
            case L'<': out += L"&lt;"; break;
            case L'>': out += L"&gt;"; break;
            case L'"': out += L"&quot;"; break;
            case L'\'': out += L"&#39;"; break;
            default: out += c;
            }
        }
        qnp.Insert(out.c_str());
    }, nullptr);
    return 1;
}
