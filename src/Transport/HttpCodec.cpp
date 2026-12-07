#include <CloverOneBot11/Crypto/Codec.hpp>
#include <CloverOneBot11/Transport/HttpCodec.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <functional>
#include <string>

namespace CloverOneBot11::Transport {
namespace {

    constexpr std::size_t kMaxHeaderBytes = 64U * 1024U;
    constexpr std::size_t kMaxBodyBytes   = 32U * 1024U * 1024U;

    [[nodiscard]] auto trim(std::string_view sv) noexcept -> std::string_view {
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) {
            sv.remove_prefix(1);
        }
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) {
            sv.remove_suffix(1);
        }
        return sv;
    }

    [[nodiscard]] bool iequalsContains(const std::string_view haystack, const std::string_view needle) noexcept {
        if (needle.empty() || haystack.size() < needle.size()) {
            return false;
        }
        auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
        return it != haystack.end();
    }

    bool recvUntilCondition(TcpSocket&                   socket,
                            std::string&                 buf,
                            const int                    timeoutMs,
                            const std::size_t            maxAllowed,
                            const std::function<bool()>& done) {
        char chunk[8192];
        while (!done()) {
            if (buf.size() > maxAllowed) {
                return false;
            }
            const auto n = socket.recvSome(chunk, sizeof(chunk), timeoutMs);
            if (n <= 0) {
                return false;
            }
            buf.append(chunk, static_cast<std::size_t>(n));
        }
        return true;
    }

    bool readBodyBytes(TcpSocket&       socket,
                       std::string&     carryBuffer,
                       const HeaderMap& headers,
                       std::string&     outBody,
                       const int        timeoutMs) {
        if (const auto teIt = headers.find("Transfer-Encoding");
            teIt != headers.end() && iequalsContains(teIt->second, "chunked")) {
            outBody.clear();
            for (;;) {
                std::size_t crlfPos = std::string::npos;
                if (!recvUntilCondition(socket, carryBuffer, timeoutMs, kMaxBodyBytes, [&] {
                        crlfPos = carryBuffer.find("\r\n");
                        return crlfPos != std::string::npos;
                    })) {
                    return false;
                }
                std::string_view sizeLine{carryBuffer.data(), crlfPos};
                if (const auto semi = sizeLine.find(';'); semi != std::string_view::npos) {
                    sizeLine = sizeLine.substr(0, semi);
                }
                sizeLine             = trim(sizeLine);
                std::size_t chunkLen = 0;
                const auto [ptr, ec] =
                        std::from_chars(sizeLine.data(), sizeLine.data() + sizeLine.size(), chunkLen, 16);
                if (ec != std::errc{}) {
                    return false;
                }
                carryBuffer.erase(0, crlfPos + 2U);

                if (chunkLen == 0) {
                    if (!recvUntilCondition(socket, carryBuffer, timeoutMs, kMaxBodyBytes, [&] {
                            return carryBuffer.size() >= 2U;
                        })) {
                        return false;
                    }
                    if (carryBuffer.starts_with("\r\n")) {
                        carryBuffer.erase(0, 2U);
                    }
                    return true;
                }

                if (outBody.size() + chunkLen > kMaxBodyBytes) {
                    return false;
                }
                if (!recvUntilCondition(socket, carryBuffer, timeoutMs, kMaxBodyBytes, [&] {
                        return carryBuffer.size() >= chunkLen + 2U;
                    })) {
                    return false;
                }
                outBody.append(carryBuffer.data(), chunkLen);
                carryBuffer.erase(0, chunkLen + 2U);
            }
        }

        const auto clIt = headers.find("Content-Length");
        if (clIt == headers.end()) {
            outBody.clear();
            return true;
        }

        const auto  clSv       = trim(clIt->second);
        std::size_t contentLen = 0;
        const auto [ptr, ec]   = std::from_chars(clSv.data(), clSv.data() + clSv.size(), contentLen);
        if (ec != std::errc{} || contentLen > kMaxBodyBytes) {
            return false;
        }
        if (contentLen == 0) {
            outBody.clear();
            return true;
        }

        if (!recvUntilCondition(
                    socket, carryBuffer, timeoutMs, kMaxBodyBytes, [&] { return carryBuffer.size() >= contentLen; })) {
            return false;
        }
        outBody.assign(carryBuffer.data(), contentLen);
        carryBuffer.erase(0, contentLen);
        return true;
    }

    void parseHeadersBlock(std::string_view headerLines, HeaderMap& headers) {
        while (!headerLines.empty()) {
            const auto eol  = headerLines.find("\r\n");
            const auto line = (eol == std::string_view::npos) ? headerLines : headerLines.substr(0, eol);
            headerLines     = (eol == std::string_view::npos) ? std::string_view{} : headerLines.substr(eol + 2U);
            if (line.empty()) {
                continue;
            }
            const auto colon = line.find(':');
            if (colon == std::string_view::npos || colon == 0) {
                continue;
            }
            const auto name            = trim(line.substr(0, colon));
            const auto val             = trim(line.substr(colon + 1U));
            headers[std::string{name}] = std::string{val};
        }
    }

} // namespace

bool AsciiCaseInsensitiveLess::operator()(const std::string_view a, const std::string_view b) const noexcept {
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) {
        const auto ca = std::tolower(static_cast<unsigned char>(a[i]));
        const auto cb = std::tolower(static_cast<unsigned char>(b[i]));
        if (ca != cb) {
            return ca < cb;
        }
    }
    return a.size() < b.size();
}

auto HttpRequest::header(const std::string_view name) const -> std::string_view {
    if (const auto it = headers.find(name); it != headers.end()) {
        return it->second;
    }
    return {};
}

auto HttpResponse::header(const std::string_view name) const -> std::string_view {
    if (const auto it = headers.find(name); it != headers.end()) {
        return it->second;
    }
    return {};
}

auto httpReasonPhrase(const int statusCode) noexcept -> std::string_view {
    switch (statusCode) {
    case 101:
        return "Switching Protocols";
    case 200:
        return "OK";
    case 204:
        return "No Content";
    case 400:
        return "Bad Request";
    case 401:
        return "Unauthorized";
    case 403:
        return "Forbidden";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 426:
        return "Upgrade Required";
    case 500:
        return "Internal Server Error";
    default:
        return "OK";
    }
}

auto readHttpRequest(TcpSocket& socket, std::string& carryBuffer, const int timeoutMs) -> std::optional<HttpRequest> {
    std::size_t headerEnd = std::string::npos;
    if (!recvUntilCondition(socket, carryBuffer, timeoutMs, kMaxHeaderBytes, [&] {
            headerEnd = carryBuffer.find("\r\n\r\n");
            return headerEnd != std::string::npos;
        })) {
        return std::nullopt;
    }

    const std::string headerBlock = carryBuffer.substr(0, headerEnd);
    carryBuffer.erase(0, headerEnd + 4U);

    const auto firstEol = headerBlock.find("\r\n");
    const auto reqLine  = std::string_view{headerBlock}.substr(0, firstEol);
    const auto sp1      = reqLine.find(' ');
    if (sp1 == std::string_view::npos) {
        return std::nullopt;
    }
    const auto sp2 = reqLine.find(' ', sp1 + 1U);
    if (sp2 == std::string_view::npos) {
        return std::nullopt;
    }

    HttpRequest req;
    req.method.assign(reqLine.substr(0, sp1));
    req.rawTarget.assign(reqLine.substr(sp1 + 1U, sp2 - (sp1 + 1U)));
    req.httpVersion.assign(trim(reqLine.substr(sp2 + 1U)));

    const auto qPos = req.rawTarget.find('?');
    if (qPos == std::string::npos) {
        req.path = Crypto::urlDecode(req.rawTarget, false);
    } else {
        req.path  = Crypto::urlDecode(std::string_view{req.rawTarget}.substr(0, qPos), false);
        req.query = req.rawTarget.substr(qPos + 1U);
    }

    if (firstEol != std::string::npos) {
        parseHeadersBlock(std::string_view{headerBlock}.substr(firstEol + 2U), req.headers);
    }

    if (iequalsContains(req.header("Upgrade"), "websocket")) {
        return req;
    }

    if (!readBodyBytes(socket, carryBuffer, req.headers, req.body, timeoutMs)) {
        return std::nullopt;
    }
    return req;
}

auto readHttpResponse(TcpSocket& socket, std::string& carryBuffer, const int timeoutMs) -> std::optional<HttpResponse> {
    std::size_t headerEnd = std::string::npos;
    if (!recvUntilCondition(socket, carryBuffer, timeoutMs, kMaxHeaderBytes, [&] {
            headerEnd = carryBuffer.find("\r\n\r\n");
            return headerEnd != std::string::npos;
        })) {
        return std::nullopt;
    }

    const std::string headerBlock = carryBuffer.substr(0, headerEnd);
    carryBuffer.erase(0, headerEnd + 4U);

    const auto firstEol   = headerBlock.find("\r\n");
    const auto statusLine = std::string_view{headerBlock}.substr(0, firstEol);
    const auto sp1        = statusLine.find(' ');
    if (sp1 == std::string_view::npos) {
        return std::nullopt;
    }
    const auto rest = trim(statusLine.substr(sp1 + 1U));
    const auto sp2  = rest.find(' ');

    const auto codeSv    = (sp2 == std::string_view::npos) ? rest : rest.substr(0, sp2);
    int        code      = 0;
    const auto [ptr, ec] = std::from_chars(codeSv.data(), codeSv.data() + codeSv.size(), code);
    if (ec != std::errc{}) {
        return std::nullopt;
    }

    HttpResponse res;
    res.statusCode = code;
    res.reasonPhrase.assign((sp2 == std::string_view::npos) ? httpReasonPhrase(code) : trim(rest.substr(sp2 + 1U)));

    if (firstEol != std::string::npos) {
        parseHeadersBlock(std::string_view{headerBlock}.substr(firstEol + 2U), res.headers);
    }

    if (res.statusCode == 101 || res.statusCode == 204 || res.statusCode == 304) {
        return res;
    }

    if (!readBodyBytes(socket, carryBuffer, res.headers, res.body, timeoutMs)) {
        return std::nullopt;
    }
    return res;
}

auto serializeHttpRequest(const std::string_view method,
                          const std::string_view target,
                          const HeaderMap&       headers,
                          const std::string_view body) -> std::string {
    std::string out;
    out.reserve(256U + body.size());
    out.append(method);
    out.push_back(' ');
    out.append(target.empty() ? "/" : target);
    out.append(" HTTP/1.1\r\n");
    for (const auto& [k, v]: headers) {
        out.append(k);
        out.append(": ");
        out.append(v);
        out.append("\r\n");
    }
    if (!body.empty() && !headers.contains("Content-Length")) {
        out.append("Content-Length: ");
        out.append(std::to_string(body.size()));
        out.append("\r\n");
    }
    out.append("\r\n");
    out.append(body);
    return out;
}

auto serializeHttpResponse(const int              statusCode,
                           const HeaderMap&       headers,
                           const std::string_view body,
                           const std::string_view reasonPhrase) -> std::string {
    std::string out;
    out.reserve(256U + body.size());
    out.append("HTTP/1.1 ");
    out.append(std::to_string(statusCode));
    out.push_back(' ');
    out.append(reasonPhrase.empty() ? httpReasonPhrase(statusCode) : reasonPhrase);
    out.append("\r\n");
    for (const auto& [k, v]: headers) {
        out.append(k);
        out.append(": ");
        out.append(v);
        out.append("\r\n");
    }
    if (statusCode != 101 && statusCode != 204 && !headers.contains("Content-Length")) {
        out.append("Content-Length: ");
        out.append(std::to_string(body.size()));
        out.append("\r\n");
    }
    out.append("\r\n");
    out.append(body);
    return out;
}

auto makeJsonHttpResponse(const int statusCode, const nlohmann::json& payload, const bool keepAlive) -> std::string {
    const std::string body = payload.dump();
    HeaderMap         headers;
    headers["Content-Type"] = "application/json; charset=utf-8";
    headers["Connection"]   = keepAlive ? "keep-alive" : "close";
    headers["Server"]       = "CloverOneBot11/1.0.0";
    return serializeHttpResponse(statusCode, headers, body);
}

auto extractOneBotHttpParams(const HttpRequest& req) -> nlohmann::json {
    nlohmann::json params = nlohmann::json::object();

    for (const auto& [k, v]: Crypto::parseQueryParams(req.query, true)) {
        if (k == "access_token") {
            continue;
        }
        params[k] = v;
    }

    if (req.body.empty()) {
        return params;
    }

    const auto contentType = req.header("Content-Type");
    if (iequalsContains(contentType, "application/x-www-form-urlencoded")) {
        for (const auto& [k, v]: Crypto::parseQueryParams(req.body, true)) {
            params[k] = v;
        }
    } else {
        const auto bodyJson = nlohmann::json::parse(req.body, nullptr, false);
        if (bodyJson.is_object()) {
            for (const auto& [k, v]: bodyJson.items()) {
                params[k] = v;
            }
        }
    }
    return params;
}

} // namespace CloverOneBot11::Transport
