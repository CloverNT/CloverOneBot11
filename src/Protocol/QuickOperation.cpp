#include <CloverOneBot11/Protocol/CqCode.hpp>
#include <CloverOneBot11/Protocol/QuickOperation.hpp>

#include <cstdint>
#include <string>

namespace CloverOneBot11::Protocol {
namespace {

    [[nodiscard]] auto readInt64(const nlohmann::json& j, const std::string_view key, const std::int64_t def = 0)
            -> std::int64_t {
        if (!j.is_object()) {
            return def;
        }
        const auto it = j.find(key);
        if (it == j.end() || it->is_null()) {
            return def;
        }
        if (it->is_number_integer()) {
            return it->get<std::int64_t>();
        }
        if (it->is_number_unsigned()) {
            return static_cast<std::int64_t>(it->get<std::uint64_t>());
        }
        if (it->is_string()) {
            try {
                return std::stoll(it->get_ref<const std::string&>());
            } catch (...) {}
        }
        return def;
    }

    [[nodiscard]] bool readBool(const nlohmann::json& j, const std::string_view key, const bool def = false) {
        if (!j.is_object()) {
            return def;
        }
        const auto it = j.find(key);
        if (it == j.end() || it->is_null()) {
            return def;
        }
        if (it->is_boolean()) {
            return it->get<bool>();
        }
        if (it->is_number_integer()) {
            return it->get<std::int64_t>() != 0;
        }
        if (it->is_string()) {
            const auto& s = it->get_ref<const std::string&>();
            return s == "true" || s == "1";
        }
        return def;
    }

    [[nodiscard]] auto readStr(const nlohmann::json& j, const std::string_view key, std::string def = {})
            -> std::string {
        if (!j.is_object()) {
            return def;
        }
        const auto it = j.find(key);
        if (it == j.end() || it->is_null()) {
            return def;
        }
        if (it->is_string()) {
            return it->get<std::string>();
        }
        return def;
    }

} // namespace

void executeQuickOperation(const nlohmann::json&    contextEvent,
                           const nlohmann::json&    operation,
                           const SubActionExecutor& executeAction) {
    if (!contextEvent.is_object() || !operation.is_object() || operation.empty() || !executeAction) {
        return;
    }

    const auto postType = readStr(contextEvent, "post_type");

    if (postType == "message") {
        const auto msgType   = readStr(contextEvent, "message_type");
        const auto userId    = readInt64(contextEvent, "user_id");
        const auto groupId   = readInt64(contextEvent, "group_id");
        const auto messageId = readInt64(contextEvent, "message_id");
        const bool isGroup   = (msgType == "group" && groupId != 0);

        if (const auto replyIt = operation.find("reply"); replyIt != operation.end() && !replyIt->is_null()) {
            const bool autoEscape = readBool(operation, "auto_escape", false);
            const bool atSender   = readBool(operation, "at_sender", true);

            auto segs = parseOb11MessageInput(*replyIt, autoEscape);
            if (!segs.empty()) {
                if (isGroup && atSender && userId > 0) {
                    segs.insert(segs.begin(),
                                Ob11Segment{
                                        .type = "text",
                                        .data = nlohmann::json::object({{"text", " "}}),
                                });
                    segs.insert(segs.begin(),
                                Ob11Segment{
                                        .type = "at",
                                        .data = nlohmann::json::object({{"qq", std::to_string(userId)}}),
                                });
                }

                if (isGroup) {
                    executeAction("send_group_msg",
                                  nlohmann::json{
                                          {"group_id", groupId},
                                          {"message", segmentsToJsonArray(segs)},
                                  });
                } else if (userId > 0) {
                    executeAction("send_private_msg",
                                  nlohmann::json{
                                          {"user_id", userId},
                                          {"message", segmentsToJsonArray(segs)},
                                  });
                }
            }
        }

        if (isGroup) {
            if (readBool(operation, "delete", false) && messageId != 0) {
                executeAction("delete_msg", nlohmann::json{{"message_id", messageId}});
            }
            if (readBool(operation, "kick", false) && userId > 0) {
                const bool rejectAdd = readBool(operation, "reject_add_request", false);
                executeAction("set_group_kick",
                              nlohmann::json{
                                      {"group_id", groupId},
                                      {"user_id", userId},
                                      {"reject_add_request", rejectAdd},
                              });
            }
            if (readBool(operation, "ban", false) && userId > 0) {
                const auto duration = readInt64(operation, "ban_duration", 30 * 60);
                executeAction("set_group_ban",
                              nlohmann::json{
                                      {"group_id", groupId},
                                      {"user_id", userId},
                                      {"duration", duration},
                              });
            }
        }
        return;
    }

    if (postType == "request") {
        if (!operation.contains("approve") || operation["approve"].is_null()) {
            return;
        }
        const bool approve = readBool(operation, "approve", false);
        const auto reqType = readStr(contextEvent, "request_type");
        const auto flag    = readStr(contextEvent, "flag");
        if (flag.empty()) {
            return;
        }

        if (reqType == "friend") {
            executeAction("set_friend_add_request",
                          nlohmann::json{
                                  {"flag", flag},
                                  {"approve", approve},
                                  {"remark", readStr(operation, "remark")},
                          });
        } else if (reqType == "group") {
            executeAction("set_group_add_request",
                          nlohmann::json{
                                  {"flag", flag},
                                  {"sub_type", readStr(contextEvent, "sub_type", "add")},
                                  {"approve", approve},
                                  {"reason", readStr(operation, "reason")},
                          });
        }
    }
}

} // namespace CloverOneBot11::Protocol
