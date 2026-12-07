#pragma once

#include <nlohmann/json.hpp>

#include <functional>
#include <string_view>

namespace CloverOneBot11::Protocol {

using SubActionExecutor = std::function<void(std::string_view action, nlohmann::json params)>;

void executeQuickOperation(const nlohmann::json& contextEvent,
                           const nlohmann::json& operation,
                           const SubActionExecutor& executeAction);

} // namespace CloverOneBot11::Protocol
