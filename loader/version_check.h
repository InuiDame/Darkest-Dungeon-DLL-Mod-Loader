#pragma once
// 主菜单版本号 hook 的清单核对（U1 第四轮修复 FG，审核 D 的 D3-S1）。只读映像、不改任何东西：加载器（version_ui.h）对已加载的
// Darkest.exe 调用，单元测试（tests/unit/test_main.cpp 的「加载器版本号核对」）对按节映射的 exe 和改过字节的副本调用，同一份代码。
//
// 用 DDCore 的 layout_check.cpp（同一份源码）只解析 signatures.inc 的 BuildNumberCall、BuildNumberFormat 两条特征码，再求值
// layout.inc 里这两条的同一性依据和依赖表有 loader.version_ui 的 RUNTIME 项的全部依据（BuildNumberCallOffset、BuildNumberBufferSize），
// 全部成立才给出要改的 call 和格式化函数：
//   - call 的目标确实是格式化函数（BuildNumberCallOffset 的依据：命中 + 偏移处是 E8、REL32 的目标等于 BuildNumberFormat）；
//   - 第一条 lea 引用的确实是 "str_build_number"（BuildNumberCall 的同一性依据）；
//   - 容量是 BuildNumberBufferSize；格式化函数是异常目录里的函数入口。

#include "layout_check.h"
#include "layout.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace dd_loader {

struct VersionSite {
    std::uint32_t callRva = 0;    // 要改 rel32 的那条 call（E8）
    std::uint32_t targetRva = 0;  // 格式化函数
};

inline constexpr const char* kVersionCallSig = "BuildNumberCall";
inline constexpr const char* kVersionFormatSig = "BuildNumberFormat";
inline constexpr std::string_view kVersionDepWord = "loader.version_ui";

inline bool DependsOnVersionUi(const char* deps)
{
    std::string_view rest(deps ? deps : "");
    while (!rest.empty()) {
        const std::size_t space = rest.find(' ');
        if (rest.substr(0, space) == kVersionDepWord) {
            return true;
        }
        if (space == std::string_view::npos) {
            break;
        }
        rest.remove_prefix(space + 1);
    }
    return false;
}

// 不成立时 why 写明原因（UTF-8）
inline bool LocateBuildNumberCall(const ddc::game::check::ImageView& view, VersionSite* out, std::string* why)
{
    namespace chk = ddc::game::check;
    const int callSig = chk::FindSig(kVersionCallSig);
    const int formatSig = chk::FindSig(kVersionFormatSig);
    if (callSig < 0 || formatSig < 0) {
        *why = "清单里没有特征码 BuildNumberCall / BuildNumberFormat";
        return false;
    }
    const chk::Scanner scanner(view);
    std::vector<bool> only(chk::Signatures().size(), false);
    only[static_cast<std::size_t>(callSig)] = true;
    only[static_cast<std::size_t>(formatSig)] = true;
    const chk::FunctionTable table(view);
    const std::vector<chk::SigResult> sigs = chk::ResolveSignatures(view, scanner, true, &table, &only);
    for (const int si : { callSig, formatSig }) {
        const chk::SigResult& r = sigs[static_cast<std::size_t>(si)];
        if (!r.ok) {
            *why = std::string("特征码 ") + chk::Signatures()[static_cast<std::size_t>(si)].id + " 失效（" + r.problem + "）";
            return false;
        }
    }

    chk::Evaluator evaluator(view, scanner, sigs, &table);
    const auto& items = chk::Items();
    std::vector<int> evaluated(items.size(), 0);
    for (const chk::EvidenceDef& ev : chk::Evidence()) {
        const std::string_view owner(ev.item);
        const int ii = chk::FindItem(owner);
        const bool identity = owner == kVersionCallSig || owner == kVersionFormatSig;
        const bool mine = ii >= 0 && items[static_cast<std::size_t>(ii)].check == chk::ItemCheck::Runtime &&
            DependsOnVersionUi(items[static_cast<std::size_t>(ii)].deps);
        if (!identity && !mine) {
            continue;
        }
        const chk::EvidenceResult r = evaluator.Evaluate(ev);
        if (r.status != chk::EvStatus::Ok) {
            *why = std::string("依据 ") + ev.item + "[" + std::to_string(ev.index) + "]（" + chk::Describe(ev) + "）不成立：" +
                (r.detail.empty() ? std::string(chk::StatusText(r.status)) : r.detail);
            return false;
        }
        if (ii >= 0) {
            ++evaluated[static_cast<std::size_t>(ii)];
        }
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].check == chk::ItemCheck::Runtime && DependsOnVersionUi(items[i].deps) && evaluated[i] == 0) {
            *why = std::string("布局项 ") + items[i].id + " 没有依据可求值";
            return false;
        }
    }

    // 依据已经核对过这两点，这里按实际要写的位置再核一遍：call 是 E8、目标是格式化函数，格式化函数是异常目录里的函数入口
    const std::uint32_t call = sigs[static_cast<std::size_t>(callSig)].hit +
        static_cast<std::uint32_t>(ddc::game::layout::kBuildNumberCallOffset);
    const std::uint32_t target = sigs[static_cast<std::size_t>(formatSig)].resolved;
    if (static_cast<std::size_t>(call) + 5 > view.size) {
        *why = "要改的 call 超出映像";
        return false;
    }
    std::int32_t rel = 0;
    std::memcpy(&rel, view.base + call + 1, sizeof(rel));
    if (view.base[call] != 0xE8 || static_cast<std::int64_t>(call) + 5 + rel != static_cast<std::int64_t>(target)) {
        *why = "要改的 call 不是 E8，或者目标不是格式化函数";
        return false;
    }
    if (!table.IsFunctionStart(target)) {
        *why = "格式化函数的位置不是异常目录里的函数入口";
        return false;
    }
    out->callRva = call;
    out->targetRva = target;
    return true;
}

}  // namespace dd_loader
