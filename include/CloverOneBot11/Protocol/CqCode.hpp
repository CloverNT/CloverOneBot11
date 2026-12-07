#pragma once

#include <nlohmann/json.hpp>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace CloverOneBot11::Protocol {

struct Ob11Segment {
    std::string    type;
    nlohmann::json data = nlohmann::json::object();
};

[[nodiscard]] auto escapeCqText(std::string_view text) -> std::string;
[[nodiscard]] auto unescapeCqText(std::string_view escaped) -> std::string;

[[nodiscard]] auto escapeCqParam(std::string_view value) -> std::string;
[[nodiscard]] auto unescapeCqParam(std::string_view escaped) -> std::string;

[[nodiscard]] auto parseCqString(std::string_view raw, bool autoEscape = false) -> std::vector<Ob11Segment>;
[[nodiscard]] auto formatCqString(std::span<const Ob11Segment> segments) -> std::string;

[[nodiscard]] auto segmentsToJsonArray(std::span<const Ob11Segment> segments) -> nlohmann::json;
[[nodiscard]] auto parseOb11MessageInput(const nlohmann::json& input, bool autoEscape = false)
        -> std::vector<Ob11Segment>;

} // namespace CloverOneBot11::Protocol
