#pragma once
// 读游戏本体的 Buff 数据（shared/buffs 下的两份 *.buffs.json），给 judge.h 的 BuffLibraryJudge 对照用。probe_layout 和单元测试共用。

#include "judge.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace judge {

// 只认 Buff 定义用到的 JSON 子集：对象、数组、字符串（转义按 JSON）、数、true/false/null。解析失败时整份文件不用
struct JValue {
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<JValue> a;
    std::vector<std::pair<std::string, JValue>> o;
    const JValue* Get(const char* key) const
    {
        for (const auto& [k, v] : o) {
            if (k == key) {
                return &v;
            }
        }
        return nullptr;
    }
};

class JParser {
public:
    explicit JParser(const std::string& text) : t_(text) {}
    bool Parse(JValue* out)
    {
        return Value(out, 0) && (Ws(), p_ == t_.size());
    }

private:
    const std::string& t_;
    std::size_t p_ = 0;
    void Ws()
    {
        while (p_ < t_.size() && (t_[p_] == ' ' || t_[p_] == '\t' || t_[p_] == '\r' || t_[p_] == '\n')) {
            ++p_;
        }
    }
    bool Lit(const char* word)
    {
        const std::size_t n = std::strlen(word);
        if (t_.compare(p_, n, word) != 0) {
            return false;
        }
        p_ += n;
        return true;
    }
    bool Str(std::string* out)
    {
        if (p_ >= t_.size() || t_[p_] != '"') {
            return false;
        }
        ++p_;
        while (p_ < t_.size() && t_[p_] != '"') {
            char c = t_[p_++];
            if (c == '\\') {
                if (p_ >= t_.size()) {
                    return false;
                }
                const char e = t_[p_++];
                if (e == 'u') {
                    if (p_ + 4 > t_.size()) {
                        return false;
                    }
                    p_ += 4;  // 键名、id 里没有 \u，这里只跳过
                    c = '?';
                } else {
                    c = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
                }
            }
            out->push_back(c);
        }
        if (p_ >= t_.size()) {
            return false;
        }
        ++p_;
        return true;
    }
    bool Value(JValue* v, int depth)
    {
        Ws();
        if (p_ >= t_.size() || depth > 32) {
            return false;
        }
        const char c = t_[p_];
        if (c == '{') {
            v->kind = JValue::Obj;
            ++p_;
            Ws();
            if (p_ < t_.size() && t_[p_] == '}') {
                ++p_;
                return true;
            }
            for (;;) {
                Ws();
                std::string key;
                if (!Str(&key)) {
                    return false;
                }
                Ws();
                if (p_ >= t_.size() || t_[p_++] != ':') {
                    return false;
                }
                v->o.emplace_back(std::move(key), JValue{});
                if (!Value(&v->o.back().second, depth + 1)) {
                    return false;
                }
                Ws();
                if (p_ < t_.size() && t_[p_] == ',') {
                    ++p_;
                    continue;
                }
                return p_ < t_.size() && t_[p_++] == '}';
            }
        }
        if (c == '[') {
            v->kind = JValue::Arr;
            ++p_;
            Ws();
            if (p_ < t_.size() && t_[p_] == ']') {
                ++p_;
                return true;
            }
            for (;;) {
                v->a.emplace_back();
                if (!Value(&v->a.back(), depth + 1)) {
                    return false;
                }
                Ws();
                if (p_ < t_.size() && t_[p_] == ',') {
                    ++p_;
                    continue;
                }
                return p_ < t_.size() && t_[p_++] == ']';
            }
        }
        if (c == '"') {
            v->kind = JValue::Str;
            return Str(&v->s);
        }
        if (Lit("true") || Lit("false")) {
            v->kind = JValue::Bool;
            v->b = t_[p_ - 1] == 'e' && t_[p_ - 2] == 'u';
            return true;
        }
        if (Lit("null")) {
            return true;
        }
        char* end = nullptr;
        v->n = std::strtod(t_.c_str() + p_, &end);
        if (end == t_.c_str() + p_) {
            return false;
        }
        v->kind = JValue::Num;
        p_ = static_cast<std::size_t>(end - t_.c_str());
        return true;
    }
};

// 读一个 *.buffs.json，返回 buffs 数组里的对象；读不了、解析不了时 false
inline bool LoadBuffFile(const std::wstring& path, std::vector<JValue>* out)
{
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) {
        return false;
    }
    std::string text;
    char chunk[65536];
    std::size_t n = 0;
    while ((n = std::fread(chunk, 1, sizeof(chunk), f)) > 0) {
        text.append(chunk, n);
    }
    std::fclose(f);
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }
    JValue root;
    if (!JParser(text).Parse(&root) || root.kind != JValue::Obj) {
        return false;
    }
    const JValue* buffs = root.Get("buffs");
    if (!buffs || buffs->kind != JValue::Arr) {
        return false;
    }
    *out = buffs->a;
    return true;
}

// 游戏目录下本体的 Buff 数据：只读本体的两份文件（DLC、Mod 的不读），两份里都有的 id 不要（不知道谁覆盖谁）。返回读到了几份文件
inline int LoadBaseBuffs(const std::wstring& gameRoot, BaseBuffs* out)
{
    int files = 0;
    std::set<std::uint32_t> twice;
    for (const wchar_t* name : { L"base.buffs.json", L"non_exported.buffs.json" }) {
        std::vector<JValue> buffs;
        if (!LoadBuffFile(gameRoot + L"\\shared\\buffs\\" + name, &buffs)) {
            continue;
        }
        ++files;
        for (const auto& buff : buffs) {
            const JValue* id = buff.Get("id");
            if (buff.kind != JValue::Obj || !id || id->kind != JValue::Str || id->s.empty()) {
                continue;
            }
            BaseBuff b;
            b.id = id->s;
            if (const JValue* v = buff.Get("amount"); v && v->kind == JValue::Num) {
                b.hasAmount = true;
                b.amount = static_cast<float>(v->n);
            }
            if (const JValue* v = buff.Get("stat_sub_type"); v && v->kind == JValue::Str) {
                b.hasSub = true;
                b.sub = v->s;
            }
            if (const JValue* v = buff.Get("remove_if_not_active"); v && v->kind == JValue::Bool) {
                b.removeInactive = v->b ? 1 : 0;
            }
            if (const JValue* v = buff.Get("remove_on_battle_complete"); v && v->kind == JValue::Bool) {
                b.removeBattle = v->b ? 1 : 0;
            }
            const std::uint32_t key = GameHash(b.id);
            if (!out->emplace(key, std::move(b)).second) {
                twice.insert(key);
            }
        }
    }
    for (const std::uint32_t key : twice) {
        out->erase(key);
    }
    return files;
}

}  // namespace judge
