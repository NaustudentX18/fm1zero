#include "json.h"

#include <cctype>
#include <cstdlib>

namespace fm1 {
namespace {

class Parser {
public:
    explicit Parser(const std::string& text) : text_(text) {}

    bool parse(JsonValue& out, std::string& error) {
        skipWs();
        if (!parseValue(out)) {
            error = error_.empty() ? "invalid JSON" : error_;
            return false;
        }
        skipWs();
        if (pos_ != text_.size()) {
            error = "trailing characters after JSON document";
            return false;
        }
        return true;
    }

private:
    void skipWs() {
        while (pos_ < text_.size() &&
               (text_[pos_] == ' ' || text_[pos_] == '\n' || text_[pos_] == '\r' || text_[pos_] == '\t')) {
            ++pos_;
        }
    }

    bool fail(const char* msg) {
        if (error_.empty()) {
            error_ = std::string(msg) + " at offset " + std::to_string(pos_);
        }
        return false;
    }

    bool parseValue(JsonValue& out) {
        skipWs();
        if (pos_ >= text_.size()) return fail("unexpected end of input");
        const char c = text_[pos_];
        if (c == '{') return parseObject(out);
        if (c == '[') return parseArray(out);
        if (c == '"') {
            out = JsonValue{};
            out.type = JsonValue::Type::String;
            return parseString(out.str);
        }
        if (c == 't' || c == 'f') {
            const bool v = c == 't';
            const std::string lit = v ? "true" : "false";
            if (text_.compare(pos_, lit.size(), lit) != 0) return fail("invalid literal");
            pos_ += lit.size();
            out = JsonValue{};
            out.type = JsonValue::Type::Bool;
            out.boolean = v;
            return true;
        }
        if (c == 'n') {
            if (text_.compare(pos_, 4, "null") != 0) return fail("invalid literal");
            pos_ += 4;
            out = JsonValue{};
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            char* end = nullptr;
            const double v = std::strtod(text_.c_str() + pos_, &end);
            if (!end || end == text_.c_str() + pos_) return fail("invalid number");
            pos_ = static_cast<size_t>(end - text_.c_str());
            out = JsonValue{};
            out.type = JsonValue::Type::Number;
            out.number = v;
            return true;
        }
        return fail("unexpected character");
    }

    bool parseString(std::string& out) {
        if (pos_ >= text_.size() || text_[pos_] != '"') return fail("expected string");
        ++pos_;
        out.clear();
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= text_.size()) return fail("unterminated escape");
                const char e = text_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > text_.size()) return fail("bad unicode escape");
                        unsigned code = 0;
                        for (int i = 0; i < 4; ++i) {
                            const char h = text_[pos_++];
                            code <<= 4;
                            if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
                            else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(h - 'A' + 10);
                            else return fail("bad unicode escape");
                        }
                        // UTF-8 encode the BMP code point (enough for catalog text).
                        if (code < 0x80) {
                            out.push_back(static_cast<char>(code));
                        } else if (code < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
                            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        }
                        break;
                    }
                    default: return fail("bad escape");
                }
            } else {
                out.push_back(c);
            }
        }
        return fail("unterminated string");
    }

    bool parseArray(JsonValue& out) {
        ++pos_;
        out = JsonValue{};
        out.type = JsonValue::Type::Array;
        skipWs();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (true) {
            JsonValue item;
            if (!parseValue(item)) return false;
            out.arr.push_back(std::move(item));
            skipWs();
            if (pos_ >= text_.size()) return fail("unterminated array");
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return fail("expected , or ]");
        }
    }

    bool parseObject(JsonValue& out) {
        ++pos_;
        out = JsonValue{};
        out.type = JsonValue::Type::Object;
        skipWs();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (true) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (pos_ >= text_.size() || text_[pos_] != ':') return fail("expected :");
            ++pos_;
            JsonValue value;
            if (!parseValue(value)) return false;
            out.obj.emplace(std::move(key), std::move(value));
            skipWs();
            if (pos_ >= text_.size()) return fail("unterminated object");
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return fail("expected , or }");
        }
    }

    const std::string& text_;
    size_t pos_{0};
    std::string error_;
};

} // namespace

bool parseJson(const std::string& text, JsonValue& out, std::string& error) {
    Parser parser(text);
    return parser.parse(out, error);
}

} // namespace fm1
