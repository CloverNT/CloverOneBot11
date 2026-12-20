# CloverOneBot11

OneBot v11 (OB11) protocol plugin for CloverNT (Windows / Linux / macOS, `x64` & `arm64`).

---

## Configuration (`config.json`)

Path: `<CloverRoot>/config/CloverOneBot11/config.json`

```json
{
  "enable": true,
  "debug": false,
  "ob11": {
    "enable": true,
    "token": "",
    "messagePostFormat": "array",
    "reportSelfMessage": false,
    "enableLocalFile2Url": false,
    "enableBase64": false,
    "heartInterval": 60000,
    "connect": [
      {
        "type": "http",
        "enable": true,
        "name": "default-http",
        "host": "127.0.0.1",
        "port": 3000,
        "token": "",
        "enableCors": true
      },
      {
        "type": "ws",
        "enable": true,
        "name": "default-ws",
        "host": "127.0.0.1",
        "port": 3000,
        "role": "universal",
        "token": "",
        "heartInterval": 60000
      },
      {
        "type": "ws-reverse",
        "enable": false,
        "name": "reverse-ws",
        "url": "ws://127.0.0.1:8080/onebot/v11/ws",
        "role": "universal",
        "token": "",
        "heartInterval": 60000,
        "reconnectInterval": 3000
      },
      {
        "type": "http-post",
        "enable": false,
        "name": "webhook",
        "url": "http://127.0.0.1:8080/onebot/v11/event",
        "token": "",
        "secret": "",
        "enableHeart": false,
        "heartInterval": 60000,
        "timeout": 5000
      }
    ]
  }
}
```

| Option | Values / Default |
| :--- | :--- |
| `ob11.messagePostFormat` | `"array"` (default) \| `"string"` |
| `ob11.connect[].type` | `"http"` \| `"ws"` \| `"ws-reverse"` \| `"http-post"` |
| `ob11.connect[].role` | `"universal"` (default) \| `"api"` \| `"event"` |

---

## Transports & Protocol Features

`✅` = Supported,  `⚠️` = Partial / Read-only,  `❌` = Unsupported

| Feature | Status |
| :--- | :---: |
| Forward HTTP (`GET` / `POST`, JSON & Form) | ✅ |
| Forward WebSocket (`/`, `/ws`, `/api`, `/event`) | ✅ |
| Shared Port Coalescing (`http` + `ws` on same `host:port`) | ✅ |
| Reverse WebSocket (`Universal` / `API` / `Event`, Auto-Reconnect) | ✅ |
| HTTP POST Webhook + HMAC-SHA1 `X-Signature` | ✅ |
| Quick Operations (Webhook Response & `.handle_quick_operation`) | ✅ |
| Access Token Auth (`Authorization: Bearer` & `?access_token=`) | ✅ |
| Action Suffixes (`_async`, `_rate_limited`) | ✅ |
| Array Message Format & CQ Code String Format | ✅ |
| Local Media File to Temporary HTTP URL (`enableLocalFile2Url` -> `/files/<token>`) | ✅ |
| Media Base64 Output (`enableBase64`) | ✅ |
| Direct TLS (`https://` / `wss://` without reverse proxy) | ❌ |
| CloverNT Inter-Plugin Bridge RPC (`getSupportedActions`, `dispatchJson`, `getConfigJson`) | ✅ |

---

## Message Segments

`✅` = Supported,  `⚠️` = Partial / Read-only,  `❌` = Unsupported

| Segment | Spec | Receive | Send |
| :--- | :---: | :---: | :---: |
| `text` | OB11 | ✅ | ✅ |
| `face` | OB11 | ✅ | ✅ |
| `image` | OB11 | ✅ | ✅ |
| `record` | OB11 | ✅ | ✅ |
| `video` | OB11 | ✅ | ✅ |
| `at` | OB11 | ✅ | ✅ |
| `rps` | OB11 | ✅ | ✅ |
| `dice` | OB11 | ✅ | ✅ |
| `shake` | OB11 | ⚠️ | ✅ |
| `poke` | OB11 | ✅ | ✅ |
| `anonymous` | OB11 | ❌ | ❌ |
| `share` | OB11 | ⚠️ | ✅ |
| `contact` | OB11 | ✅ | ✅ |
| `location` | OB11 | ✅ | ✅ |
| `music` | OB11 | ✅ | ✅ |
| `reply` | OB11 | ✅ | ✅ |
| `forward` | OB11 | ✅ | ✅ |
| `node` / `custom_node` | OB11 / LLBot | ✅ | ✅ |
| `xml` | OB11 | ✅ | ✅ |
| `json` | OB11 | ✅ | ✅ |
| `mface` (`marketface`) | LLBot | ✅ | ✅ |
| `markdown` | LLBot | ✅ | ✅ |
| `file` | LLBot | ✅ | ✅ |
| `flash_file` | LLBot | ✅ | ✅ |

---

## Events

`✅` = Supported,  `⚠️` = Partial / Read-only,  `❌` = Unsupported

| `post_type` | Type | `sub_type` | Spec | Status |
| :--- | :--- | :--- | :---: | :---: |
| `meta_event` | `lifecycle` | `enable` / `disable` / `connect` | OB11 | ✅ |
| `meta_event` | `heartbeat` | — | OB11 | ✅ |
| `message` | `private` | `friend` / `group` / `other` | OB11 | ✅ |
| `message` | `group` | `normal` | OB11 | ✅ |
| `message` | `group` | `anonymous` | OB11 | ❌ |
| `message_sent` | `private` / `group` | `friend` / `group` / `other` / `normal` | LLBot | ✅ |
| `notice` | `group_upload` | — | OB11 | ✅ |
| `notice` | `offline_file` | — | LLBot | ✅ |
| `notice` | `group_admin` | `set` / `unset` | OB11 | ✅ |
| `notice` | `group_decrease` | `leave` / `kick` / `kick_me` | OB11 | ✅ |
| `notice` | `group_increase` | `approve` / `invite` | OB11 | ✅ |
| `notice` | `group_ban` | `ban` / `lift_ban` | OB11 | ✅ |
| `notice` | `friend_add` | — | OB11 | ✅ |
| `notice` | `friend_delete` | — | LLBot | ✅ |
| `notice` | `group_recall` | — | OB11 | ✅ |
| `notice` | `friend_recall` | — | OB11 | ✅ |
| `notice` | `group_card` | — | LLBot | ✅ |
| `notice` | `essence` | `add` / `delete` | LLBot | ✅ |
| `notice` | `group_msg_emoji_like` | — | LLBot | ✅ |
| `notice` | `bot_offline` | — | LLBot | ✅ |
| `notice` | `notify` | `poke` | OB11 | ✅ |
| `notice` | `notify` | `lucky_king` | OB11 | ✅ |
| `notice` | `notify` | `honor` | OB11 | ✅ |
| `notice` | `notify` | `group_name` | LLBot | ✅ |
| `notice` | `notify` | `title` | LLBot | ✅ |
| `notice` | `notify` | `input_status` | LLBot | ✅ |
| `notice` | `notify` | `profile_like` | LLBot | ✅ |
| `request` | `friend` | — | OB11 | ✅ |
| `request` | `group` | `add` / `invite` | OB11 | ✅ |

---

## Action APIs

`✅` = Supported,  `⚠️` = Partial / Read-only,  `❌` = Unsupported

### Messaging & Reactions

| Action | Alias | Spec | Status |
| :--- | :--- | :---: | :---: |
| `send_private_msg` | — | OB11 | ✅ |
| `send_group_msg` | — | OB11 | ✅ |
| `send_msg` | — | OB11 | ✅ |
| `delete_msg` | — | OB11 | ✅ |
| `get_msg` | — | OB11 | ✅ |
| `get_forward_msg` | — | OB11 | ✅ |
| `send_group_forward_msg` | — | LLBot | ✅ |
| `send_private_forward_msg` | — | LLBot | ✅ |
| `send_forward_msg` | — | LLBot | ✅ |
| `forward_friend_single_msg` | — | LLBot | ✅ |
| `forward_group_single_msg` | — | LLBot | ✅ |
| `get_group_msg_history` | — | LLBot | ✅ |
| `get_friend_msg_history` | — | LLBot | ✅ |
| `mark_msg_as_read` | — | LLBot | ✅ |
| `mark_private_msg_as_read` | — | LLBot | ✅ |
| `mark_group_msg_as_read` | — | LLBot | ✅ |
| `_mark_all_as_read` | `mark_all_as_read` | LLBot | ✅ |
| `set_msg_emoji_like` | — | LLBot | ✅ |
| `unset_msg_emoji_like` | — | LLBot | ✅ |
| `fetch_emoji_like` | `get_emoji_likes` | LLBot | ✅ |
| `join_friend_emoji_chain` | — | LLBot | ✅ |
| `join_group_emoji_chain` | — | LLBot | ✅ |
| `group_poke` | — | LLBot | ✅ |
| `friend_poke` | — | LLBot | ✅ |
| `send_poke` | — | LLBot | ✅ |
| `set_input_status` | — | LLBot | ✅ |
| `voice_msg_to_text` | `msg_voice_to_text` | LLBot | ✅ |
| `fetch_url_preview` | — | Extended | ✅ |

### Account, Friends & Credentials

| Action | Alias | Spec | Status |
| :--- | :--- | :---: | :---: |
| `get_login_info` | — | OB11 | ✅ |
| `set_qq_profile` | — | LLBot | ✅ |
| `set_qq_avatar` | — | LLBot | ✅ |
| `set_online_status` | — | LLBot | ✅ |
| `set_diy_online_status` | — | LLBot | ✅ |
| `get_user_status` | — | LLBot | ✅ |
| `send_like` | — | OB11 | ✅ |
| `get_profile_like` | — | LLBot | ✅ |
| `get_stranger_info` | — | OB11 | ✅ |
| `get_friend_list` | — | OB11 | ✅ |
| `get_friends_with_category` | — | LLBot | ✅ |
| `is_friend` | — | LLBot | ✅ |
| `set_friend_remark` | — | LLBot | ✅ |
| `set_friend_category` | — | LLBot | ✅ |
| `add_friend_category` | — | LLBot | ✅ |
| `rename_friend_category` | — | LLBot | ✅ |
| `delete_friend_category` | — | LLBot | ✅ |
| `set_friend_top` | — | LLBot | ✅ |
| `set_friend_block` | `set_blacklist` | LLBot | ✅ |
| `delete_friend` | `delete_unidirectional_friend` | LLBot | ✅ |
| `get_qq_avatar` | — | LLBot | ✅ |
| `ArkSharePeer` | — | LLBot | ✅ |
| `get_cookies` | — | OB11 | ✅ |
| `get_csrf_token` | — | OB11 | ✅ |
| `get_credentials` | — | OB11 | ✅ |
| `get_skey` | — | LLBot | ✅ |
| `get_pskey` | — | LLBot | ✅ |
| `get_clientkey` | — | LLBot | ✅ |

### Groups

| Action | Alias | Spec | Status |
| :--- | :--- | :---: | :---: |
| `get_group_info` | — | OB11 | ✅ |
| `get_group_list` | — | OB11 | ✅ |
| `get_group_member_info` | — | OB11 | ✅ |
| `get_group_member_list` | — | OB11 | ✅ |
| `search_group_member` | — | LLBot | ✅ |
| `get_group_shut_list` | — | LLBot | ✅ |
| `get_group_at_all_remain` | — | LLBot | ✅ |
| `get_group_honor_info` | — | OB11 | ✅ |
| `set_group_kick` | — | OB11 | ✅ |
| `set_group_kick_members` | — | LLBot | ✅ |
| `set_group_ban` | — | OB11 | ✅ |
| `set_group_whole_ban` | — | OB11 | ✅ |
| `set_group_anonymous_ban` | `set_group_anonymous` | OB11 | ❌ |
| `set_group_admin` | — | OB11 | ✅ |
| `set_group_transfer` | — | LLBot | ✅ |
| `set_group_card` | — | OB11 | ✅ |
| `set_group_name` | — | OB11 | ✅ |
| `set_group_remark` | — | LLBot | ✅ |
| `set_group_msg_mask` | — | LLBot | ✅ |
| `set_group_top` | — | LLBot | ✅ |
| `set_group_portrait` | `set_group_avatar` | LLBot | ✅ |
| `get_group_avatar` | — | LLBot | ✅ |
| `ArkShareGroup` | — | LLBot | ✅ |
| `set_group_leave` | — | OB11 | ✅ |
| `set_group_special_title` | — | OB11 | ✅ |
| `set_group_sign` | `send_group_sign` | LLBot | ✅ |
| `get_essence_msg_list` | — | LLBot | ✅ |
| `set_essence_msg` | — | LLBot | ✅ |
| `delete_essence_msg` | — | LLBot | ✅ |
| `_send_group_notice` | `send_group_notice` | LLBot | ✅ |
| `_get_group_notice` | `get_group_notice` | LLBot | ✅ |
| `_del_group_notice` | `delete_group_notice`, `del_group_notice` | LLBot | ✅ |

### Requests, Files, Albums & Flash Transfer

| Action | Alias | Spec | Status |
| :--- | :--- | :---: | :---: |
| `set_friend_add_request` | — | OB11 | ✅ |
| `set_group_add_request` | — | OB11 | ✅ |
| `get_group_system_msg` | — | LLBot | ✅ |
| `get_group_ignore_add_request` | — | LLBot | ✅ |
| `get_friend_system_msg` | — | LLBot | ✅ |
| `get_doubt_friends_add_request` | — | LLBot | ✅ |
| `set_doubt_friends_add_request` | — | LLBot | ✅ |
| `upload_group_file` | — | LLBot | ✅ |
| `upload_private_file` | — | LLBot | ✅ |
| `get_group_file_system_info` | — | LLBot | ✅ |
| `get_group_root_files` | — | LLBot | ✅ |
| `get_group_files_by_folder` | — | LLBot | ✅ |
| `get_group_file_info` | — | LLBot | ✅ |
| `get_group_file_url` | — | LLBot | ✅ |
| `get_private_file_url` | — | LLBot | ✅ |
| `create_group_file_folder` | — | LLBot | ✅ |
| `delete_group_folder` | `delete_group_file_folder` | LLBot | ✅ |
| `rename_group_file_folder` | — | LLBot | ✅ |
| `delete_group_file` | — | LLBot | ✅ |
| `move_group_file` | — | LLBot | ✅ |
| `rename_group_file` | — | LLBot | ✅ |
| `trans_group_file` | — | LLBot | ✅ |
| `get_record` | — | OB11 | ✅ |
| `get_image` | — | OB11 | ✅ |
| `get_file` | — | LLBot | ✅ |
| `download_file` | — | LLBot | ✅ |
| `get_qun_album_list` | `get_group_album_list` | LLBot | ✅ |
| `create_group_album` | `create_qun_album` | LLBot | ✅ |
| `delete_group_album` | `delete_qun_album` | LLBot | ✅ |
| `get_group_album_media_list` | `get_qun_album_media_list` | LLBot | ✅ |
| `quote_msg_to_group_album` | — | LLBot | ✅ |
| `upload_image_to_qun_album` | — | LLBot | ✅ |
| `get_flash_file_list` | — | LLBot | ✅ |
| `get_flash_file_info` | — | LLBot | ✅ |
| `get_flash_file_url` | — | LLBot | ✅ |
| `download_flash_file` | — | LLBot | ✅ |

### System, Guilds, RKey & Debug

| Action | Alias | Spec | Status |
| :--- | :--- | :---: | :---: |
| `get_status` | — | OB11 | ✅ |
| `get_version_info` | — | OB11 | ✅ |
| `can_send_image` | — | OB11 | ✅ |
| `can_send_record` | — | OB11 | ✅ |
| `clean_cache` | — | OB11 | ✅ |
| `set_restart` | — | OB11 | ✅ |
| `.handle_quick_operation` | `handle_quick_operation` | OB11 | ✅ |
| `ocr_image` | `.ocr_image` | LLBot | ✅ |
| `fetch_custom_face` | — | LLBot | ✅ |
| `fetch_mface_key` | — | LLBot | ✅ |
| `get_recent_contact` | `get_recent_contact_list` | LLBot | ✅ |
| `create_collection` | — | LLBot | ✅ |
| `get_collection_list` | — | LLBot | ✅ |
| `get_robot_uin_range` | `get_all_robots` | LLBot | ✅ |
| `get_guild_service_profile` | — | LLBot | ⚠️ |
| `get_guild_list` | — | LLBot | ⚠️ |
| `get_guild_channel_list` | — | LLBot | ⚠️ |
| `get_rkey` | — | LLBot | ✅ |
| `get_rkey_server` | — | LLBot | ✅ |
| `send_pb` | `send_packet` | LLBot | ✅ |
| `debug` | — | LLBot | ✅ |
| `get_config` | — | LLBot | ✅ |
| `set_config` | — | LLBot | ✅ |
| `get_supported_actions` | — | LLBot | ✅ |

---

## Build & Deploy

Requires **CMake 4.0+**, **Ninja**, and **Clang** (`clang-cl` 22+ on Windows, `clang` 22+ on Linux, AppleClang / `clang` on macOS).

```bash
# Windows
cmake -S . -B build -G Ninja -D CMAKE_BUILD_TYPE=Release -D CMAKE_C_COMPILER=clang-cl -D CMAKE_CXX_COMPILER=clang-cl
cmake --build build

# Linux
cmake -S . -B build -G Ninja -D CMAKE_BUILD_TYPE=Release -D CMAKE_C_COMPILER=clang-22 -D CMAKE_CXX_COMPILER=clang++-22
cmake --build build

# macOS (arm64 or x86_64)
cmake -S . -B build -G Ninja -D CMAKE_BUILD_TYPE=Release -D CMAKE_C_COMPILER=clang -D CMAKE_CXX_COMPILER=clang++ -D CMAKE_OSX_ARCHITECTURES=arm64
cmake --build build
```

Copy `build/dist/CloverOneBot11` to `<CloverRoot>/plugins/CloverOneBot11`.
