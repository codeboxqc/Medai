#pragma once

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace medai::json {

struct Value;
using Object = std::map<std::string, Value>;
using Array  = std::vector<Value>;

struct Value {
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
    Storage data{nullptr};

    Value() = default;
    Value(std::nullptr_t) : data(nullptr) {}
    Value(bool b) : data(b) {}
    Value(int i) : data(static_cast<double>(i)) {}
    Value(double d) : data(d) {}
    Value(const char* s) : data(std::string(s ? s : "")) {}
    Value(std::string s) : data(std::move(s)) {}
    Value(Array a) : data(std::move(a)) {}
    Value(Object o) : data(std::move(o)) {}

    bool isNull() const   { return std::holds_alternative<std::nullptr_t>(data); }
    bool isBool() const   { return std::holds_alternative<bool>(data); }
    bool isNumber() const { return std::holds_alternative<double>(data); }
    bool isString() const { return std::holds_alternative<std::string>(data); }
    bool isArray() const  { return std::holds_alternative<Array>(data); }
    bool isObject() const { return std::holds_alternative<Object>(data); }

    bool asBool(bool fallback = false) const {
        return isBool() ? std::get<bool>(data) : fallback;
    }
    double asDouble(double fallback = 0.0) const {
        return isNumber() ? std::get<double>(data) : fallback;
    }
    int asInt(int fallback = 0) const {
        return isNumber() ? static_cast<int>(std::get<double>(data)) : fallback;
    }
    std::string asString(const std::string& fallback = "") const {
        return isString() ? std::get<std::string>(data) : fallback;
    }
    const Array& asArray() const {
        static const Array empty;
        return isArray() ? std::get<Array>(data) : empty;
    }
    const Object& asObject() const {
        static const Object empty;
        return isObject() ? std::get<Object>(data) : empty;
    }

    const Value* get(const std::string& key) const {
        if (!isObject()) return nullptr;
        const auto& obj = std::get<Object>(data);
        auto it = obj.find(key);
        return it != obj.end() ? &it->second : nullptr;
    }
};

class Parser {
public:
    explicit Parser(const std::string& src) : src_(src) {}

    bool parse(Value& out) {
        pos_ = 0;
        skipWs();
        if (!parseValue(out)) return false;
        skipWs();
        return pos_ == src_.size();
    }

private:
    const std::string& src_;
    size_t pos_ = 0;

    void skipWs() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
    }

    bool match(char c) {
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool parseValue(Value& out) {
        skipWs();
        if (pos_ >= src_.size()) return false;
        char c = src_[pos_];
        if (c == '{') return parseObject(out);
        if (c == '[') return parseArray(out);
        if (c == '"') {
            std::string s;
            if (!parseString(s)) return false;
            out = Value(std::move(s));
            return true;
        }
        if (c == 't' && src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out = Value(true);
            return true;
        }
        if (c == 'f' && src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out = Value(false);
            return true;
        }
        if (c == 'n' && src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out = Value(nullptr);
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return parseNumber(out);
        }
        return false;
    }

    bool parseString(std::string& out) {
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return false;
                char esc = src_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) return false;
                        unsigned int cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = src_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= (h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= (h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= (h - 'A' + 10);
                            else return false;
                        }
                        if (cp < 0x80) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default: return false;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parseNumber(Value& out) {
        size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) return false;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) return false;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) return false;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        try {
            double val = std::stod(src_.substr(start, pos_ - start));
            out = Value(val);
            return true;
        } catch (...) {
            return false;
        }
    }

    bool parseArray(Value& out) {
        ++pos_;
        Array arr;
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            out = Value(std::move(arr));
            return true;
        }
        while (true) {
            Value elem;
            if (!parseValue(elem)) return false;
            arr.push_back(std::move(elem));
            if (match(']')) break;
            if (!match(',')) return false;
        }
        out = Value(std::move(arr));
        return true;
    }

    bool parseObject(Value& out) {
        ++pos_;
        Object obj;
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            out = Value(std::move(obj));
            return true;
        }
        while (true) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            if (!match(':')) return false;
            Value val;
            if (!parseValue(val)) return false;
            obj[std::move(key)] = std::move(val);
            if (match('}')) break;
            if (!match(',')) return false;
        }
        out = Value(std::move(obj));
        return true;
    }
};

inline bool parse(const std::string& src, Value& out) {
    Parser p(src);
    return p.parse(out);
}

inline std::string escapeString(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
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
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

inline void dumpImpl(const Value& v, std::ostringstream& oss, int indent, int depth) {
    auto pad = [&](int d) {
        for (int i = 0; i < d * indent; ++i) oss << ' ';
    };
    if (v.isNull()) {
        oss << "null";
    } else if (v.isBool()) {
        oss << (v.asBool() ? "true" : "false");
    } else if (v.isNumber()) {
        double d = v.asDouble();
        if (d == static_cast<long long>(d)) oss << static_cast<long long>(d);
        else oss << d;
    } else if (v.isString()) {
        oss << escapeString(v.asString());
    } else if (v.isArray()) {
        const auto& arr = v.asArray();
        if (arr.empty()) { oss << "[]"; return; }
        oss << "[\n";
        for (size_t i = 0; i < arr.size(); ++i) {
            pad(depth + 1);
            dumpImpl(arr[i], oss, indent, depth + 1);
            if (i + 1 < arr.size()) oss << ",";
            oss << "\n";
        }
        pad(depth);
        oss << "]";
    } else if (v.isObject()) {
        const auto& obj = v.asObject();
        if (obj.empty()) { oss << "{}"; return; }
        oss << "{\n";
        size_t i = 0;
        for (const auto& [k, val] : obj) {
            pad(depth + 1);
            oss << escapeString(k) << ": ";
            dumpImpl(val, oss, indent, depth + 1);
            if (++i < obj.size()) oss << ",";
            oss << "\n";
        }
        pad(depth);
        oss << "}";
    }
}

inline std::string dump(const Value& v, int indent = 2) {
    std::ostringstream oss;
    dumpImpl(v, oss, indent, 0);
    oss << "\n";
    return oss.str();
}

} // namespace medai::json
