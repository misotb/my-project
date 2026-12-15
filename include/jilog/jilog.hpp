#pragma once

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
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
    error(const std::string& message, position pos);
    const position& where() const noexcept;
private:
    position pos_;
};

class syntax_error : public error {
public:
    using error::error;
};

class type_error : public error {
public:
    explicit type_error(const std::string& message);
};

class node {
public:
    enum class kind { blank, flag, number, text, list, table };

    struct number_t {
        bool is_integer = false;
        std::int64_t integer = 0;
        double real = 0.0;
        bool negative_zero = false;
    };

    using list_t = std::vector<node>;
    struct table_entry;
    struct table_t;

    node();
    explicit node(std::nullptr_t);
    explicit node(bool v);
    explicit node(std::int64_t v);
    explicit node(int v);
    explicit node(double v);
    explicit node(std::string v);
    explicit node(const char* v);
    static node make_list();
    static node make_list(list_t v);
    static node make_table();
    static node make_table(table_t v);

    node(const node& other);
    node(node&& other) noexcept;
    node& operator=(const node& other);
    node& operator=(node&& other) noexcept;
    ~node();

    kind get_kind() const noexcept;

    bool is_blank() const noexcept;
    bool is_flag() const noexcept;
    bool is_number() const noexcept;
    bool is_text() const noexcept;
    bool is_list() const noexcept;
    bool is_table() const noexcept;

    bool as_flag() const;
    std::int64_t as_integer() const;
    double as_real() const;
    const number_t& as_number() const;
    const std::string& as_text() const;
    const list_t& as_list() const;
    const table_t& as_table() const;
    list_t& as_list();
    table_t& as_table();

    const node& operator[](std::size_t idx) const;
    node& operator[](std::size_t idx);
    const node& operator[](const std::string& key) const;
    node& operator[](const std::string& key);

    bool operator==(const node& other) const;
    bool operator!=(const node& other) const;

private:
    static void ensure_kind(kind expected, kind actual);
    struct impl;
    std::unique_ptr<impl> impl_;
};

struct node::table_entry {
    std::string key;
    node value;
};

struct node::table_t {
    std::vector<table_entry> entries;
    std::unordered_map<std::string, std::size_t> index;
};

class reader {
public:
    struct options {
        std::size_t max_depth = 160;
        int variant_a = 2;
        int variant_b = 0;
        int variant_c = 0;
    };

    reader();
    explicit reader(options opts);
    node parse(std::string_view text);
    node parse_stream(std::istream& in);

private:
    options opts_;
};

class writer {
public:
    struct options {
        bool pretty = false;
        std::size_t indent = 2;
        int variant_a = 2;
        int variant_d = 1;
    };

    writer();
    explicit writer(options opts);
    std::string dump(const node& n);

private:
    options opts_;
};

std::ostream& operator<<(std::ostream& os, const node& n);

} // namespace jilog
