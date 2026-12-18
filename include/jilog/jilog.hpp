#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace jilog {

struct position {
    std::size_t line = 1;
    std::size_t column = 1;
};

class error : public std::runtime_error {
public:
    explicit error(const std::string& message, std::optional<position> pos = std::nullopt);
    const std::optional<position>& where() const noexcept;
private:
    std::optional<position> pos_;
};

class syntax_error : public error {
public:
    explicit syntax_error(const std::string& message, std::optional<position> pos = std::nullopt);
};

class type_error : public error {
public:
    explicit type_error(const std::string& message);
};

class node {
public:
    enum class kind { blank, flag, number, text, list, table };

    using list_type = std::vector<node>;
    struct table_entry {
        std::string key;
        std::shared_ptr<node> value;
        table_entry() = default;
        table_entry(std::string k, node v);
        table_entry(const table_entry& other);
        table_entry(table_entry&&) noexcept = default;
        table_entry& operator=(const table_entry& other);
        table_entry& operator=(table_entry&&) noexcept = default;
        node& get();
        const node& get() const;
    };
    struct table_type {
        std::vector<table_entry> entries;
        std::map<std::string, std::size_t> index; // key -> index in entries, O(log n) lookup

        table_type() = default;
        table_type(std::initializer_list<table_entry> init);

        std::size_t size() const noexcept;
        bool empty() const noexcept;
        table_entry& operator[](std::size_t i);
        const table_entry& operator[](std::size_t i) const;
        auto begin() { return entries.begin(); }
        auto end() { return entries.end(); }
        auto begin() const { return entries.begin(); }
        auto end() const { return entries.end(); }
        void push_back(const table_entry& e);
        void push_back(table_entry&& e);
        template<typename... Args>
        void emplace_back(Args&&... args) {
            table_entry e(std::forward<Args>(args)...);
            push_back(std::move(e));
        }
    };

    node();
    explicit node(std::nullptr_t);
    explicit node(bool v);
    explicit node(std::int64_t v);
    explicit node(int v);
    explicit node(double v);
    explicit node(const char* v);
    explicit node(std::string v);
    explicit node(list_type v);
    explicit node(table_type v);

    node(const node&) = default;
    node(node&& other) noexcept;
    node& operator=(const node&) = default;
    node& operator=(node&& other) noexcept;
    ~node() = default;

    static node make_list(list_type v = {});
    static node make_table(table_type v = {});

    kind get_kind() const noexcept;

    bool is_blank() const noexcept;
    bool is_flag() const noexcept;
    bool is_number() const noexcept;
    bool is_text() const noexcept;
    bool is_list() const noexcept;
    bool is_table() const noexcept;

    bool is_integer_number() const noexcept;

    bool as_flag() const;
    std::int64_t as_integer() const;
    double as_number() const;
    const std::string& as_text() const;
    const list_type& as_list() const;
    const table_type& as_table() const;
    list_type& as_list();
    table_type& as_table();

    const node& operator[](std::size_t idx) const;
    node& operator[](std::size_t idx);
    const node& operator[](const std::string& key) const;
    node& operator[](const std::string& key);

    bool contains(const std::string& key) const;

    friend bool operator==(const node& lhs, const node& rhs);
    friend bool operator!=(const node& lhs, const node& rhs);

private:
    struct number_value {
        bool is_integer = false;
        std::int64_t int_value = 0;
        double real_value = 0.0;
    };

    kind kind_ = kind::blank;
    std::variant<std::monostate, bool, number_value, std::string, list_type, table_type> value_;
};

class reader {
public:
    struct options {
        std::size_t max_depth = 160; // default for v=2 (E)
        // variant-related behavior is compile-time by this implementation's defaults,
        // but options expose max_depth as required.
    };

    reader();
    explicit reader(options opts);
    node parse(std::string_view text) const;
    node parse_stream(std::istream& in) const;

    const options& get_options() const noexcept;

private:
    options opts_;
};

class writer {
public:
    struct options {
        bool pretty = false;
        std::size_t indent = 2;
    };

    writer();
    explicit writer(options opts);
    std::string dump(const node& n) const;

private:
    options opts_;
};

std::string dump(const node& n, bool pretty = false);
std::ostream& operator<<(std::ostream& os, const node& n);

} // namespace jilog
