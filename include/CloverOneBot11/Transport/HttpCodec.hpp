#pragma once

#include <CloverOneBot11/Transport/Socket.hpp>

#include <nlohmann/json.hpp>

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace CloverOneBot11::Transport {

struct AsciiCaseInsensitiveLess {
    using is_transparent = void;
    [[nodiscard]] bool operator()(std::string_view a, std::string_view b) const noexcept;
};

using HeaderMap = std::map<std::string, std::string, AsciiCaseInsensitiveLess>;

struct HttpRequest {
    std::string method;
    std::string rawTarget;
    std::string path;
    std::string query;
    std::string httpVersion{"HTTP/1.1"};
    HeaderMap   headers;
    std::string body;

    [[nodiscard]] auto header(std::string_view name) const -> std::string_view;
};

struct HttpResponse {
    int         statusCode{200};
    std::string reasonPhrase{"OK"};
    HeaderMap   headers;
    std::string body;

    [[nodiscard]] auto header(std::string_view name) const -> std::string_view;
};

[[nodiscard]] auto httpReasonPhrase(int statusCode) noexcept -> std::string_view;

[[nodiscard]] auto readHttpRequest(TcpSocket& socket, std::string& carryBuffer, int timeoutMs = 5000)
        -> std::optional<HttpRequest>;

[[nodiscard]] auto readHttpResponse(TcpSocket& socket, std::string& carryBuffer, int timeoutMs = 5000)
        -> std::optional<HttpResponse>;

[[nodiscard]] auto serializeHttpRequest(std::string_view method,
                                        std::string_view target,
                                        const HeaderMap& headers,
                                        std::string_view body = {}) -> std::string;

[[nodiscard]] auto serializeHttpResponse(int              statusCode,
                                         const HeaderMap& headers,
                                         std::string_view body         = {},
                                         std::string_view reasonPhrase = {}) -> std::string;

[[nodiscard]] auto makeJsonHttpResponse(int statusCode, const nlohmann::json& payload, bool keepAlive = false)
        -> std::string;

[[nodiscard]] auto extractOneBotHttpParams(const HttpRequest& req) -> nlohmann::json;

} // namespace CloverOneBot11::Transport
