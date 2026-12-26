#include "json.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace wraith {

Json::Json() : type_(Type::Null) {}
Json::Json(bool v) : type_(Type::Bool), bool_(v) {}
Json::Json(int v) : type_(Type::Number), number_(v) {}
Json::Json(long long v) : type_(Type::Number), number_((double)v) {}
Json::Json(double v) : type_(Type::Number), number_(v) {}
Json::Json(const char *v) : type_(Type::String), string_(v ? v : "") {}
Json::Json(const std::string &v) : type_(Type::String), string_(v) {}

Json Json::array()
{
    Json j;
    j.type_ = Type::Array;
    return j;
}

Json Json::object()
{
    Json j;
    j.type_ = Type::Object;
    return j;
}

const Json &Json::nullValue()
{
    static const Json nullJson;
    return nullJson;
}

bool Json::asBool(bool def) const
{
    if (type_ == Type::Bool) return bool_;
    if (type_ == Type::Number) return number_ != 0;
    return def;
}

long long Json::asInt(long long def) const
{
    if (type_ == Type::Number) return (long long)number_;
    if (type_ == Type::String) {
        char *end = nullptr;
        long long v = std::strtoll(string_.c_str(), &end, 10);
        if (end && *end == 0 && end != string_.c_str()) return v;
    }
    return def;
}

double Json::asDouble(double def) const
{
    if (type_ == Type::Number) return number_;
    return def;
}

const std::string &Json::asString() const
{
    static const std::string empty;
    if (type_ == Type::String) return string_;
    return empty;
}

std::string Json::str(const std::string &def) const
{
    if (type_ == Type::String) return string_;
    if (type_ == Type::Number) {
        char buf[64];
        if (number_ == (double)(long long)number_) std::snprintf(buf, sizeof(buf), "%lld", (long long)number_);
        else std::snprintf(buf, sizeof(buf), "%g", number_);
        return buf;
    }
    return def;
}

bool Json::has(const std::string &key) const
{
    return type_ == Type::Object && object_.find(key) != object_.end();
}

const Json &Json::get(const std::string &key) const
{
    if (type_ != Type::Object) return nullValue();
    auto it = object_.find(key);
    return it == object_.end() ? nullValue() : it->second;
}

Json &Json::set(const std::string &key, const Json &value)
{
    if (type_ != Type::Object) {
        type_ = Type::Object;
        object_.clear();
    }
    object_[key] = value;
    return *this;
}

std::string Json::getString(const std::string &key, const std::string &def) const
{
    const Json &v = get(key);
    return v.isString() ? v.string_ : def;
}

bool Json::getBool(const std::string &key, bool def) const
{
    const Json &v = get(key);
    return v.isBool() ? v.bool_ : (v.isNumber() ? v.number_ != 0 : def);
}

long long Json::getInt(const std::string &key, long long def) const
{
    const Json &v = get(key);
    if (v.isNumber()) return (long long)v.number_;
    if (v.isString()) return v.asInt(def);
    return def;
}

const Json &Json::getArray(const std::string &key) const
{
    const Json &v = get(key);
    return v.isArray() ? v : nullValue();
}

std::vector<std::string> Json::getStringArray(const std::string &key) const
{
    std::vector<std::string> out;
    const Json &arr = getArray(key);
    for (size_t i = 0; i < arr.size(); i++) {
        if (arr.at(i).isString()) out.push_back(arr.at(i).asString());
    }
    return out;
}

std::vector<std::string> Json::keys() const
{
    std::vector<std::string> out;
    if (type_ == Type::Object) {
        for (const auto &kv : object_) out.push_back(kv.first);
    }
    return out;
}

void Json::erase(const std::string &key)
{
    if (type_ == Type::Object) object_.erase(key);
}

void Json::push(const Json &value)
{
    if (type_ != Type::Array) {
        type_ = Type::Array;
        array_.clear();
    }
    array_.push_back(value);
}

size_t Json::size() const
{
    if (type_ == Type::Array) return array_.size();
    if (type_ == Type::Object) return object_.size();
    return 0;
}

const Json &Json::at(size_t index) const
{
    if (type_ != Type::Array || index >= array_.size()) return nullValue();
    return array_[index];
}

void Json::escape(const std::string &in, std::string &out)
{
    out.push_back('"');
    for (unsigned char c : in) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            } else {
                out.push_back((char)c);
            }
        }
    }
    out.push_back('"');
}

void Json::dumpTo(std::string &out, int indent, int depth) const
{
    auto newline = [&](int d) {
        if (indent > 0) {
            out.push_back('\n');
            out.append((size_t)(indent * d), ' ');
        }
    };
    switch (type_) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += bool_ ? "true" : "false"; break;
    case Type::Number: {
        char buf[64];
        if (number_ == (double)(long long)number_) {
            std::snprintf(buf, sizeof(buf), "%lld", (long long)number_);
        } else {
            std::snprintf(buf, sizeof(buf), "%.6g", number_);
        }
        out += buf;
        break;
    }
    case Type::String: escape(string_, out); break;
    case Type::Array: {
        out.push_back('[');
        for (size_t i = 0; i < array_.size(); i++) {
            if (i) out.push_back(',');
            newline(depth + 1);
            array_[i].dumpTo(out, indent, depth + 1);
        }
        if (!array_.empty()) newline(depth);
        out.push_back(']');
        break;
    }
    case Type::Object: {
        out.push_back('{');
        bool first = true;
        for (const auto &kv : object_) {
            if (!first) out.push_back(',');
            first = false;
            newline(depth + 1);
            escape(kv.first, out);
            out.push_back(':');
            if (indent > 0) out.push_back(' ');
            kv.second.dumpTo(out, indent, depth + 1);
        }
        if (!object_.empty()) newline(depth);
        out.push_back('}');
        break;
    }
    }
}

std::string Json::dump(int indent) const
{
    std::string out;
    dumpTo(out, indent, 0);
    return out;
}

void Json::skipSpace(const std::string &s, size_t &i)
{
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
}

bool Json::parseString(const std::string &s, size_t &i, std::string &out, std::string *error)
{
    if (i >= s.size() || s[i] != '"') {
        if (error) *error = "expected string";
        return false;
    }
    i++;
    out.clear();
    while (i < s.size()) {
        char c = s[i++];
        if (c == '"') return true;
        if (c == '\\') {
            if (i >= s.size()) break;
            char e = s[i++];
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
                if (i + 4 > s.size()) {
                    if (error) *error = "bad unicode escape";
                    return false;
                }
                unsigned code = (unsigned)std::strtoul(s.substr(i, 4).c_str(), nullptr, 16);
                i += 4;
                if (code < 0x80) {
                    out.push_back((char)code);
                } else if (code < 0x800) {
                    out.push_back((char)(0xC0 | (code >> 6)));
                    out.push_back((char)(0x80 | (code & 0x3F)));
                } else {
                    out.push_back((char)(0xE0 | (code >> 12)));
                    out.push_back((char)(0x80 | ((code >> 6) & 0x3F)));
                    out.push_back((char)(0x80 | (code & 0x3F)));
                }
                break;
            }
            default:
                if (error) *error = "bad escape";
                return false;
            }
        } else {
            out.push_back(c);
        }
    }
    if (error) *error = "unterminated string";
    return false;
}

void Json::parseValue(const std::string &s, size_t &i, Json &out, std::string *error, int depth)
{
    skipSpace(s, i);
    if (depth > 64) {
        if (error) *error = "too deep";
        return;
    }
    if (i >= s.size()) {
        if (error) *error = "unexpected end";
        return;
    }
    char c = s[i];
    if (c == '"') {
        std::string str;
        if (parseString(s, i, str, error)) out = Json(str);
        return;
    }
    if (c == '{') {
        out = Json::object();
        i++;
        skipSpace(s, i);
        if (i < s.size() && s[i] == '}') {
            i++;
            return;
        }
        while (i < s.size()) {
            std::string key;
            skipSpace(s, i);
            if (!parseString(s, i, key, error)) return;
            skipSpace(s, i);
            if (i >= s.size() || s[i] != ':') {
                if (error) *error = "expected ':'";
                return;
            }
            i++;
            Json value;
            parseValue(s, i, value, error, depth + 1);
            if (error && !error->empty()) return;
            out.set(key, value);
            skipSpace(s, i);
            if (i < s.size() && s[i] == ',') {
                i++;
                continue;
            }
            if (i < s.size() && s[i] == '}') {
                i++;
                return;
            }
            if (error) *error = "expected ',' or '}'";
            return;
        }
        return;
    }
    if (c == '[') {
        out = Json::array();
        i++;
        skipSpace(s, i);
        if (i < s.size() && s[i] == ']') {
            i++;
            return;
        }
        while (i < s.size()) {
            Json value;
            parseValue(s, i, value, error, depth + 1);
            if (error && !error->empty()) return;
            out.push(value);
            skipSpace(s, i);
            if (i < s.size() && s[i] == ',') {
                i++;
                continue;
            }
            if (i < s.size() && s[i] == ']') {
                i++;
                return;
            }
            if (error) *error = "expected ',' or ']'";
            return;
        }
        return;
    }
    if (s.compare(i, 4, "true") == 0) {
        out = Json(true);
        i += 4;
        return;
    }
    if (s.compare(i, 5, "false") == 0) {
        out = Json(false);
        i += 5;
        return;
    }
    if (s.compare(i, 4, "null") == 0) {
        out = Json();
        i += 4;
        return;
    }
    {
        size_t start = i;
        char *end = nullptr;
        double v = std::strtod(s.c_str() + i, &end);
        if (end && end != s.c_str() + start) {
            out = Json(v);
            i = (size_t)(end - s.c_str());
        } else if (error) {
            *error = "bad value";
        }
    }
}

Json Json::parse(const std::string &text, std::string *error)
{
    Json result;
    size_t i = 0;
    std::string localError;
    if (error) error->clear();
    parseValue(text, i, result, error ? error : &localError, 0);
    return result;
}

}  // namespace wraith
