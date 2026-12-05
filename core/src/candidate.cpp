#include "candidate.h"

#include "game/layout_check.h"

#include <cstdio>
#include <map>
#include <mutex>

namespace ddc::cand {

namespace {

struct State {
    std::mutex mutex;
    bool active = false;
    Identity id;
    Sink sink = nullptr;
    SceneFn scene = nullptr;
    struct Seen {
        bool passWritten = false;
        int fails = 0;
    };
    std::map<std::string, Seen> seen;  // item|check
};

State& S()
{
    static auto* state = new State();  // 不析构：hook 可能在进程退出时还在别的线程上调用
    return *state;
}

}  // namespace

std::string JsonEscape(const std::string& text)
{
    std::string out;
    out.reserve(text.size() + 8);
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

std::string Format(const Identity& id, const char* source, const char* scene, const char* item, const std::int64_t* value,
    const char* check, const std::string& observed, bool pass)
{
    std::string line = std::string(kTag) + " {\"v\":1";
    const auto field = [&](const char* key, const std::string& text) {
        line += ",\"";
        line += key;
        line += "\":\"";
        line += JsonEscape(text);
        line += "\"";
    };
    field("run", id.runId);
    field("exe_sha1", id.exeSha1);
    field("manifest_sha256", id.manifest);
    field("mode", "candidate");
    field("label", id.label);
    field("source", source ? source : "");
    field("scene", scene ? scene : "");
    field("item", item ? item : "");
    line += ",\"value\":";
    line += value ? std::to_string(*value) : std::string("null");
    field("check", check ? check : "");
    field("observed", observed);
    field("verdict", pass ? "pass" : "fail");
    line += "}";
    return line;
}

void Configure(const Identity& id, Sink sink, SceneFn scene)
{
    auto& s = S();
    std::lock_guard lock(s.mutex);
    s.id = id;
    s.sink = sink;
    s.scene = scene;
    s.active = sink != nullptr;
}

bool Active()
{
    return S().active;
}

void Record(const char* item, const char* check, const std::string& observed, bool pass, const char* source)
{
    auto& s = S();
    if (!s.active || !item || !check) {
        return;
    }
    std::int64_t value = 0;
    const int index = game::check::FindItem(item);
    if (index >= 0) {
        value = game::check::Items()[static_cast<std::size_t>(index)].value;
    }
    const char* scene = s.scene ? s.scene() : "";
    std::string line;
    {
        std::lock_guard lock(s.mutex);
        auto& seen = s.seen[std::string(item) + "|" + check];
        if (pass) {
            if (seen.passWritten) {
                return;
            }
            seen.passWritten = true;
        } else if (++seen.fails > 3) {
            return;
        }
        line = Format(s.id, source, scene, item, index >= 0 ? &value : nullptr, check, observed, pass);
    }
    s.sink(line);
}

void ResetForTest()
{
    auto& s = S();
    std::lock_guard lock(s.mutex);
    s.active = false;
    s.sink = nullptr;
    s.scene = nullptr;
    s.seen.clear();
    s.id = Identity{};
}

}  // namespace ddc::cand
