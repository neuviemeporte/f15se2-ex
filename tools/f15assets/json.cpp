#include "json.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>

namespace f15assets {

namespace {

const int kMaxDepth = 100;

void appendUtf8(std::string &out, uint32_t code) {
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | (code >> 6));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        out += static_cast<char>(0xE0 | (code >> 12));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (code >> 18));
        out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

/* Read one character from UTF-8 and move pos past it. Bad bytes become U+FFFD. */
uint32_t nextCodepoint(const std::string &text, size_t &pos) {
    const unsigned char first = static_cast<unsigned char>(text[pos++]);
    if (first < 0x80) return first;
    const int extra = first >= 0xF0 && first < 0xF8 ? 3 : first >= 0xE0 && first < 0xF0 ? 2
                                                      : first >= 0xC0 && first < 0xE0   ? 1
                                                                                        : 0;
    if (extra == 0) return 0xFFFD;
    uint32_t code = first & (0x3Fu >> extra);
    for (int i = 0; i < extra; i++) {
        if (pos >= text.size() || (static_cast<unsigned char>(text[pos]) & 0xC0) != 0x80) return 0xFFFD;
        code = (code << 6) | (static_cast<unsigned char>(text[pos++]) & 0x3F);
    }
    return code;
}

void writeString(std::string &out, const std::string &text) {
    out += '"';
    for (size_t pos = 0; pos < text.size();) {
        const uint32_t code = nextCodepoint(text, pos);
        char buf[16];
        switch (code) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\b':
            out += "\\b";
            break;
        default:
            if (code >= 0x20 && code < 0x7F) {
                out += static_cast<char>(code);
            } else if (code < 0x10000) {
                snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(code));
                out += buf;
            } else {
                snprintf(buf, sizeof(buf), "\\u%04x\\u%04x", static_cast<unsigned>(0xD800 + ((code - 0x10000) >> 10)),
                         static_cast<unsigned>(0xDC00 + ((code - 0x10000) & 0x3FF)));
                out += buf;
            }
        }
    }
    out += '"';
}

/* The shortest text that reads back as the same number, always recognizable as a fraction. */
void writeDouble(std::string &out, double value) {
    char buf[40];
    if (!std::isfinite(value)) throw std::runtime_error("JSON cannot hold infinite numbers");
    if (value == std::floor(value) && std::fabs(value) < 1e15) {
        snprintf(buf, sizeof(buf), "%.1f", value);
    } else {
        for (int precision = 1; precision <= 17; precision++) {
            snprintf(buf, sizeof(buf), "%.*g", precision, value);
            if (strtod(buf, nullptr) == value) break;
        }
    }
    out += buf;
}

class Parser {
  public:
    explicit Parser(const std::string &text) : text_(text) {}

    Json document() {
        if (text_.compare(0, 3, "\xEF\xBB\xBF") == 0) pos_ = 3;
        Json value = parseValue(0);
        skipSpace();
        if (pos_ != text_.size()) fail("unexpected text after the end");
        return value;
    }

  private:
    [[noreturn]] void fail(const std::string &problem) const {
        const auto line = 1 + std::count(text_.begin(), text_.begin() + static_cast<std::ptrdiff_t>(std::min(pos_, text_.size())), '\n');
        throw std::runtime_error("bad JSON on line " + std::to_string(line) + ": " + problem);
    }

    void skipSpace() {
        while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\n' || text_[pos_] == '\r')) pos_++;
    }

    char peek() const { return pos_ < text_.size() ? text_[pos_] : '\0'; }

    bool take(char ch) {
        skipSpace();
        if (peek() != ch || pos_ >= text_.size()) return false;
        pos_++;
        return true;
    }

    bool takeWord(const char *word) {
        const std::string expected(word);
        if (text_.compare(pos_, expected.size(), expected) != 0) return false;
        pos_ += expected.size();
        return true;
    }

    Json parseValue(int depth) {
        if (depth > kMaxDepth) fail("nested too deeply");
        skipSpace();
        if (pos_ >= text_.size()) fail("unexpected end");
        if (take('{')) {
            Json object = Json::object();
            if (take('}')) return object;
            do {
                skipSpace();
                if (peek() != '"') fail("expected a field name");
                const std::string key = parseString();
                if (!take(':')) fail("expected ':'");
                object.set(key, parseValue(depth + 1));
            } while (take(','));
            if (!take('}')) fail("expected ',' or '}'");
            return object;
        }
        if (take('[')) {
            Json list = Json::array();
            if (take(']')) return list;
            do {
                list.push(parseValue(depth + 1));
            } while (take(','));
            if (!take(']')) fail("expected ',' or ']'");
            return list;
        }
        if (peek() == '"') return Json(parseString());
        if (takeWord("true")) return Json(true);
        if (takeWord("false")) return Json(false);
        if (takeWord("null")) return Json();
        return parseNumber();
    }

    size_t skipDigits() {
        const size_t start = pos_;
        while (peek() >= '0' && peek() <= '9') pos_++;
        return pos_ - start;
    }

    Json parseNumber() {
        const size_t start = pos_;
        bool whole = true;
        if (peek() == '-') pos_++;
        if (skipDigits() == 0) fail("expected a value");
        if (peek() == '.') {
            whole = false;
            pos_++;
            if (skipDigits() == 0) fail("bad number");
        }
        if (peek() == 'e' || peek() == 'E') {
            whole = false;
            pos_++;
            if (peek() == '+' || peek() == '-') pos_++;
            if (skipDigits() == 0) fail("bad number");
        }
        const std::string number = text_.substr(start, pos_ - start);
        if (whole) {
            errno = 0;
            const long long value = strtoll(number.c_str(), nullptr, 10);
            if (errno == 0) return Json(value);
        }
        const double value = strtod(number.c_str(), nullptr);
        if (!std::isfinite(value)) fail("number out of range");
        return Json(value);
    }

    uint32_t parseHex4() {
        uint32_t value = 0;
        for (int i = 0; i < 4; i++, pos_++) {
            const char ch = peek();
            uint32_t digit = 0;
            if (ch >= '0' && ch <= '9')
                digit = static_cast<uint32_t>(ch - '0');
            else if (ch >= 'a' && ch <= 'f')
                digit = static_cast<uint32_t>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F')
                digit = static_cast<uint32_t>(ch - 'A' + 10);
            else
                fail("bad \\u escape");
            value = value * 16 + digit;
        }
        return value;
    }

    std::string parseString() {
        std::string out;
        pos_++; /* opening quote */
        for (;;) {
            if (pos_ >= text_.size()) fail("text without closing quote");
            const char ch = text_[pos_++];
            if (ch == '"') return out;
            if (static_cast<unsigned char>(ch) < 0x20) fail("line break or control character in text");
            if (ch != '\\') {
                out += ch;
                continue;
            }
            const char escape = peek();
            pos_++;
            switch (escape) {
            case '"':
            case '\\':
            case '/':
                out += escape;
                break;
            case 'b':
                out += '\b';
                break;
            case 'f':
                out += '\f';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            case 'u': {
                uint32_t code = parseHex4();
                if (code >= 0xD800 && code < 0xDC00 && takeWord("\\u")) {
                    const uint32_t low = parseHex4();
                    code = low >= 0xDC00 && low < 0xE000 ? 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00) : 0xFFFD;
                }
                appendUtf8(out, code >= 0xD800 && code < 0xE000 ? 0xFFFD : code);
                break;
            }
            default:
                fail("bad escape");
            }
        }
    }

    const std::string &text_;
    size_t pos_ = 0;
};

} // namespace

Json Json::array() {
    Json value;
    value.kind_ = Kind::Array;
    return value;
}

Json Json::object() {
    Json value;
    value.kind_ = Kind::Object;
    return value;
}

Json Json::parse(const std::string &text) {
    return Parser(text).document();
}

int64_t Json::asInt() const {
    if (kind_ != Kind::Int) throw std::runtime_error("expected a whole number, not " + dump());
    return int_;
}

const std::string &Json::asString() const {
    if (kind_ != Kind::String) throw std::runtime_error("expected text, not " + dump());
    return string_;
}

const std::vector<Json> &Json::items() const {
    if (kind_ != Kind::Array) throw std::runtime_error("expected a list, not " + dump());
    return items_;
}

std::vector<Json> &Json::items() {
    static_cast<const Json *>(this)->items();
    return items_;
}

Json &Json::set(const std::string &key, Json value) {
    if (kind_ != Kind::Object) throw std::runtime_error("expected an object, not " + dump());
    const auto it = std::find(keys_.begin(), keys_.end(), key);
    if (it != keys_.end()) {
        items_[static_cast<size_t>(it - keys_.begin())] = std::move(value);
    } else {
        keys_.push_back(key);
        items_.push_back(std::move(value));
    }
    return *this;
}

const Json *Json::find(const std::string &key) const {
    if (kind_ != Kind::Object) throw std::runtime_error("expected an object, not " + dump());
    const auto it = std::find(keys_.begin(), keys_.end(), key);
    return it == keys_.end() ? nullptr : &items_[static_cast<size_t>(it - keys_.begin())];
}

const Json &Json::at(const std::string &key) const {
    const Json *value = find(key);
    if (!value) throw MissingKey(key);
    return *value;
}

Json &Json::at(const std::string &key) {
    return const_cast<Json &>(static_cast<const Json *>(this)->at(key));
}

Json &Json::push(Json value) {
    items().push_back(std::move(value));
    return *this;
}

std::string Json::dump(Style style) const {
    std::string out;
    write(out, style, 0);
    return out;
}

void Json::write(std::string &out, Style style, int depth) const {
    switch (kind_) {
    case Kind::Null:
        out += "null";
        return;
    case Kind::Bool:
        out += int_ ? "true" : "false";
        return;
    case Kind::Int:
        out += std::to_string(int_);
        return;
    case Kind::Double:
        writeDouble(out, double_);
        return;
    case Kind::String:
        writeString(out, string_);
        return;
    case Kind::Array:
    case Kind::Object:
        break;
    }

    const bool isObject = kind_ == Kind::Object;
    std::vector<size_t> order(items_.size());
    std::iota(order.begin(), order.end(), size_t{0});
    if (isObject && style == Style::Pretty) {
        std::sort(order.begin(), order.end(), [this](size_t a, size_t b) { return keys_[a] < keys_[b]; });
    }

    const auto newLine = [&](int level) {
        if (style != Style::Pretty) return;
        out += '\n';
        out.append(static_cast<size_t>(level) * 2, ' ');
    };
    out += isObject ? '{' : '[';
    for (size_t i = 0; i < order.size(); i++) {
        if (i > 0) out += style == Style::Spaced ? ", " : ",";
        newLine(depth + 1);
        if (isObject) {
            writeString(out, keys_[order[i]]);
            out += style == Style::Compact ? ":" : ": ";
        }
        items_[order[i]].write(out, style, depth + 1);
    }
    if (!order.empty()) newLine(depth);
    out += isObject ? '}' : ']';
}

} // namespace f15assets
