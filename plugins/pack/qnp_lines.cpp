// 行处理插件：排序、去重、反转、去空行、加/去行号、缩进批量调整
#include "qnp_api.h"
#include <vector>
#include <algorithm>
#include <cwchar>

static void SplitLines(const std::wstring &s, std::vector<std::wstring> &out, bool &trailingNl)
{
    out.clear();
    size_t i = 0;
    while (i <= s.size())
    {
        size_t e = s.find(L'\n', i);
        if (e == std::wstring::npos)
            e = s.size();
        std::wstring line = s.substr(i, e - i);
        if (!line.empty() && line.back() == L'\r')
            line.pop_back();
        out.push_back(line);
        i = e + 1;
        if (e == s.size())
            break;
    }
    trailingNl = !s.empty() && s.back() == L'\n';
}

static std::wstring JoinLines(const std::vector<std::wstring> &lines, bool trailingNl)
{
    std::wstring out;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        out += lines[i];
        if (i + 1 < lines.size())
            out += L"\r\n";
    }
    if (trailingNl)
        out += L"\r\n";
    return out;
}

static void DoSort(bool desc)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    std::vector<std::wstring> lines;
    bool nl = false;
    SplitLines(s, lines, nl);
    std::stable_sort(lines.begin(), lines.end(), [desc](const std::wstring &a, const std::wstring &b)
    {
        const int r = _wcsicmp(a.c_str(), b.c_str());
        return desc ? r > 0 : r < 0;
    });
    QnpApply(JoinLines(lines, nl), sel);
}

static void OnSortAsc(void *) { DoSort(false); }
static void OnSortDesc(void *) { DoSort(true); }

static void OnDedupe(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    std::vector<std::wstring> lines;
    bool nl = false;
    SplitLines(s, lines, nl);
    std::vector<std::wstring> keep;
    for (const std::wstring &l : lines)
    {
        bool dup = false;
        for (const std::wstring &k : keep)
            if (k == l)
            {
                dup = true;
                break;
            }
        if (!dup)
            keep.push_back(l);
    }
    QnpApply(JoinLines(keep, nl), sel);
}

static void OnReverse(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    std::vector<std::wstring> lines;
    bool nl = false;
    SplitLines(s, lines, nl);
    std::reverse(lines.begin(), lines.end());
    QnpApply(JoinLines(lines, nl), sel);
}

static void OnDropEmpty(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    std::vector<std::wstring> lines;
    bool nl = false;
    SplitLines(s, lines, nl);
    std::vector<std::wstring> keep;
    for (const std::wstring &l : lines)
    {
        bool blank = true;
        for (wchar_t c : l)
            if (c != L' ' && c != L'\t')
            {
                blank = false;
                break;
            }
        if (!blank)
            keep.push_back(l);
    }
    QnpApply(JoinLines(keep, nl), sel);
}

static void OnNumber(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    std::vector<std::wstring> lines;
    bool nl = false;
    SplitLines(s, lines, nl);
    for (size_t i = 0; i < lines.size(); ++i)
    {
        wchar_t num[32] = {};
        _snwprintf_s(num, 32, _TRUNCATE, L"%3d  ", static_cast<int>(i + 1));
        lines[i] = std::wstring(num) + lines[i];
    }
    QnpApply(JoinLines(lines, nl), sel);
}

static void OnUnnumber(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    std::vector<std::wstring> lines;
    bool nl = false;
    SplitLines(s, lines, nl);
    for (std::wstring &l : lines)
    {
        size_t i = 0;
        while (i < l.size() && l[i] == L' ')
            ++i;
        size_t d = i;
        while (d < l.size() && l[d] >= L'0' && l[d] <= L'9')
            ++d;
        if (d > i)
        {
            size_t k = d;
            while (k < l.size() && (l[k] == L' ' || l[k] == L'\t'))
                ++k;
            if (k < l.size() && (l[k] == L'.' || l[k] == L'、' || l[k] == L')'))
            {
                ++k;
                while (k < l.size() && (l[k] == L' ' || l[k] == L'\t'))
                    ++k;
                l = l.substr(k);
            }
        }
    }
    QnpApply(JoinLines(lines, nl), sel);
}

static void OnIndent(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    std::vector<std::wstring> lines;
    bool nl = false;
    SplitLines(s, lines, nl);
    for (std::wstring &l : lines)
        if (!l.empty())
            l = L"    " + l;
    QnpApply(JoinLines(lines, nl), sel);
}

static void OnUnindent(void *)
{
    bool sel = false;
    std::wstring s = QnpTarget(sel);
    std::vector<std::wstring> lines;
    bool nl = false;
    SplitLines(s, lines, nl);
    for (std::wstring &l : lines)
    {
        if (l.rfind(L"    ", 0) == 0)
            l = l.substr(4);
        else if (!l.empty() && l[0] == L'\t')
            l = l.substr(1);
    }
    QnpApply(JoinLines(lines, nl), sel);
}

extern "C" __declspec(dllexport) int QNP_PluginInit()
{
    if (!QnpLoad())
        return 0;
    qnp.Menu(L"行排序（升序）", OnSortAsc, nullptr);
    qnp.Menu(L"行排序（降序）", OnSortDesc, nullptr);
    qnp.Menu(L"删除完全重复的行", OnDedupe, nullptr);
    qnp.Menu(L"反转行顺序", OnReverse, nullptr);
    qnp.Menu(L"删除空行", OnDropEmpty, nullptr);
    qnp.Menu(L"给每行加行号", OnNumber, nullptr);
    qnp.Menu(L"去掉行号前缀", OnUnnumber, nullptr);
    qnp.Menu(L"选中行整体缩进 4 空格", OnIndent, nullptr);
    qnp.Menu(L"选中行整体减少缩进", OnUnindent, nullptr);
    return 1;
}
