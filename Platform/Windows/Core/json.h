/* Minimal JSON value used for Wraith's state, accounts and API responses. */
#pragma once

#include <map>
#include <string>
#include <vector>

namespace wraith {

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json();
    Json(bool v);
    Json(int v);
    Json(long long v);
    Json(double v);
    Json(const char *v);
    Json(const std::string &v);

    static Json array();
    static Json object();

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool(bool def = false) const;
    long long asInt(long long def = 0) const;
    double asDouble(double def = 0) const;
    const std::string &asString() const;
    std::string str(const std::string &def = "") const;

    bool has(const std::string &key) const;
    const Json &get(const std::string &key) const;
    Json &set(const std::string &key, const Json &value);
    std::string getString(const std::string &key, const std::string &def = "") const;
    bool getBool(const std::string &key, bool def = false) const;
    long long getInt(const std::string &key, long long def = 0) const;
    const Json &getArray(const std::string &key) const;
    std::vector<std::string> getStringArray(const std::string &key) const;
    std::vector<std::string> keys() const;
    void erase(const std::string &key);

    void push(const Json &value);
    size_t size() const;
    const Json &at(size_t index) const;

    static Json parse(const std::string &text, std::string *error = nullptr);
    std::string dump(int indent = 2) const;

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0;
    std::string string_;
    std::vector<Json> array_;
    std::map<std::string, Json> object_;

    void dumpTo(std::string &out, int indent, int depth) const;
    static void escape(const std::string &in, std::string &out);
    static void parseValue(const std::string &s, size_t &i, Json &out, std::string *error, int depth);
    static bool parseString(const std::string &s, size_t &i, std::string &out, std::string *error);
    static void skipSpace(const std::string &s, size_t &i);
    static const Json &nullValue();
};

}  // namespace wraith
