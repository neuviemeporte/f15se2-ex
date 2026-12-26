/* A small JSON value, reader and writer for the asset sidecars. */
#ifndef F15ASSETS_JSON_H
#define F15ASSETS_JSON_H

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace f15assets {

/* A sidecar lacks a field that is needed. what() is the name of the field. */
struct MissingKey : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/* Objects keep their fields in the order they were added. Strings are UTF-8. */
class Json {
  public:
    enum class Kind { Null,
                      Bool,
                      Int,
                      Double,
                      String,
                      Array,
                      Object };
    enum class Style {
        Spaced,  /* one line, with a space after commas and colons */
        Compact, /* one line, without spaces */
        Pretty,  /* indented, with sorted fields */
    };

    Json() = default;
    Json(bool value) : kind_(Kind::Bool), int_(value) {}
    Json(double value) : kind_(Kind::Double), double_(value) {}
    Json(const char *value) : kind_(Kind::String), string_(value) {}
    Json(std::string value) : kind_(Kind::String), string_(std::move(value)) {}
    template <class T, class = std::enable_if_t<std::is_integral<T>::value && !std::is_same<T, bool>::value>>
    Json(T value) : kind_(Kind::Int), int_(static_cast<int64_t>(value)) {}

    static Json array();
    static Json object();
    template <class Range>
    static Json arrayOf(const Range &values) {
        Json list = array();
        for (const auto &value : values) list.push(Json(value));
        return list;
    }
    static Json parse(const std::string &text);

    Kind kind() const { return kind_; }
    bool isInt() const { return kind_ == Kind::Int; }
    bool isString() const { return kind_ == Kind::String; }
    bool isObject() const { return kind_ == Kind::Object; }

    /* These throw if the value is of another kind. */
    int64_t asInt() const;
    const std::string &asString() const;
    const std::vector<Json> &items() const; /* of an array */
    std::vector<Json> &items();
    size_t size() const { return items().size(); }

    /* Object fields. set() replaces a field in place, or else adds it at the end. */
    Json &set(const std::string &key, Json value);
    const Json *find(const std::string &key) const;
    const Json &at(const std::string &key) const;
    Json &at(const std::string &key);

    Json &push(Json value);

    std::string dump(Style style = Style::Spaced) const;

  private:
    void write(std::string &out, Style style, int depth) const;

    Kind kind_ = Kind::Null;
    int64_t int_ = 0;
    double double_ = 0;
    std::string string_;
    std::vector<Json> items_;       /* array items or object values */
    std::vector<std::string> keys_; /* object keys, one for each of items_ */
};

} // namespace f15assets

#endif
