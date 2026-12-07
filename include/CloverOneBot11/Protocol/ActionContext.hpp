#pragma once

#include <CloverNT/API/Nt/Services.hpp>
#include <CloverOneBot11/Protocol/ActionRouter.hpp>
#include <CloverOneBot11/Protocol/JsonParams.hpp>

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>
#include <utility>

namespace CloverOneBot11::Protocol {

class ActionContext {
public:
    explicit ActionContext(ActionRouter& r) noexcept : router(r) {}

    ActionRouter& router;

    [[nodiscard]] auto nt() const noexcept -> CloverNT::Nt::NtClient& {
        return CloverNT::Nt::client();
    }

    void reg(std::string name, ActionRouter::BuiltinHandler handler) {
        router.registerBuiltin(std::move(name), std::move(handler));
    }

    void alias(std::string aliasName, std::string targetCanonical) {
        router.registerAlias(std::move(aliasName), std::move(targetCanonical));
    }

    [[nodiscard]] auto exec(const std::string_view canonicalAction, const nlohmann::json& params) -> nlohmann::json {
        return router.executeCanonical(canonicalAction, params);
    }
};

void registerMessageActions(ActionContext& ctx);
void registerUserAndFriendActions(ActionContext& ctx);
void registerGroupActions(ActionContext& ctx);
void registerRequestAndFileActions(ActionContext& ctx);
void registerSystemAndLlbotActions(ActionContext& ctx);

} // namespace CloverOneBot11::Protocol
