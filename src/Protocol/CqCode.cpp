#include <CloverOneBot11/Protocol/CqCode.hpp>

#include <string>
#include <string_view>

namespace CloverOneBot11::Protocol {
namespace {

    [[nodiscard]] auto jsonScalarToString(const nlohmann::json& val) -> std::string {
        if (val.is_string()) {
            return val.get<std::string>();
        }
        if (val.is_boolean()) {
            return val.get<bool>() ? "1" : "0";
        }
        if (val.is_number_integer()) {
            return std::to_string(val.get<std::int64_t>());
        }
        if (val.is_number_unsigned()) {
            return std::to_string(val.get<std::uint64_t>());
        }
        if (val.is_number_float()) {
            return val.dump();
        }
        return val.is_null() ? std::string{} : val.dump();
    }

} // namespace

auto escapeCqText(const std::string_view text) -> std::string {
    std::string out;
    out.reserve(text.size());
    for (const char ch: text) {
        switch (ch) {
        case '&':
            out.append("&amp;");
            break;
        case '[':
            out.append("&#91;");
            break;
        case ']':
            out.append("&#93;");
            break;
        default:
            out.push_back(ch);
            break;
        }
    }
    return out;
}

auto unescapeCqText(const std::string_view escaped) -> std::string {
    std::string out;
    out.reserve(escaped.size());
    for (std::size_t i = 0; i < escaped.size(); ++i) {
        if (escaped[i] == '&') {
            const auto rest = escaped.substr(i);
            if (rest.starts_with("&amp;")) {
                out.push_back('&');
                i += 4U;
                continue;
            }
            if (rest.starts_with("&#91;")) {
                out.push_back('[');
                i += 4U;
                continue;
            }
            if (rest.starts_with("&#93;")) {
                out.push_back(']');
                i += 4U;
                continue;
            }
        }
        out.push_back(escaped[i]);
    }
    return out;
}

auto escapeCqParam(const std::string_view value) -> std::string {
    std::string out;
    out.reserve(value.size());
    for (const char ch: value) {
        switch (ch) {
        case '&':
            out.append("&amp;");
            break;
        case '[':
            out.append("&#91;");
            break;
        case ']':
            out.append("&#93;");
            break;
        case ',':
            out.append("&#44;");
            break;
        default:
            out.push_back(ch);
            break;
        }
    }
    return out;
}

auto unescapeCqParam(const std::string_view escaped) -> std::string {
    std::string out;
    out.reserve(escaped.size());
    for (std::size_t i = 0; i < escaped.size(); ++i) {
        if (escaped[i] == '&') {
            const auto rest = escaped.substr(i);
            if (rest.starts_with("&amp;")) {
                out.push_back('&');
                i += 4U;
                continue;
            }
            if (rest.starts_with("&#91;")) {
                out.push_back('[');
                i += 4U;
                continue;
            }
            if (rest.starts_with("&#93;")) {
                out.push_back(']');
                i += 4U;
                continue;
            }
            if (rest.starts_with("&#44;")) {
                out.push_back(',');
                i += 4U;
                continue;
            }
        }
        out.push_back(escaped[i]);
    }
    return out;
}

auto parseCqString(const std::string_view raw, const bool autoEscape) -> std::vector<Ob11Segment> {
    std::vector<Ob11Segment> out;
    if (raw.empty()) {
        return out;
    }
    if (autoEscape) {
        out.push_back(Ob11Segment{
                .type = "text",
                .data = nlohmann::json::object({{"text", std::string{raw}}}),
        });
        return out;
    }

    std::size_t cursor = 0;
    while (cursor < raw.size()) {
        const auto cqStart = raw.find("[CQ:", cursor);
        if (cqStart == std::string_view::npos) {
            const auto textPart = unescapeCqText(raw.substr(cursor));
            if (!textPart.empty()) {
                out.push_back(Ob11Segment{
                        .type = "text",
                        .data = nlohmann::json::object({{"text", textPart}}),
                });
            }
            break;
        }

        if (cqStart > cursor) {
            const auto textPart = unescapeCqText(raw.substr(cursor, cqStart - cursor));
            if (!textPart.empty()) {
                out.push_back(Ob11Segment{
                        .type = "text",
                        .data = nlohmann::json::object({{"text", textPart}}),
                });
            }
        }

        const auto cqEnd = raw.find(']', cqStart + 4U);
        if (cqEnd == std::string_view::npos) {
            const auto tailText = unescapeCqText(raw.substr(cqStart));
            if (!tailText.empty()) {
                out.push_back(Ob11Segment{
                        .type = "text",
                        .data = nlohmann::json::object({{"text", tailText}}),
                });
            }
            break;
        }

        const auto inner = raw.substr(cqStart + 4U, cqEnd - (cqStart + 4U));
        const auto comma = inner.find(',');
        const auto type  = (comma == std::string_view::npos) ? inner : inner.substr(0, comma);

        if (type.empty()) {
            cursor = cqEnd + 1U;
            continue;
        }

        nlohmann::json data = nlohmann::json::object();
        if (comma != std::string_view::npos) {
            std::string_view paramsView = inner.substr(comma + 1U);
            while (!paramsView.empty()) {
                const auto nextComma = paramsView.find(',');
                const auto kv = (nextComma == std::string_view::npos) ? paramsView : paramsView.substr(0, nextComma);
                paramsView =
                        (nextComma == std::string_view::npos) ? std::string_view{} : paramsView.substr(nextComma + 1U);
                if (kv.empty()) {
                    continue;
                }
                const auto eq = kv.find('=');
                if (eq == std::string_view::npos) {
                    data[std::string{kv}] = "";
                } else {
                    const auto key         = kv.substr(0, eq);
                    const auto val         = unescapeCqParam(kv.substr(eq + 1U));
                    data[std::string{key}] = val;
                }
            }
        }

        out.push_back(Ob11Segment{
                .type = std::string{type},
                .data = std::move(data),
        });
        cursor = cqEnd + 1U;
    }

    return out;
}

auto formatCqString(const std::span<const Ob11Segment> segments) -> std::string {
    std::string out;
    for (const auto& seg: segments) {
        if (seg.type == "text") {
            if (seg.data.is_object() && seg.data.contains("text")) {
                out.append(escapeCqText(jsonScalarToString(seg.data["text"])));
            }
            continue;
        }
        out.append("[CQ:");
        out.append(seg.type);
        if (seg.data.is_object()) {
            for (const auto& [key, val]: seg.data.items()) {
                if (val.is_null() || val.is_object() || val.is_array()) {
                    continue;
                }
                out.push_back(',');
                out.append(key);
                out.push_back('=');
                out.append(escapeCqParam(jsonScalarToString(val)));
            }
        }
        out.push_back(']');
    }
    return out;
}

auto segmentsToJsonArray(const std::span<const Ob11Segment> segments) -> nlohmann::json {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& seg: segments) {
        arr.push_back(nlohmann::json{
                {"type", seg.type},
                {"data", seg.data.is_object() ? seg.data : nlohmann::json::object()},
        });
    }
    return arr;
}

auto parseOb11MessageInput(const nlohmann::json& input, const bool autoEscape) -> std::vector<Ob11Segment> {
    if (input.is_string()) {
        return parseCqString(input.get_ref<const std::string&>(), autoEscape);
    }

    std::vector<Ob11Segment> out;
    auto                     parseOneObj = [&out](const nlohmann::json& item) {
        if (!item.is_object()) {
            return;
        }
        const auto typeIt = item.find("type");
        if (typeIt == item.end() || !typeIt->is_string()) {
            return;
        }
        nlohmann::json data = nlohmann::json::object();
        if (const auto dataIt = item.find("data"); dataIt != item.end() && dataIt->is_object()) {
            data = *dataIt;
        }
        out.push_back(Ob11Segment{
                .type = typeIt->get<std::string>(),
                .data = std::move(data),
        });
    };

    if (input.is_array()) {
        out.reserve(input.size());
        for (const auto& elem: input) {
            if (elem.is_string()) {
                auto parsed = parseCqString(elem.get_ref<const std::string&>(), autoEscape);
                for (auto& s: parsed) {
                    out.push_back(std::move(s));
                }
            } else {
                parseOneObj(elem);
            }
        }
    } else if (input.is_object()) {
        parseOneObj(input);
    }
    return out;
}

} // namespace CloverOneBot11::Protocol
