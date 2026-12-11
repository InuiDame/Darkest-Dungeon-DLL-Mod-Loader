#pragma once
// 测试插件写候选版本的结构化核对记录（LAYOUT-RECORD，U1 修复 FE）。格式和 DDCore 的 core/src/candidate.h 相同，身份字段（运行标识、
// exe SHA1、清单哈希、模式）取自 game_info 服务；只在 DDCore 按候选版本运行（layout_mode() 是 "candidate"）时写。
// 清单项的值从 layout_check.cpp 的清单表里查（插件要把 core/src/game/layout_check.cpp 一起编进来）。
// 解析和校验在 tools/ddupdate/records.py。
// U1 第四轮修复 FG（审核 D 的 D2-N2）：值和检查用的常量来自插件自己编进去的清单，身份字段里的清单哈希却取自 DDCore；插件比 DDCore
// 旧（或新）时一条记录里两样东西对不上。现在插件也编进清单哈希（xmake 的 dd.manifest_hash 规则，宏 DD_MANIFEST_SHA256），和 DDCore 的
// 不同时不写任何记录、写一条 ERROR；每条记录另带 plugin_manifest_sha256（插件自己的），records.py 核对它和 manifest_sha256 相同。

#ifndef DD_MANIFEST_SHA256
#error "插件要用 xmake 的 dd.manifest_hash 规则编进清单哈希（DD_MANIFEST_SHA256）"
#endif

#include "../../core/src/game/layout_check.h"

#include <dd/dd.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

namespace layoutrec {

inline std::string JsonEscape(const std::string& text)
{
    std::string out;
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += ch;
        } else if (c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
            out += buf;
        } else {
            out += ch;
        }
    }
    return out;
}

class Recorder
{
public:
    // 返回是否在候选模式下（不是时之后的 Record 什么都不做）。why 写明不写记录的原因
    bool Init(const dd::Runtime& dd, const char* source, std::string* why)
    {
        dd_ = &dd;
        source_ = source;
        const DDGameInfoService* gi = dd.game().operator->();
        constexpr std::size_t need = offsetof(DDGameInfoService, layout_mode) + sizeof(void*);
        if (!gi || gi->header.size < need) {
            *why = "DDCore 的 game_info 服务没有 layout_mode（DDCore 比插件旧）";
            return false;
        }
        mode_ = gi->layout_mode();
        if (mode_ != "candidate") {
            *why = "布局核对按 " + mode_ + " 处理，不是候选版本，不写核对记录";
            return false;
        }
        run_ = gi->run_id();
        sha1_ = gi->exe_sha1();
        manifest_ = gi->manifest_sha256();
        if (manifest_ != DD_MANIFEST_SHA256) {
            *why = "插件编进去的清单哈希 " + std::string(DD_MANIFEST_SHA256).substr(0, 12) + "… 和 DDCore 的 " + manifest_.substr(0, 12) +
                "… 不同（插件和 DDCore 不是同一份清单构建的），不写核对记录";
            mismatch_ = true;
            return false;
        }
        game_ = static_cast<const DDGameService*>(dd.api()->query(DD_SERVICE_GAME, 2));
        active_ = true;
        return true;
    }

    bool Active() const { return active_; }
    // Init 返回 false 是因为清单哈希和 DDCore 的不同（这时调用方要按错误记日志，不是「不在候选模式」）
    bool ManifestMismatch() const { return mismatch_; }

    // 记录时在哪里：主菜单、城镇、地牢、战斗（只在主线程上分得出来，别的线程写 any）
    std::string Scene() const
    {
        if (!dd_ || !dd_->tasks().service() || !dd_->tasks().service()->is_main_thread()) {
            return "any";
        }
        const auto* life = dd_->lifecycle().service();
        if (!life || !life->campaign_active()) {
            return "menu";
        }
        if (game_ && game_->battle_state() > 0) {
            return "battle";
        }
        std::uint32_t count = 0;
        if (game_ && game_->party_heroes(nullptr, 0, &count) && count > 0) {
            return "dungeon";
        }
        return "town";
    }

    // 同一项、同一检查的 pass 只写第一次，fail 每项最多 3 条（和 DDCore 一样）
    void Record(const char* item, const char* check, const std::string& observed, bool pass)
    {
        if (!active_) {
            return;
        }
        std::string line;
        {
            std::lock_guard lock(mutex_);
            auto& seen = seen_[std::string(item) + "|" + check];
            if (pass) {
                if (seen.pass) {
                    return;
                }
                seen.pass = true;
            } else if (++seen.fails > 3) {
                return;
            }
            const int index = ddc::game::check::FindItem(item);
            line = "LAYOUT-RECORD {\"v\":1,\"run\":\"" + JsonEscape(run_) + "\",\"exe_sha1\":\"" + JsonEscape(sha1_) +
                "\",\"manifest_sha256\":\"" + JsonEscape(manifest_) + "\",\"plugin_manifest_sha256\":\"" + DD_MANIFEST_SHA256 +
                "\",\"mode\":\"candidate\",\"label\":\"\",\"source\":\"" + source_ +
                "\",\"scene\":\"" + Scene() + "\",\"item\":\"" + JsonEscape(item) + "\",\"value\":" +
                (index >= 0 ? std::to_string(ddc::game::check::Items()[static_cast<std::size_t>(index)].value) : std::string("null")) +
                ",\"check\":\"" + JsonEscape(check) + "\",\"observed\":\"" + JsonEscape(observed) + "\",\"verdict\":\"" +
                (pass ? "pass" : "fail") + "\"}";
        }
        dd_->log().write(DD_LOG_INFO, line);
    }

    const DDGameService* Game() const { return game_; }

private:
    struct Seen {
        bool pass = false;
        int fails = 0;
    };
    const dd::Runtime* dd_ = nullptr;
    const DDGameService* game_ = nullptr;
    std::string source_;
    std::string mode_;
    std::string run_;
    std::string sha1_;
    std::string manifest_;
    bool active_ = false;
    bool mismatch_ = false;
    std::mutex mutex_;
    std::map<std::string, Seen> seen_;
};

}  // namespace layoutrec
