#include <CloverOneBot11/Crypto/Codec.hpp>
#include <CloverOneBot11/Protocol/ActionContext.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace CloverOneBot11::Protocol {
namespace {

    [[nodiscard]] auto formatGroupFileJson(const CloverNT::Nt::GroupFileInfo& f, const std::int64_t groupId)
            -> nlohmann::json {
        return nlohmann::json{
                {"group_id", groupId},
                {"file_id", f.fileId},
                {"file_name", f.fileName},
                {"busid", f.busId},
                {"file_size", f.fileSize},
                {"size", f.fileSize},
                {"upload_time", f.uploadTime},
                {"dead_time", f.deadTime},
                {"modify_time", f.modifyTime},
                {"download_times", f.downloadTimes},
                {"uploader", f.uploaderUin},
                {"uploader_name", f.uploaderName},
                {"md5", f.md5},
                {"sha1", f.sha1},
        };
    }

    [[nodiscard]] auto formatGroupFolderJson(const CloverNT::Nt::GroupFolderInfo& fd, const std::int64_t groupId)
            -> nlohmann::json {
        return nlohmann::json{
                {"group_id", groupId},
                {"folder_id", fd.folderId},
                {"parent_folder_id", fd.parentFolderId},
                {"folder_name", fd.folderName},
                {"create_time", fd.createTime},
                {"modify_time", fd.modifyTime},
                {"creator", fd.creatorUin},
                {"creator_name", fd.creatorName},
                {"total_file_count", fd.totalFileCount},
        };
    }

    [[nodiscard]] auto formatMediaResourceJson(const CloverNT::Nt::MediaResourceInfo& info,
                                               const MediaFormatOptions&              mediaOpts,
                                               const bool                             wantBase64,
                                               const bool includeFilenameAlias = false) -> nlohmann::json {
        std::string url = info.url;
        if (mediaOpts.enableLocalFile2Url && mediaOpts.localFileToUrl &&
            !(url.starts_with("http://") || url.starts_with("https://")) && !info.path.empty()) {
            if (auto mapped = mediaOpts.localFileToUrl(info.path); !mapped.empty()) {
                url = std::move(mapped);
            }
        }

        nlohmann::json out = {
                {"file", info.path},
                {"url", std::move(url)},
                {"file_size", std::to_string(info.size)},
                {"file_name", info.fileName},
                {"md5", info.md5},
        };
        if (includeFilenameAlias) {
            out["filename"] = info.fileName;
        }
        if ((wantBase64 || mediaOpts.enableBase64) && !info.path.empty()) {
            if (auto b64 = readFileAsBase64(info.path); !b64.empty()) {
                out["base64"] = std::move(b64);
            }
        }
        return out;
    }

    [[nodiscard]] auto formatGroupRequestsSplit(const std::vector<CloverNT::Nt::GroupRequestInfo>& reqs,
                                                const bool onlyFiltered) -> nlohmann::json {
        nlohmann::json invited      = nlohmann::json::array();
        nlohmann::json joinRequests = nlohmann::json::array();
        for (const auto& r: reqs) {
            const bool isFiltered = (r.state == 4 || r.state == 7);
            if (onlyFiltered && !isFiltered) {
                continue;
            }
            const auto reqId = parseStrictInt64(r.seq, 0);
            if (r.subType == "invite") {
                invited.push_back(nlohmann::json{
                        {"request_id", reqId},
                        {"invitor_uin", r.invitorUin},
                        {"invitor_nick", r.invitorName},
                        {"group_id", r.groupId},
                        {"group_name", r.groupName},
                        {"checked", r.state != 1},
                        {"actor", r.actorUin},
                        {"flag", r.flag},
                });
            } else {
                joinRequests.push_back(nlohmann::json{
                        {"request_id", reqId},
                        {"requester_uin", r.initiatorUin},
                        {"requester_nick", r.initiatorName},
                        {"message", r.comment},
                        {"group_id", r.groupId},
                        {"group_name", r.groupName},
                        {"checked", r.state != 1},
                        {"actor", r.actorUin},
                        {"flag", r.flag},
                });
            }
        }
        return nlohmann::json{
                {"invited_requests", std::move(invited)},
                {"join_requests", std::move(joinRequests)},
        };
    }

    [[nodiscard]] auto formatFlashFileSetJson(const CloverNT::Nt::FlashTransferFileSet& fs) -> nlohmann::json {
        return nlohmann::json{
                {"file_set_id", fs.fileSetId},
                {"name", fs.name},
                {"title", fs.name},
                {"total_file_count", fs.totalFileCount},
                {"total_file_size", fs.totalFileSize},
                {"create_time", fs.createTime},
                {"expire_time", fs.expireTime},
                {"share_link", fs.shareLink},
                {"status", fs.status},
        };
    }

} // namespace

void registerRequestAndFileActions(ActionContext& ctx) {
    ctx.reg("set_friend_add_request", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        flag    = p.reqStr("flag");
        const bool        approve = p.flag("approve", true);
        const auto        remark  = p.str("remark");
        unwrapNt(c.nt().friends().handleRequest(flag, approve, remark).get(), "set_friend_add_request");
        return nullptr;
    });

    ctx.reg("set_group_add_request", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        flag    = p.reqStr("flag");
        const bool        approve = p.flag("approve", true);
        const auto        reason  = p.str("reason");
        unwrapNt(c.nt().group().handleRequest(flag, approve, reason).get(), "set_group_add_request");
        return nullptr;
    });

    ctx.reg("get_group_system_msg", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        const auto reqs = unwrapNt(c.nt().group().getPendingRequests().get(), "get_group_system_msg");
        return formatGroupRequestsSplit(reqs, false);
    });

    ctx.reg("get_group_ignore_add_request", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        const auto reqs = unwrapNt(c.nt().group().getPendingRequests().get(), "get_group_ignore_add_request");
        return formatGroupRequestsSplit(reqs, true);
    });

    ctx.reg("get_friend_system_msg", [](ActionContext& c, const nlohmann::json&) -> nlohmann::json {
        const auto     reqs = unwrapNt(c.nt().friends().getPendingRequests().get(), "get_friend_system_msg");
        nlohmann::json arr  = nlohmann::json::array();
        for (const auto& r: reqs) {
            arr.push_back(nlohmann::json{
                    {"flag", r.flag},
                    {"uin", std::to_string(r.initiatorUin)},
                    {"user_id", r.initiatorUin},
                    {"nick", r.initiatorName},
                    {"msg", r.comment},
                    {"source", r.source},
                    {"time", std::to_string(r.timestamp)},
            });
        }
        return arr;
    });

    ctx.reg("get_doubt_friends_add_request", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        count = p.i32("count", 50);
        const auto        reqs =
                unwrapNt(c.nt().friends().getDoubtPendingRequests(count).get(), "get_doubt_friends_add_request");
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& r: reqs) {
            arr.push_back(nlohmann::json{
                    {"flag", r.flag},
                    {"uin", std::to_string(r.initiatorUin)},
                    {"user_id", r.initiatorUin},
                    {"nick", r.initiatorName},
                    {"msg", r.comment},
                    {"source", r.source},
                    {"time", std::to_string(r.timestamp)},
            });
        }
        return arr;
    });

    ctx.reg("set_doubt_friends_add_request", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        flag    = p.reqStr("flag");
        const bool        approve = p.flag("approve", true);
        const auto        remark  = p.str("remark");
        if (approve) {
            unwrapNt(c.nt().friends().approveDoubtRequest(flag, remark).get(), "set_doubt_friends_add_request");
        } else {
            unwrapNt(c.nt().friends().deleteDoubtRequest(flag).get(), "set_doubt_friends_add_request");
        }
        return nullptr;
    });

    ctx.reg("upload_group_file", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        file    = p.reqStr("file");
        const auto        name    = p.str("name");
        const auto        folder  = p.strAny({"folder", "folder_id"}, "/");
        const auto        res =
                unwrapNt(c.nt().file().uploadGroupFile(groupId, file, name, folder.empty() ? "/" : folder).get(),
                         "upload_group_file");
        return nlohmann::json{
                {"file_id", res.fileId},
                {"file_name", res.fileName},
                {"file_size", res.fileSize},
        };
    });

    ctx.reg("upload_private_file", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId = p.reqI64("user_id");
        const auto        file   = p.reqStr("file");
        const auto        name   = p.str("name");
        const auto res = unwrapNt(c.nt().file().uploadPrivateFile(userId, file, name).get(), "upload_private_file");
        return nlohmann::json{
                {"file_id", res.fileId},
                {"file_name", res.fileName},
                {"file_size", res.fileSize},
        };
    });

    ctx.reg("get_group_file_system_info", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto   space     = unwrapNt(c.nt().file().getGroupFileSpace(groupId).get(), "get_group_file_system_info");
        const auto   root      = unwrapNt(c.nt().file().getGroupRootFiles(groupId).get(), "get_group_file_system_info");
        std::int64_t fileCount = static_cast<std::int64_t>(root.files.size());
        for (const auto& fd: root.folders) {
            if (fd.totalFileCount > 0) {
                fileCount += fd.totalFileCount;
            }
        }
        return nlohmann::json{
                {"file_count", fileCount},
                {"limit_count", 10000},
                {"used_space", space.usedSpace},
                {"total_space", space.totalSpace},
        };
    });

    ctx.reg("get_group_root_files", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        res     = unwrapNt(c.nt().file().getGroupRootFiles(groupId).get(), "get_group_root_files");
        nlohmann::json    files   = nlohmann::json::array();
        nlohmann::json    folders = nlohmann::json::array();
        for (const auto& f: res.files)
            files.push_back(formatGroupFileJson(f, groupId));
        for (const auto& fd: res.folders)
            folders.push_back(formatGroupFolderJson(fd, groupId));
        return nlohmann::json{
                {"files", std::move(files)},
                {"folders", std::move(folders)},
        };
    });

    ctx.reg("get_group_files_by_folder", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        folderId = p.reqStrAny({"folder_id", "folder"});
        const auto        res =
                unwrapNt(c.nt().file().getGroupFolderFiles(groupId, folderId).get(), "get_group_files_by_folder");
        nlohmann::json files   = nlohmann::json::array();
        nlohmann::json folders = nlohmann::json::array();
        for (const auto& f: res.files)
            files.push_back(formatGroupFileJson(f, groupId));
        for (const auto& fd: res.folders)
            folders.push_back(formatGroupFolderJson(fd, groupId));
        return nlohmann::json{
                {"files", std::move(files)},
                {"folders", std::move(folders)},
        };
    });

    ctx.reg("get_group_file_info", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        fileId  = p.reqStr("file_id");
        const auto        infoOpt =
                unwrapNt(c.nt().richMedia().getGroupFileInfo(groupId, fileId).get(), "get_group_file_info");
        if (!infoOpt) {
            throw std::runtime_error("Group file not found");
        }
        return formatGroupFileJson(*infoOpt, groupId);
    });

    ctx.reg("get_group_file_url", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        fileId  = p.reqStr("file_id");
        const auto        busId   = p.i32("busid", 102);
        const auto url = unwrapNt(c.nt().file().getGroupFileUrl(groupId, fileId, busId).get(), "get_group_file_url");
        return nlohmann::json{{"url", url}};
    });

    ctx.reg("get_private_file_url", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        userId   = p.i64("user_id", c.router.currentSelfId());
        const auto        fileId   = p.reqStrAny({"file_id", "file_uuid"});
        const auto        fileHash = p.str("file_hash");
        const auto        url =
                unwrapNt(c.nt().file().getPrivateFileUrl(userId, fileId, fileHash).get(), "get_private_file_url");
        return nlohmann::json{{"url", url}};
    });

    ctx.reg("create_group_file_folder", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        name     = p.reqStrAny({"name", "folder_name"});
        const auto        parentId = p.str("parent_id", "/");
        const auto        folderId =
                unwrapNt(c.nt().file().createGroupFolder(groupId, name, parentId.empty() ? "/" : parentId).get(),
                         "create_group_file_folder");
        return nlohmann::json{{"folder_id", folderId}};
    });

    ctx.reg("delete_group_folder", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        folderId = p.reqStr("folder_id");
        unwrapNt(c.nt().file().deleteGroupFolder(groupId, folderId).get(), "delete_group_folder");
        return nullptr;
    });
    ctx.alias("delete_group_file_folder", "delete_group_folder");

    ctx.reg("rename_group_file_folder", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        folderId = p.reqStr("folder_id");
        const auto        newName  = p.reqStrAny({"new_folder_name", "new_name", "name"});
        unwrapNt(c.nt().file().renameGroupFolder(groupId, folderId, newName).get(), "rename_group_file_folder");
        return nullptr;
    });

    ctx.reg("delete_group_file", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        fileId  = p.reqStr("file_id");
        const auto        busId   = p.i32("busid", 102);
        unwrapNt(c.nt().file().deleteGroupFile(groupId, fileId, busId).get(), "delete_group_file");
        return nullptr;
    });

    ctx.reg("move_group_file", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        fileId  = p.reqStr("file_id");
        const auto        srcId   = p.strAny({"current_parent_directory", "parent_directory"}, "/");
        const auto        dstId   = p.reqStrAny({"target_directory", "dst_directory"});
        const auto        busId   = p.i32("busid", 102);
        unwrapNt(c.nt().file().moveGroupFile(groupId, fileId, srcId, dstId, busId).get(), "move_group_file");
        return nullptr;
    });

    // LLBot dialect: rename_group_file & trans_group_file
    ctx.reg("rename_group_file", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId  = p.reqI64("group_id");
        const auto        fileId   = p.reqStr("file_id");
        const auto        parentId = p.strAny({"current_parent_directory", "parent_directory"}, "/");
        const auto        newName  = p.reqStrAny({"new_name", "new_file_name", "name"});
        const auto        busId    = p.i32("busid", 102);
        unwrapNt(c.nt().file().renameGroupFile(groupId, fileId, parentId, newName, busId).get(), "rename_group_file");
        return nullptr;
    });

    ctx.reg("trans_group_file", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        fileId  = p.reqStr("file_id");
        unwrapNt(c.nt().file().transGroupFile(groupId, fileId).get(), "trans_group_file");
        return nullptr;
    });

    ctx.reg("get_record", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        file      = p.reqStrAny({"file", "file_id"});
        const auto        outFormat = p.str("out_format", "mp3");
        const auto        info      = unwrapNt(c.nt().file().getRecordInfo(file, outFormat).get(), "get_record");
        return formatMediaResourceJson(info, c.router.mediaFormatOptions(), p.flag("base64", false), false);
    });

    ctx.reg("get_image", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        file = p.reqStrAny({"file", "file_id"});
        const auto        info = unwrapNt(c.nt().file().getImageInfo(file).get(), "get_image");
        return formatMediaResourceJson(info, c.router.mediaFormatOptions(), p.flag("base64", false), true);
    });

    ctx.reg("get_file", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        fileId     = p.reqStrAny({"file_id", "file"});
        const auto        groupId    = p.i64("group_id", 0);
        const auto        userId     = p.i64("user_id", 0);
        const auto        busId      = p.i32("busid", 102);
        const bool        wantBase64 = p.flag("base64", false);

        std::optional<CloverNT::Nt::MediaResourceInfo> resolved;
        std::string                                    lastError;

        if (groupId > 0) {
            if (auto res = c.nt().richMedia().downloadGroupFile(groupId, fileId, busId).get()) {
                resolved = std::move(*res);
            } else {
                lastError = res.error().message;
            }
        } else if (userId > 0) {
            if (auto res = c.nt().richMedia().downloadPrivateFile(userId, fileId).get()) {
                resolved = std::move(*res);
            } else {
                lastError = res.error().message;
            }
        }

        if (!resolved) {
            if (auto byToken = c.nt().richMedia().downloadMediaByToken(fileId).get()) {
                resolved = std::move(*byToken);
            } else {
                lastError = byToken.error().message;
            }
        }

        if (!resolved) {
            if (auto byImg = c.nt().file().getImageInfo(fileId).get()) {
                resolved = std::move(*byImg);
            }
        }

        if (!resolved) {
            if (auto byRec = c.nt().file().getRecordInfo(fileId, "").get()) {
                resolved = std::move(*byRec);
            }
        }

        if (!resolved) {
            throw std::runtime_error("get_file: " + (lastError.empty() ? "Media resource not found" : lastError));
        }

        return formatMediaResourceJson(*resolved, c.router.mediaFormatOptions(), wantBase64, false);
    });

    ctx.reg("download_file", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        b64  = p.str("base64");
        const auto        name = p.str("name");
        if (!b64.empty()) {
            const auto decoded = Crypto::base64Decode(b64);
            if (decoded.empty()) {
                throw BadRequestError("Invalid 'base64' payload");
            }
            std::filesystem::path dir = std::filesystem::temp_directory_path() / "CloverOneBot11";
            if (c.nt().isReady()) {
                if (auto ntTmp = c.nt().richMedia().getTempDir("file").get(); ntTmp && !ntTmp->empty()) {
                    dir = std::filesystem::path{*ntTmp};
                }
            }
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            const auto fileName =
                    !name.empty()
                            ? name
                            : ("ob11_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                               ".bin");
            const auto    outPath = dir / fileName;
            std::ofstream ofs(outPath, std::ios::binary | std::ios::trunc);
            if (!ofs) {
                throw std::runtime_error("Unable to write staged base64 file");
            }
            ofs.write(reinterpret_cast<const char*>(decoded.data()), static_cast<std::streamsize>(decoded.size()));
            return nlohmann::json{{"file", outPath.string()}};
        }
        const auto url   = p.reqStr("url");
        const auto local = unwrapNt(c.nt().file().downloadUrl(url, name).get(), "download_file");
        return nlohmann::json{{"file", local}};
    });

    ctx.reg("get_qun_album_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        albums  = unwrapNt(c.nt().album().getGroupAlbums(groupId).get(), "get_qun_album_list");
        nlohmann::json    arr     = nlohmann::json::array();
        for (const auto& a: albums) {
            arr.push_back(nlohmann::json{
                    {"album_id", a.albumId},
                    {"group_id", a.groupId != 0 ? a.groupId : groupId},
                    {"name", a.name},
                    {"desc", a.desc},
                    {"create_time", a.createTime},
                    {"update_time", a.updateTime},
                    {"total_media_count", a.totalMediaCount},
                    {"cover_url", a.coverUrl},
            });
        }
        return arr;
    });
    ctx.alias("get_group_album_list", "get_qun_album_list");

    ctx.reg("create_group_album", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        name    = p.reqStrAny({"name", "album_name"});
        const auto        desc    = p.str("desc");
        const auto albumId = unwrapNt(c.nt().album().createGroupAlbum(groupId, name, desc).get(), "create_group_album");
        return nlohmann::json{{"album_id", albumId}};
    });
    ctx.alias("create_qun_album", "create_group_album");

    ctx.reg("delete_group_album", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        albumId = p.reqStrAny({"album_id", "qun_album_id"});
        unwrapNt(c.nt().album().deleteGroupAlbum(groupId, albumId).get(), "delete_group_album");
        return nullptr;
    });
    ctx.alias("delete_qun_album", "delete_group_album");

    ctx.reg("get_group_album_media_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        albumId = p.reqStrAny({"album_id", "qun_album_id"});
        const auto        medias =
                unwrapNt(c.nt().album().getGroupAlbumMedias(groupId, albumId).get(), "get_group_album_media_list");
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& m: medias) {
            arr.push_back(nlohmann::json{
                    {"lloc", m.lloc},
                    {"album_id", m.albumId.empty() ? albumId : m.albumId},
                    {"batch_id", m.batchId},
                    {"media_type", m.mediaType},
                    {"url", m.url},
                    {"width", m.width},
                    {"height", m.height},
                    {"upload_time", m.uploadTime},
                    {"uploader_uin", m.uploaderUin},
            });
        }
        return arr;
    });
    ctx.alias("get_qun_album_media_list", "get_group_album_media_list");

    ctx.reg("quote_msg_to_group_album", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        groupId = p.reqI64("group_id");
        const auto        albumId = p.reqStrAny({"album_id", "qun_album_id"});
        const auto        rawId   = p.reqStr("message_id");
        std::string       msgId   = rawId;
        if (const auto target = c.router.resolveMessageTargetByAny(rawId); target && !target->msgId.empty()) {
            msgId = target->msgId;
        }
        unwrapNt(c.nt().album().quoteMessageToGroupAlbum(groupId, albumId, std::move(msgId)).get(),
                 "quote_msg_to_group_album");
        return nullptr;
    });

    ctx.reg("upload_image_to_qun_album", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        if (p.has("message_id") && !p.hasAny({"file", "files"})) {
            return c.exec("quote_msg_to_group_album", params);
        }
        const auto groupId   = p.reqI64("group_id");
        const auto albumId   = p.reqStrAny({"album_id", "qun_album_id"});
        const auto albumName = p.str("album_name");
        auto       files     = p.strList("files");
        if (files.empty()) {
            files.push_back(p.reqStr("file"));
        }
        const nlohmann::json args = nlohmann::json::array({
                nlohmann::json{
                        {"groupId", std::to_string(groupId)},
                        {"albumId", albumId},
                        {"albumName", albumName},
                        {"fileList", files},
                },
        });
        const auto           resp =
                unwrapNt(c.nt().invokeKernel("NodeIKernelAlbumService", "uploadToQunAlbum", args.dump()).get(),
                         "upload_image_to_qun_album");
        auto parsed = nlohmann::json::parse(resp, nullptr, false);
        return parsed.is_discarded() ? nlohmann::json(nullptr) : parsed;
    });

    ctx.reg("get_flash_file_list", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        scene = p.i32("scene_type", 0);
        const auto        list  = unwrapNt(c.nt().flashTransfer().getFileSetList(scene).get(), "get_flash_file_list");
        nlohmann::json    arr   = nlohmann::json::array();
        for (const auto& fs: list) {
            arr.push_back(formatFlashFileSetJson(fs));
        }
        return arr;
    });

    ctx.reg("get_flash_file_info", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        fileSetId = p.reqStrAny({"file_set_id", "fileset_id", "id"});
        const auto infoOpt = unwrapNt(c.nt().flashTransfer().getFileSetInfo(fileSetId).get(), "get_flash_file_info");
        if (!infoOpt) {
            throw std::runtime_error("Flash file set not found: " + fileSetId);
        }
        return formatFlashFileSetJson(*infoOpt);
    });

    ctx.reg("get_flash_file_url", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        fileSetId = p.reqStrAny({"file_set_id", "fileset_id", "id"});
        const auto        url = unwrapNt(c.nt().flashTransfer().getShareLink(fileSetId).get(), "get_flash_file_url");
        return nlohmann::json{{"url", url}, {"share_link", url}};
    });

    ctx.reg("download_flash_file", [](ActionContext& c, const nlohmann::json& params) -> nlohmann::json {
        const ParamReader p{params};
        const auto        fileSetId = p.reqStrAny({"file_set_id", "fileset_id", "id"});
        const auto        scene     = p.i32("scene_type", 11);
        unwrapNt(c.nt().flashTransfer().startDownload(fileSetId, scene).get(), "download_flash_file");
        return nullptr;
    });
}

} // namespace CloverOneBot11::Protocol
