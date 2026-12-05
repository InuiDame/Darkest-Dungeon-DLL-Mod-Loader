#pragma once
// 候选版本的结构化核对记录（U1 修复 FE，审核 C 的阻断 1；ADR 0036「候选版本」）。
//
// repair --apply、重新构建之后，accept 之前，新 exe 是候选版本。DDCore 在候选模式下（三个条件见 game::DecideCandidate）
// 把它当作已知版本运行，同时对没有静态依据的布局项（layout.inc 里 check=NONE 的项）做合理性检查，每条结论写成一行
// 机器可读的记录：
//
//   [时:分:秒.毫秒] [INFO] LAYOUT-RECORD {"v":1,"run":"…","exe_sha1":"…","manifest_sha256":"…","mode":"candidate",
//       "label":"…","source":"DDCore","scene":"menu","item":"ProtoListenerAdd","value":2,"check":"listener_add_appends",
//       "observed":"…","verdict":"pass"}
//
// 字段：v 格式版本（1）；run 运行标识（DDCore.log 开头「运行标识」那一个）；exe_sha1 正在运行的 exe；manifest_sha256 构建时
// 清单的内容哈希（signatures.inc 加 layout.inc，换行按 LF，和 tools/ddupdate/confirm.py 的 manifest_sha256 同一个算法）；
// mode 只会是 candidate（别的模式不写记录）；label 候选的版本名；source 写记录的组件（DDCore、test_events、probe_layout）；
// scene 记录时在哪里（menu、town、dungeon、battle）；item 清单项；value 这个构建里这一项的值（TABLE 是项数）；check 检查的
// 名字（稳定的标识，见 tools/ddupdate/records.py 的 COVERAGE）；observed 观察到的值和说明；verdict 是 pass 或 fail。
// 同一项、同一检查的 pass 只写第一次，fail 每项最多写 3 条（之后只计数）。一项在一次运行里有 pass、没有 fail 才算通过。
// 解析和校验在 tools/ddupdate/records.py（FF 的确认机制和 tools/candidate_check.py 共用）。
//
// 插件（test_events、probe_layout）用同样的格式写进自己的日志，身份字段取自 game_info 服务的 run_id、exe_sha1、
// manifest_sha256、layout_mode（tests/plugins/layout_record.h）。

#include <cstdint>
#include <string>

namespace ddc::cand {

inline constexpr const char* kTag = "LAYOUT-RECORD";

struct Identity {
    std::string runId;
    std::string exeSha1;
    std::string manifest;  // 构建时清单的内容哈希
    std::string label;     // 候选的版本名
};

using Sink = void (*)(const std::string& line);  // 收到不带时间和级别的一整行（"LAYOUT-RECORD {…}"）
using SceneFn = const char* (*)();

// 只在候选模式下调用一次（启动时，单线程）；之后 Active() 为真
void Configure(const Identity& id, Sink sink, SceneFn scene);
bool Active();

// 记一条。value 从清单里按 item 查（查不到时写 null，tools/ddupdate/records.py 把它当作无效记录）。线程安全
void Record(const char* item, const char* check, const std::string& observed, bool pass, const char* source = "DDCore");

// 一行记录的文本（不带标签前缀之外的东西），给 Record 和单元测试用。value 为空时写 null
std::string Format(const Identity& id, const char* source, const char* scene, const char* item, const std::int64_t* value,
    const char* check, const std::string& observed, bool pass);

// JSON 字符串转义（控制字符、引号、反斜杠；UTF-8 原样）
std::string JsonEscape(const std::string& text);

// 单元测试用：清掉 Configure 的状态和去重表
void ResetForTest();

}  // namespace ddc::cand
