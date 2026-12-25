#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace raster::detail {

struct JsonValue {
    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue, std::less<>>;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> value = nullptr;

    const JsonValue* get(const std::string& key) const {
        const auto* object = std::get_if<Object>(&value);
        if (!object) return nullptr;
        const auto it = object->find(key);
        return it == object->end() ? nullptr : &it->second;
    }
    const JsonValue* at(size_t index) const {
        const auto* array = std::get_if<Array>(&value);
        return (!array || index >= array->size()) ? nullptr : &(*array)[index];
    }
    size_t size() const {
        if (const auto* a = std::get_if<Array>(&value)) return a->size();
        if (const auto* o = std::get_if<Object>(&value)) return o->size();
        return 0;
    }
    bool number(double& out) const {
        const auto* p=std::get_if<double>(&value);
        if (!p || !std::isfinite(*p)) return false;
        out=*p; return true;
    }
    bool integer(uint64_t& out) const {
        double v=0;
        if (!number(v)||v<0.0||v>static_cast<double>(UINT64_MAX)||std::floor(v)!=v) return false;
        out=static_cast<uint64_t>(v); return true;
    }
    bool boolean(bool& out) const {
        const auto* p=std::get_if<bool>(&value);
        if (!p) return false;
        out=*p; return true;
    }
    bool string(std::string& out) const {
        const auto* p=std::get_if<std::string>(&value);
        if (!p) return false;
        out=*p; return true;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& input) : input_(input) {}

    bool parse(JsonValue& out, std::string& error) {
        if (!parse_value(out, 0u)) {
            error = error_.empty() ? "invalid JSON" : error_;
            return false;
        }
        skip_ws();
        if (position_ != input_.size()) {
            fail("trailing bytes after JSON value");
            error = error_;
            return false;
        }
        return true;
    }

private:
    const std::string& input_;
    size_t position_ = 0;
    size_t nodes_ = 0;
    std::string error_;

    void skip_ws() {
        while (position_ < input_.size()) {
            const char c=input_[position_];
            if (c==' '||c=='\t'||c=='\r'||c=='\n') ++position_;
            else break;
        }
    }
    bool fail(const char* message) {
        if (error_.empty()) error_=std::string(message)+" at byte "+std::to_string(position_);
        return false;
    }
    static void append_utf8(std::string& out,uint32_t cp) {
        if (cp<=0x7fu) out.push_back(static_cast<char>(cp));
        else if (cp<=0x7ffu) {
            out.push_back(static_cast<char>(0xc0u|(cp>>6u)));
            out.push_back(static_cast<char>(0x80u|(cp&0x3fu)));
        } else if (cp<=0xffffu) {
            out.push_back(static_cast<char>(0xe0u|(cp>>12u)));
            out.push_back(static_cast<char>(0x80u|((cp>>6u)&0x3fu)));
            out.push_back(static_cast<char>(0x80u|(cp&0x3fu)));
        } else {
            out.push_back(static_cast<char>(0xf0u|(cp>>18u)));
            out.push_back(static_cast<char>(0x80u|((cp>>12u)&0x3fu)));
            out.push_back(static_cast<char>(0x80u|((cp>>6u)&0x3fu)));
            out.push_back(static_cast<char>(0x80u|(cp&0x3fu)));
        }
    }
    bool hex4(uint32_t& value) {
        value=0;
        for (int i=0;i<4;++i) {
            if (position_>=input_.size()) return false;
            const char c=input_[position_++];
            value<<=4u;
            if (c>='0'&&c<='9') value|=static_cast<uint32_t>(c-'0');
            else if (c>='a'&&c<='f') value|=static_cast<uint32_t>(c-'a'+10);
            else if (c>='A'&&c<='F') value|=static_cast<uint32_t>(c-'A'+10);
            else return false;
        }
        return true;
    }
    bool parse_string(std::string& out) {
        if (position_>=input_.size()||input_[position_]!='"') return fail("expected string");
        ++position_; out.clear();
        while (position_<input_.size()) {
            const unsigned char c=static_cast<unsigned char>(input_[position_++]);
            if (c=='"') return true;
            if (c<0x20u) return fail("control character in JSON string");
            if (c!='\\') { out.push_back(static_cast<char>(c)); continue; }
            if (position_>=input_.size()) return fail("truncated escape sequence");
            const char e=input_[position_++];
            switch(e) {
                case '"': out.push_back('"'); break; case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break; case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break; case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break; case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp=0;
                    if (!hex4(cp)) return fail("invalid unicode escape");
                    if (cp>=0xd800u&&cp<=0xdbffu) {
                        if (position_+2u>input_.size()||input_[position_]!='\\'||input_[position_+1u]!='u') return fail("missing low surrogate");
                        position_+=2u; uint32_t low=0;
                        if (!hex4(low)||low<0xdc00u||low>0xdfffu) return fail("invalid low surrogate");
                        cp=0x10000u+((cp-0xd800u)<<10u)+(low-0xdc00u);
                    } else if (cp>=0xdc00u&&cp<=0xdfffu) return fail("unexpected low surrogate");
                    append_utf8(out,cp); break;
                }
                default: return fail("invalid JSON escape");
            }
        }
        return fail("unterminated JSON string");
    }
    bool parse_number(JsonValue& out) {
        const size_t begin=position_;
        if (position_<input_.size()&&input_[position_]=='-') ++position_;
        if (position_>=input_.size()) return fail("truncated JSON number");
        if (input_[position_]=='0') ++position_;
        else {
            if (input_[position_]<'1'||input_[position_]>'9') return fail("invalid JSON number");
            while (position_<input_.size()&&input_[position_]>='0'&&input_[position_]<='9') ++position_;
        }
        if (position_<input_.size()&&input_[position_]=='.') {
            ++position_;
            const size_t digits=position_;
            while (position_<input_.size()&&input_[position_]>='0'&&input_[position_]<='9') ++position_;
            if (digits==position_) return fail("invalid JSON fraction");
        }
        if (position_<input_.size()&&(input_[position_]=='e'||input_[position_]=='E')) {
            ++position_;
            if (position_<input_.size()&&(input_[position_]=='+'||input_[position_]=='-')) ++position_;
            const size_t digits=position_;
            while (position_<input_.size()&&input_[position_]>='0'&&input_[position_]<='9') ++position_;
            if (digits==position_) return fail("invalid JSON exponent");
        }
        const std::string token=input_.substr(begin,position_-begin);
        char* end=nullptr; const double value=std::strtod(token.c_str(),&end);
        if (!end||*end!='\0'||!std::isfinite(value)) return fail("non-finite or invalid JSON number");
        out.value=value; return true;
    }
    bool parse_value(JsonValue& out,unsigned depth) {
        skip_ws();
        if (++nodes_>5'000'000u) return fail("JSON node budget exceeded");
        if (depth>128u) return fail("JSON nesting limit exceeded");
        if (position_>=input_.size()) return fail("unexpected end of JSON");
        const char c=input_[position_];
        if (c=='"') { std::string v; if (!parse_string(v)) return false; out.value=std::move(v); return true; }
        if (c=='{') {
            ++position_; JsonValue::Object object; skip_ws();
            if (position_<input_.size()&&input_[position_]=='}') { ++position_; out.value=std::move(object); return true; }
            for (;;) {
                skip_ws(); std::string key; if (!parse_string(key)) return false;
                skip_ws(); if (position_>=input_.size()||input_[position_++]!=':') return fail("expected colon in object");
                JsonValue value; if (!parse_value(value,depth+1u)) return false;
                if (!object.emplace(std::move(key),std::move(value)).second) return fail("duplicate JSON object key");
                skip_ws(); if (position_>=input_.size()) return fail("unterminated object");
                const char separator=input_[position_++];
                if (separator=='}') break;
                if (separator!=',') return fail("expected comma in object");
            }
            out.value=std::move(object); return true;
        }
        if (c=='[') {
            ++position_; JsonValue::Array array; skip_ws();
            if (position_<input_.size()&&input_[position_]==']') { ++position_; out.value=std::move(array); return true; }
            for (;;) {
                JsonValue value; if (!parse_value(value,depth+1u)) return false;
                array.push_back(std::move(value)); skip_ws();
                if (position_>=input_.size()) return fail("unterminated array");
                const char separator=input_[position_++];
                if (separator==']') break;
                if (separator!=',') return fail("expected comma in array");
            }
            out.value=std::move(array); return true;
        }
        const auto literal=[&](const char* token,auto value) {
            const std::string text(token); if (input_.compare(position_,text.size(),text)!=0) return false;
            position_+=text.size(); out.value=value; return true;
        };
        if (literal("true",true)||literal("false",false)||literal("null",nullptr)) return true;
        if (c=='-'||(c>='0'&&c<='9')) return parse_number(out);
        return fail("unexpected JSON token");
    }
};

inline bool json_u32(const JsonValue* value,uint32_t& out) {
    uint64_t v=0; if (!value||!value->integer(v)||v>UINT32_MAX) return false;
    out=static_cast<uint32_t>(v); return true;
}
inline bool json_number(const JsonValue* value,double& out,double fallback) {
    if (!value) { out=fallback; return true; }
    return value->number(out);
}
inline std::string json_string(const JsonValue* value,const std::string& fallback={}) {
    std::string out; return value&&value->string(out)?out:fallback;
}

} // namespace raster::detail
