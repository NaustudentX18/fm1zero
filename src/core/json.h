#pragma once
// Minimal JSON DOM parser (objects, arrays, strings with escapes, numbers, bool, null).

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace fm1 {

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type{Type::Null};
    bool boolean{false};
    double number{0.0};
    std::string str;
    std::vector<JsonValue> arr;
    std::map<std::string, JsonValue> obj;

    bool isNull() const { return type == Type::Null; }
    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isString() const { return type == Type::String; }
    bool isNumber() const { return type == Type::Number; }
    bool isBool() const { return type == Type::Bool; }

    const JsonValue* get(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
    std::string getString(const std::string& key, const std::string& fallback = "") const {
        const auto* v = get(key);
        return v && v->isString() ? v->str : fallback;
    }
    bool getBool(const std::string& key, bool fallback = false) const {
        const auto* v = get(key);
        return v && v->isBool() ? v->boolean : fallback;
    }
    double getNumber(const std::string& key, double fallback = 0.0) const {
        const auto* v = get(key);
        return v && v->isNumber() ? v->number : fallback;
    }
    bool has(const std::string& key) const {
        const auto* v = get(key);
        return v && !v->isNull();
    }
};

bool parseJson(const std::string& text, JsonValue& out, std::string& error);

} // namespace fm1
