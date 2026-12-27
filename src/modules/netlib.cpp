#include "netlib.h"

#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>

namespace
{

struct UrlParts
{
    bool https = false;
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = 0;
};

bool CrackUrl(const std::wstring &url, UrlParts &p)
{
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    uc.dwHostNameLength = static_cast<DWORD>(-1);
    uc.dwUrlPathLength = static_cast<DWORD>(-1);
    uc.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc))
        return false;
    // CrackUrl 成功但个别字段仍可能为空（例如只有主机名的 URL），直接 assign 会崩
    if (!uc.lpszHostName || uc.dwHostNameLength == 0)
        return false;
    p.host.assign(uc.lpszHostName, uc.dwHostNameLength);
    if (uc.lpszUrlPath)
        p.path.assign(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.lpszExtraInfo && uc.dwExtraInfoLength)
        p.path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    p.https = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    p.port = uc.nPort;
    return !p.host.empty();
}

HINTERNET OpenSession(DWORD timeoutMs)
{
    HINTERNET session = WinHttpOpen(L"QingxiNotepad-LibBrowser/1.0",
                                    WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
        session = WinHttpOpen(L"QingxiNotepad-LibBrowser/1.0",
                              WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session)
        WinHttpSetTimeouts(session, 6000, 6000, timeoutMs ? timeoutMs : 20000,
                           timeoutMs ? timeoutMs : 20000);
    return session;
}

HINTERNET SendGet(HINTERNET session, const UrlParts &p, DWORD timeoutMs)
{
    HINTERNET conn = WinHttpConnect(session, p.host.c_str(), p.port, 0);
    if (!conn)
        return nullptr;

    DWORD flags = p.https ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET req = WinHttpOpenRequest(conn, L"GET", p.path.c_str(), nullptr,
                                       WINHTTP_NO_REFERER, nullptr, flags);
    if (!req)
    {
        WinHttpCloseHandle(conn);
        return nullptr;
    }

    DWORD redirects = 10;
    WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));
    WinHttpSetTimeouts(req, 6000, 6000, timeoutMs, timeoutMs);

    // No Accept-Encoding: WinHTTP does not decode gzip bodies, so asking for
    // compressed content would hand us bytes we cannot parse.
    WinHttpAddRequestHeaders(req, L"User-Agent: QingxiNotepad-LibBrowser/1.0\r\n", static_cast<DWORD>(-1),
                             WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

    // The connection handle is owned by the request handle chain.
    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0))
    {
        WinHttpCloseHandle(req);
        WinHttpCloseHandle(conn);
        return nullptr;
    }
    if (!WinHttpReceiveResponse(req, nullptr))
    {
        WinHttpCloseHandle(req);
        WinHttpCloseHandle(conn);
        return nullptr;
    }
    return req; // caller closes req then conn
}

void CloseChain(HINTERNET req, HINTERNET session)
{
    WinHttpCloseHandle(req);
    WinHttpCloseHandle(session);
}

std::wstring ErrorText(const wchar_t *stage)
{
    DWORD code = GetLastError();
    std::wstring s = stage;
    s += L"（错误码 ";
    s += std::to_wstring(code);
    s += L"）";
    return s;
}

} // namespace

bool NetGetString(const std::wstring &url, std::string &out, std::wstring &err, DWORD timeoutMs)
{
    out.clear();
    UrlParts p;
    if (!CrackUrl(url, p))
    {
        err = L"网址无效";
        return false;
    }
    HINTERNET session = OpenSession(timeoutMs);
    if (!session)
    {
        err = L"无法初始化网络会话";
        return false;
    }
    HINTERNET req = SendGet(session, p, timeoutMs);
    if (!req)
    {
        err = ErrorText(L"连接失败");
        WinHttpCloseHandle(session);
        return false;
    }

    DWORD status = 0;
    {
        DWORD size = sizeof(status);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX))
        {
            if (status >= 400)
            {
                CloseChain(req, session);
                err = L"服务器返回 HTTP " + std::to_wstring(status);
                return false;
            }
        }
    }

    std::string body;
    for (;;)
    {
        DWORD chunk = 0;
        if (!WinHttpQueryDataAvailable(req, &chunk))
            break;
        if (chunk == 0)
            break;
        std::vector<char> buf(chunk + 1);
        DWORD read = 0;
        if (!WinHttpReadData(req, buf.data(), chunk, &read))
            break;
        body.append(buf.data(), read);
    }

    CloseChain(req, session);

    if (body.empty())
    {
        err = L"服务器没有返回内容";
        return false;
    }
    out.swap(body);
    return true;
}

bool NetDownloadFile(const std::wstring &url, const std::wstring &path, std::wstring &err,
                     NetProgressFn progress, void *ctx, DWORD timeoutMs)
{
    UrlParts p;
    if (!CrackUrl(url, p))
    {
        err = L"网址无效";
        return false;
    }
    HINTERNET session = OpenSession(timeoutMs);
    if (!session)
    {
        err = L"无法初始化网络会话";
        return false;
    }
    HINTERNET req = SendGet(session, p, timeoutMs ? timeoutMs : 60000);
    if (!req)
    {
        err = ErrorText(L"连接失败");
        WinHttpCloseHandle(session);
        return false;
    }

    // A 404 page would otherwise be saved as if it were the real archive.
    DWORD status = 0;
    {
        DWORD size = sizeof(status);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) &&
            status >= 400)
        {
            CloseChain(req, session);
            err = L"服务器返回 HTTP " + std::to_wstring(status);
            return false;
        }
    }

    unsigned long long total = 0;
    {
        wchar_t lenBuf[64] = {};
        DWORD lenSize = sizeof(lenBuf) - sizeof(wchar_t);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH,
                                WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenSize,
                                WINHTTP_NO_HEADER_INDEX))
        {
            total = static_cast<unsigned long long>(_wtoi64(lenBuf));
        }
    }

    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        err = L"无法写入文件";
        CloseChain(req, session);
        return false;
    }

    unsigned long long got = 0;
    bool ok = true;
    for (;;)
    {
        DWORD chunk = 0;
        if (!WinHttpQueryDataAvailable(req, &chunk) || chunk == 0)
            break;
        std::vector<char> buf(chunk);
        DWORD read = 0;
        if (!WinHttpReadData(req, buf.data(), chunk, &read) || read == 0)
        {
            ok = false;
            break;
        }
        DWORD written = 0;
        if (!WriteFile(hFile, buf.data(), read, &written, nullptr) || written != read)
        {
            ok = false;
            err = L"写入文件失败";
            break;
        }
        got += read;
        if (progress)
            progress(ctx, got, total);
    }
    CloseHandle(hFile);
    CloseChain(req, session);

    if (!ok)
    {
        DeleteFileW(path.c_str());
        if (err.empty())
            err = L"下载中断";
        return false;
    }
    if (got == 0)
    {
        DeleteFileW(path.c_str());
        err = L"服务器返回了空文件";
        return false;
    }
    return true;
}

long NetLatency(const std::wstring &url, DWORD timeoutMs)
{
    UrlParts p;
    if (!CrackUrl(url, p))
        return -1;
    HINTERNET session = OpenSession(timeoutMs);
    if (!session)
        return -1;

    const ULONGLONG begin = GetTickCount64();
    HINTERNET conn = WinHttpConnect(session, p.host.c_str(), p.port, 0);
    HINTERNET req = WinHttpOpenRequest(
        conn,
        L"GET", p.path.c_str(), nullptr, WINHTTP_NO_REFERER, nullptr,
        p.https ? WINHTTP_FLAG_SECURE : 0);
    if (!req)
    {
        if (conn)
            WinHttpCloseHandle(conn); // 否则每次测速都漏一个连接句柄
        WinHttpCloseHandle(session);
        return -1;
    }
    WinHttpSetTimeouts(req, 4000, 4000, timeoutMs, timeoutMs);
    long ms = -1;
    if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(req, nullptr))
    {
        ms = static_cast<long>(GetTickCount64() - begin);
    }
    CloseChain(req, session);
    return ms;
}

// 拉前 probeBytes 字节量一下这条镜像有多快。Range 不生效时（服务器回 200 全量）
// 也只读这么多就断开，不会把整个包拉下来。
double NetProbeSpeed(const std::wstring &url, int &status, DWORD probeBytes, DWORD timeoutMs)
{
    status = 0;
    UrlParts p;
    if (!CrackUrl(url, p))
        return 0;
    HINTERNET session = OpenSession(timeoutMs + 3000);
    if (!session)
        return 0;

    HINTERNET conn = WinHttpConnect(session, p.host.c_str(), p.port, 0);
    if (!conn)
    {
        WinHttpCloseHandle(session);
        return 0;
    }
    HINTERNET req = WinHttpOpenRequest(conn, L"GET", p.path.c_str(), nullptr, WINHTTP_NO_REFERER, nullptr,
                                       p.https ? WINHTTP_FLAG_SECURE : 0);
    if (!req)
    {
        WinHttpCloseHandle(conn);
        WinHttpCloseHandle(session);
        return 0;
    }
    DWORD redirects = 10;
    WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));
    WinHttpSetTimeouts(req, 5000, 5000, timeoutMs, timeoutMs);
    wchar_t range[64];
    swprintf_s(range, L"Range: bytes=0-%lu\r\n", probeBytes ? probeBytes - 1 : 0);
    WinHttpAddRequestHeaders(req, range, static_cast<DWORD>(-1),
                             WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

    double speed = 0;
    if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(req, nullptr))
    {
        DWORD code = 0;
        DWORD size = sizeof(code);
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX))
            status = static_cast<int>(code);
        if (status == 200 || status == 206)
        {
            const ULONGLONG begin = GetTickCount64();
            unsigned long long got = 0;
            while (got < probeBytes)
            {
                DWORD chunk = 0;
                if (!WinHttpQueryDataAvailable(req, &chunk) || chunk == 0)
                    break;
                std::vector<char> buf(chunk);
                DWORD read = 0;
                if (!WinHttpReadData(req, buf.data(), chunk, &read) || read == 0)
                    break;
                got += read;
                // 单请求超过时限就收手，别让一条死镜像拖住整个列表
                if (GetTickCount64() - begin > timeoutMs)
                    break;
            }
            const ULONGLONG spent = GetTickCount64() - begin;
            if (got > 0)
                speed = static_cast<double>(got) * 1000.0 /
                        static_cast<double>(spent ? spent : 1);
        }
    }
    CloseChain(req, session);
    return speed;
}

unsigned long long NetContentLength(const std::wstring &url, DWORD timeoutMs)
{
    UrlParts p;
    if (!CrackUrl(url, p))
        return 0;

    unsigned long long len = 0;
    // 先 HEAD：省流量。CDN 对 HEAD 不给 Content-Length 时再退回 Range GET 读
    // Content-Range 里的总长（"bytes 0-0/12345678"）。
    for (int pass = 0; pass < 2 && len == 0; ++pass)
    {
        HINTERNET session = OpenSession(timeoutMs);
        if (!session)
            return 0;
        HINTERNET conn = WinHttpConnect(session, p.host.c_str(), p.port, 0);
        HINTERNET req = conn ? WinHttpOpenRequest(conn, pass == 0 ? L"HEAD" : L"GET", p.path.c_str(),
                                                  nullptr, WINHTTP_NO_REFERER, nullptr,
                                                  p.https ? WINHTTP_FLAG_SECURE : 0)
                             : nullptr;
        if (!req)
        {
            if (conn)
                WinHttpCloseHandle(conn);
            WinHttpCloseHandle(session);
            continue;
        }
        DWORD redirects = 10;
        WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));
        WinHttpSetTimeouts(req, 6000, 6000, timeoutMs, timeoutMs);
        if (pass == 1)
            WinHttpAddRequestHeaders(req, L"Range: bytes=0-0\r\n", static_cast<DWORD>(-1),
                                     WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
        if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(req, nullptr))
        {
            DWORD code = 0;
            DWORD size = sizeof(code);
            if (WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX) &&
                (code == 200 || code == 206))
            {
                wchar_t buf[128] = {};
                DWORD n = sizeof(buf) - sizeof(wchar_t);
                if (pass == 0 &&
                    WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, buf,
                                        &n, WINHTTP_NO_HEADER_INDEX))
                    len = static_cast<unsigned long long>(_wtoi64(buf));
                if (len == 0)
                {
                    n = sizeof(buf) - sizeof(wchar_t);
                    buf[0] = 0;
                    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX,
                                            buf, &n, WINHTTP_NO_HEADER_INDEX))
                    {
                        // bytes 0-0/1234 —— 取斜杠后面的总长
                        const wchar_t *slash = wcsrchr(buf, L'/');
                        if (slash && slash[1] >= L'0' && slash[1] <= L'9')
                            len = static_cast<unsigned long long>(_wtoi64(slash + 1));
                    }
                }
            }
        }
        WinHttpCloseHandle(req);
        if (conn)
            WinHttpCloseHandle(conn);
        WinHttpCloseHandle(session);
    }
    return len;
}

DWORD NetReadLocalFile(const std::wstring &path, std::string &out)
{
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return GetLastError();
    DWORD size = 0;
    DWORD lo = GetFileSize(h, &size);
    CloseHandle(h);
    if (lo == INVALID_FILE_SIZE && GetLastError() != 0)
        return GetLastError();

    h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return GetLastError();
    std::string buf;
    buf.resize(lo);
    std::size_t done = 0;
    while (done < buf.size())
    {
        DWORD want = static_cast<DWORD>(buf.size() - done);
        DWORD got = 0;
        if (!ReadFile(h, buf.data() + done, want, &got, nullptr) || got == 0)
            break;
        done += got;
    }
    CloseHandle(h);
    buf.resize(done);
    out.swap(buf);
    return 0;
}
