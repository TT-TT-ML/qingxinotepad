// Base64 编解码插件（按 UTF-8 处理中文）
#include "qnp_api.h"
#include <string>

static std::string B64Encode(const std::string &in)
{
    static const char *tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3)
    {
        const unsigned int v = (static_cast<unsigned char>(in[i]) << 16) |
                               (static_cast<unsigned char>(in[i + 1]) << 8) |
                               static_cast<unsigned char>(in[i + 2]);
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += tbl[(v >> 6) & 63];
        out += tbl[v & 63];
    }
    if (i < in.size())
    {
        const unsigned int v = static_cast<unsigned char>(in[i]) << 16 |
                               (i + 1 < in.size() ? static_cast<unsigned char>(in[i + 1]) << 8 : 0);
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += (i + 1 < in.size()) ? tbl[(v >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

static std::string B64Decode(const std::string &in)
{
    std::string out;
    int val = 0;
    int bits = 0;
    for (char ch : in)
    {
        int d = -1;
        if (ch >= 'A' && ch <= 'Z')
            d = ch - 'A';
        else if (ch >= 'a' && ch <= 'z')
            d = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9')
            d = ch - '0' + 52;
        else if (ch == '+')
            d = 62;
        else if (ch == '/')
            d = 63;
        else if (ch == '=')
            continue;
        else
            continue; // 忽略换行等空白
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            out += static_cast<char>((val >> bits) & 0xFF);
        }
    }
    return out;
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;

    qnp.Menu(L"Base64 编码（UTF-8）", [](void *)
    {
        bool sel = false;
        std::wstring s = QnpTarget(sel);
        if (s.empty())
        {
            QnpMsg(L"没有可编码的文字。");
            return;
        }
        const std::string bytes = QnpWideToUtf8(s);
        const std::string enc = B64Encode(bytes);
        qnp.Insert(QnpUtf8ToWide(enc).c_str());
    }, nullptr);

    qnp.Menu(L"Base64 解码（UTF-8）", [](void *)
    {
        bool sel = false;
        std::wstring s = QnpTarget(sel);
        if (s.empty())
        {
            QnpMsg(L"没有可解码的文字。");
            return;
        }
        const std::string bytes = B64Decode(QnpWideToUtf8(s));
        const std::wstring w = QnpUtf8ToWide(bytes);
        if (w.empty())
        {
            QnpMsg(L"不是有效的 Base64 文本。");
            return;
        }
        qnp.Insert(w.c_str());
    }, nullptr);
    return 1;
}
