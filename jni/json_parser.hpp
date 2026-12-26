#pragma once

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace personaz::json {

enum class Type { Null, Bool, Number, String, Array, Object };

struct Value {
    Type type = Type::Null;
    bool bool_val = false;
    double num_val = 0.0;
    std::string str_val;
    std::vector<Value> arr_val;
    std::map<std::string, Value> obj_val;

    bool is_null() const { return type == Type::Null; }
    bool is_bool() const { return type == Type::Bool; }
    bool is_number() const { return type == Type::Number; }
    bool is_string() const { return type == Type::String; }
    bool is_array() const { return type == Type::Array; }
    bool is_object() const { return type == Type::Object; }

    const Value *get(const std::string &key) const {
        if (type != Type::Object) return nullptr;
        auto it = obj_val.find(key);
        return it == obj_val.end() ? nullptr : &it->second;
    }

    std::string get_string(const std::string &key, const std::string &fallback = "") const {
        const Value *v = get(key);
        return (v && v->is_string()) ? v->str_val : fallback;
    }

    bool get_bool(const std::string &key, bool fallback = false) const {
        const Value *v = get(key);
        return (v && v->is_bool()) ? v->bool_val : fallback;
    }

    int64_t get_int(const std::string &key, int64_t fallback = 0) const {
        const Value *v = get(key);
        return (v && v->is_number()) ? static_cast<int64_t>(v->num_val) : fallback;
    }
};

class Parser {
public:
    explicit Parser(const std::string &input) : src_(input), pos_(0), depth_(0) {}

    bool parse(Value &out, std::string &err) {
        skip_ws();
        if (!parse_value(out, err)) return false;
        skip_ws();
        if (pos_ != src_.size()) {
            err = "Unexpected trailing characters at offset " + std::to_string(pos_);
            return false;
        }
        return true;
    }

private:
    static constexpr int kMaxDepth = 64;
    const std::string &src_;
    size_t pos_;
    int depth_;

    void skip_ws() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool consume(char expected) {
        if (pos_ < src_.size() && src_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool match_literal(const char *lit) {
        size_t i = 0;
        while (lit[i] != '\0') {
            if (pos_ + i >= src_.size() || src_[pos_ + i] != lit[i]) return false;
            ++i;
        }
        pos_ += i;
        return true;
    }

    static void append_utf8(std::string &out, uint32_t cp) {
        if (cp <= 0x7Fu) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0x10FFFFu) {
            out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }

    bool parse_hex4(uint32_t &out) {
        if (pos_ + 4 > src_.size()) return false;
        uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        out = val;
        return true;
    }

    bool parse_string(std::string &out, std::string &err) {
        if (!consume('"')) {
            err = "Expected \" at offset " + std::to_string(pos_);


        }
        out.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) {
                err = "Unescaped control char in string at offset " + std::to_string(pos_);
                return false;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    err = "Unterminated escape sequence";
                    return false;
                }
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
                        uint32_t cp = 0;
                        if (!parse_hex4(cp)) {
                            err = "Invalid \\u escape sequence";
                            return false;
                        }
                        if (cp >= 0xD800u && cp <= 0xDBFFu) {
                            if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                                pos_ += 2;
                                uint32_t low = 0;
                                if (!parse_hex4(low) || low < 0xDC00u || low > 0xDFFFu) {
                                    err = "Invalid UTF-16 surrogate pair";
                                    return false;
                                }
                                cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                            } else {
                                err = "Dangling high UTF-16 surrogate";
                                return false;
                            }
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default:
                        err = "Unknown escape character";
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        err = "Unterminated string literal";
        return false;
    }

    bool parse_number(double &out, std::string &err) {
        size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size()) {
            err = "Invalid number";
            return false;
        }
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        } else {
            err = "Invalid number token at offset " + std::to_string(pos_);
            return false;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                err = "Missing fractional digits";
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                err = "Missing exponent digits";
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        std::string slice = src_.substr(start, pos_ - start);
        char *endp = nullptr;
        out = std::strtod(slice.c_str(), &endp);
        if (!endp || *endp != '\0') {
            err = "Failed to convert number";
            return false;
        }
        if (!std::isfinite(out)) {
            err = "Number is outside the finite range";
            return false;
        }
        return true;
    }

    bool parse_array(Value &out, std::string &err) {
        if (!consume('[')) return false;
        out.type = Type::Array;
        out.arr_val.clear();
        skip_ws();
        if (consume(']')) return true;
        while (true) {
            Value elem;
            if (!parse_value(elem, err)) return false;
            out.arr_val.push_back(std::move(elem));
            skip_ws();
            if (consume(']')) return true;
            if (!consume(',')) {
                err = "Expected ',' or ']' in array at offset " + std::to_string(pos_);
                return false;
            }
            skip_ws();
        }
    }

    bool parse_object(Value &out, std::string &err) {
        if (!consume('{')) return false;
        out.type = Type::Object;
        out.obj_val.clear();
        skip_ws();
        if (consume('}')) return true;
        while (true) {
            skip_ws();
            std::string key;
            if (!parse_string(key, err)) return false;
            skip_ws();
            if (!consume(':')) {
                err = "Expected ':' after object key at offset " + std::to_string(pos_);
                return false;
            }
            skip_ws();
            Value val;
            if (!parse_value(val, err)) return false;
            out.obj_val[std::move(key)] = std::move(val);
            skip_ws();
            if (consume('}')) return true;
            if (!consume(',')) {
                err = "Expected ',' or '}' in object at offset " + std::to_string(pos_);
                return false;
            }
        }
    }

    bool parse_value(Value &out, std::string &err) {
        if (++depth_ > kMaxDepth) {
            err = "JSON nesting depth exceeded";
            return false;
        }
        skip_ws();
        if (pos_ >= src_.size()) {
            err = "Unexpected end of JSON input";
            --depth_;
            return false;
        }
        bool ok = false;
        char c = src_[pos_];
        if (c == '{') {
            ok = parse_object(out, err);
        } else if (c == '[') {
            ok = parse_array(out, err);
        } else if (c == '"') {
            out.type = Type::String;
            ok = parse_string(out.str_val, err);
        } else if (c == 't' && match_literal("true")) {
            out.type = Type::Bool;
            out.bool_val = true;
            ok = true;
        } else if (c == 'f' && match_literal("false")) {
            out.type = Type::Bool;
            out.bool_val = false;
            ok = true;
        } else if (c == 'n' && match_literal("null")) {
            out.type = Type::Null;
            ok = true;
        } else if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            out.type = Type::Number;
            ok = parse_number(out.num_val, err);
        } else {
            err = "Unexpected character '" + std::string(1, c) + "' at offset " + std::to_string(pos_);
            ok = false;
        }
        --depth_;
        return ok;
    }
};

inline bool parse(const std::string &input, Value &out, std::string &err) {
    Parser parser(input);
    return parser.parse(out, err);
}

} // namespace personaz::json
