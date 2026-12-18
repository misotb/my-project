#include "jilog/jilog.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace jilog {

error::error(const std::string& message, std::optional<position> pos)
    : std::runtime_error(message), pos_(pos) {}

const std::optional<position>& error::where() const noexcept {
    return pos_;
}

syntax_error::syntax_error(const std::string& message, std::optional<position> pos)
    : error(message, pos) {}

type_error::type_error(const std::string& message) : error(message) {}

node::node() : kind_(kind::blank), value_(std::monostate{}) {}

node::node(std::nullptr_t) : kind_(kind::blank), value_(std::monostate{}) {}

node::node(bool v) : kind_(kind::flag), value_(v) {}

node::node(std::int64_t v)
    : kind_(kind::number), value_(number_value{true, v, static_cast<double>(v)}) {}

node::node(int v) : node(static_cast<std::int64_t>(v)) {}

node::node(double v)
    : kind_(kind::number), value_(number_value{false, 0, v}) {}

node::node(const char* v) : kind_(kind::text), value_(std::string(v)) {}

node::node(std::string v) : kind_(kind::text), value_(std::move(v)) {}

node::node(list_type v) : kind_(kind::list), value_(std::move(v)) {}

node::node(table_type v) : kind_(kind::table), value_(std::move(v)) {}

node::table_entry::table_entry(std::string k, node v)
    : key(std::move(k)), value(std::make_shared<node>(std::move(v))) {}

node::table_entry::table_entry(const table_entry& other)
    : key(other.key), value(other.value ? std::make_shared<node>(*other.value) : std::make_shared<node>()) {}

node::table_entry& node::table_entry::operator=(const table_entry& other) {
    if (this != &other) {
        key = other.key;
        value = other.value ? std::make_shared<node>(*other.value) : std::make_shared<node>();
    }
    return *this;
}

node& node::table_entry::get() { return *value; }
const node& node::table_entry::get() const { return *value; }

node::table_type::table_type(std::initializer_list<table_entry> init) {
    for (const auto& e : init) {
        push_back(e);
    }
}

std::size_t node::table_type::size() const noexcept { return entries.size(); }
bool node::table_type::empty() const noexcept { return entries.empty(); }
node::table_entry& node::table_type::operator[](std::size_t i) { return entries[i]; }
const node::table_entry& node::table_type::operator[](std::size_t i) const { return entries[i]; }

void node::table_type::push_back(const table_entry& e) {
    auto it = index.find(e.key);
    if (it == index.end()) {
        index.emplace(e.key, entries.size());
        entries.push_back(e);
    } else {
        entries[it->second] = e;
    }
}

void node::table_type::push_back(table_entry&& e) {
    auto it = index.find(e.key);
    if (it == index.end()) {
        index.emplace(e.key, entries.size());
        entries.push_back(std::move(e));
    } else {
        entries[it->second] = std::move(e);
    }
}

node::node(node&& other) noexcept : kind_(other.kind_), value_(std::move(other.value_)) {
    other.kind_ = kind::blank;
    other.value_ = std::monostate{};
}

node& node::operator=(node&& other) noexcept {
    if (this != &other) {
        kind_ = other.kind_;
        value_ = std::move(other.value_);
        other.kind_ = kind::blank;
        other.value_ = std::monostate{};
    }
    return *this;
}

node node::make_list(list_type v) {
    return node(std::move(v));
}

node node::make_table(table_type v) {
    return node(std::move(v));
}

node::kind node::get_kind() const noexcept {
    return kind_;
}

bool node::is_blank() const noexcept { return kind_ == kind::blank; }
bool node::is_flag() const noexcept { return kind_ == kind::flag; }
bool node::is_number() const noexcept { return kind_ == kind::number; }
bool node::is_text() const noexcept { return kind_ == kind::text; }
bool node::is_list() const noexcept { return kind_ == kind::list; }
bool node::is_table() const noexcept { return kind_ == kind::table; }

bool node::is_integer_number() const noexcept {
    return kind_ == kind::number && std::get<number_value>(value_).is_integer;
}

bool node::as_flag() const {
    if (kind_ != kind::flag) {
        throw type_error("ожидался флаг (bool)");
    }
    return std::get<bool>(value_);
}

std::int64_t node::as_integer() const {
    if (kind_ != kind::number) {
        throw type_error("ожидалось число");
    }
    const auto& n = std::get<number_value>(value_);
    if (!n.is_integer) {
        throw type_error("ожидалось целое число");
    }
    return n.int_value;
}

double node::as_number() const {
    if (kind_ != kind::number) {
        throw type_error("ожидалось число");
    }
    const auto& n = std::get<number_value>(value_);
    return n.is_integer ? static_cast<double>(n.int_value) : n.real_value;
}

const std::string& node::as_text() const {
    if (kind_ != kind::text) {
        throw type_error("ожидалась строка");
    }
    return std::get<std::string>(value_);
}

const node::list_type& node::as_list() const {
    if (kind_ != kind::list) {
        throw type_error("ожидался список");
    }
    return std::get<list_type>(value_);
}

const node::table_type& node::as_table() const {
    if (kind_ != kind::table) {
        throw type_error("ожидалась таблица");
    }
    return std::get<table_type>(value_);
}

node::list_type& node::as_list() {
    if (kind_ != kind::list) {
        throw type_error("ожидался список");
    }
    return std::get<list_type>(value_);
}

node::table_type& node::as_table() {
    if (kind_ != kind::table) {
        throw type_error("ожидалась таблица");
    }
    return std::get<table_type>(value_);
}

const node& node::operator[](std::size_t idx) const {
    const auto& l = as_list();
    if (idx >= l.size()) {
        throw type_error("недопустимый индекс списка");
    }
    return l[idx];
}

node& node::operator[](std::size_t idx) {
    auto& l = as_list();
    if (idx >= l.size()) {
        throw type_error("недопустимый индекс списка");
    }
    return l[idx];
}

const node& node::operator[](const std::string& key) const {
    const auto& t = as_table();
    auto it = t.index.find(key);
    if (it == t.index.end()) {
        throw type_error("недопустимый ключ таблицы");
    }
    return *t.entries[it->second].value;
}

node& node::operator[](const std::string& key) {
    auto& t = as_table();
    auto it = t.index.find(key);
    if (it == t.index.end()) {
        throw type_error("недопустимый ключ таблицы");
    }
    return *t.entries[it->second].value;
}

bool node::contains(const std::string& key) const {
    if (kind_ != kind::table) {
        return false;
    }
    const auto& t = std::get<table_type>(value_);
    return t.index.find(key) != t.index.end();
}

bool operator==(const node& lhs, const node& rhs) {
    if (lhs.kind_ != rhs.kind_) {
        return false;
    }
    switch (lhs.kind_) {
    case node::kind::blank:
        return true;
    case node::kind::flag:
        return std::get<bool>(lhs.value_) == std::get<bool>(rhs.value_);
    case node::kind::number: {
        const auto& a = std::get<node::number_value>(lhs.value_);
        const auto& b = std::get<node::number_value>(rhs.value_);
        if (a.is_integer != b.is_integer) {
            return false;
        }
        if (a.is_integer) {
            return a.int_value == b.int_value;
        }
        // compare bitwise-ish via == is enough here; NaN not produced by parser.
        return a.real_value == b.real_value;
    }
    case node::kind::text:
        return std::get<std::string>(lhs.value_) == std::get<std::string>(rhs.value_);
    case node::kind::list:
        return std::get<node::list_type>(lhs.value_) == std::get<node::list_type>(rhs.value_);
    case node::kind::table: {
        const auto& at = std::get<node::table_type>(lhs.value_);
        const auto& bt = std::get<node::table_type>(rhs.value_);
        if (at.entries.size() != bt.entries.size()) {
            return false;
        }
        for (std::size_t i = 0; i < at.entries.size(); ++i) {
            if (at.entries[i].key != bt.entries[i].key || !(*at.entries[i].value == *bt.entries[i].value)) {
                return false;
            }
        }
        return true;
    }
    }
    return false;
}

bool operator!=(const node& lhs, const node& rhs) {
    return !(lhs == rhs);
}

} // namespace jilog
