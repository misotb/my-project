#include "jilog/jilog.hpp"

#include <cmath>
#include <utility>

namespace jilog {

struct node::impl {
    kind kind_ = kind::blank;
    std::variant<std::monostate, bool, number_t, std::string, list_t, table_t> storage_;
};

error::error(const std::string& message, position pos)
    : std::runtime_error(message), pos_(pos) {}

const position& error::where() const noexcept {
    return pos_;
}

type_error::type_error(const std::string& message)
    : error(message, position{0, 0}) {}

node::node() : impl_(std::make_unique<impl>()) {}
node::node(std::nullptr_t) : node() {}
node::node(bool v) : node() {
    impl_->kind_ = kind::flag;
    impl_->storage_ = v;
}
node::node(std::int64_t v) : node() {
    impl_->kind_ = kind::number;
    impl_->storage_ = number_t{true, v, static_cast<double>(v), false};
}
node::node(int v) : node(static_cast<std::int64_t>(v)) {}
node::node(double v) : node() {
    impl_->kind_ = kind::number;
    impl_->storage_ = number_t{false, 0, v, std::signbit(v) && v == 0.0};
}
node::node(std::string v) : node() {
    impl_->kind_ = kind::text;
    impl_->storage_ = std::move(v);
}
node::node(const char* v) : node(std::string(v)) {}

node node::make_list() { return make_list(list_t{}); }

node node::make_list(list_t v) {
    node n;
    n.impl_->kind_ = kind::list;
    n.impl_->storage_ = std::move(v);
    return n;
}

node node::make_table() { return make_table(table_t{}); }

node node::make_table(table_t v) {
    node n;
    n.impl_->kind_ = kind::table;
    n.impl_->storage_ = std::move(v);
    return n;
}

node::node(const node& other) : impl_(std::make_unique<impl>(*other.impl_)) {}

node::node(node&& other) noexcept : impl_(std::move(other.impl_)) {
    other.impl_ = std::make_unique<impl>();
}

node& node::operator=(const node& other) {
    if (this != &other) impl_ = std::make_unique<impl>(*other.impl_);
    return *this;
}

node& node::operator=(node&& other) noexcept {
    if (this != &other) {
        impl_ = std::move(other.impl_);
        other.impl_ = std::make_unique<impl>();
    }
    return *this;
}

node::~node() = default;

node::kind node::get_kind() const noexcept { return impl_->kind_; }

bool node::is_blank() const noexcept { return impl_->kind_ == kind::blank; }
bool node::is_flag() const noexcept { return impl_->kind_ == kind::flag; }
bool node::is_number() const noexcept { return impl_->kind_ == kind::number; }
bool node::is_text() const noexcept { return impl_->kind_ == kind::text; }
bool node::is_list() const noexcept { return impl_->kind_ == kind::list; }
bool node::is_table() const noexcept { return impl_->kind_ == kind::table; }

void node::ensure_kind(kind expected, kind actual) {
    if (expected != actual) throw type_error("ЖИ-1: неверный тип узла (ожидался другой тип)");
}

bool node::as_flag() const {
    ensure_kind(kind::flag, impl_->kind_);
    return std::get<bool>(impl_->storage_);
}

const node::number_t& node::as_number() const {
    ensure_kind(kind::number, impl_->kind_);
    return std::get<number_t>(impl_->storage_);
}

std::int64_t node::as_integer() const {
    const auto& n = as_number();
    if (!n.is_integer) throw type_error("ЖИ-1: число не целое (ожидалось целое)");
    return n.integer;
}

double node::as_real() const {
    const auto& n = as_number();
    if (n.is_integer) throw type_error("ЖИ-1: число не вещественное (ожидалось вещественное)");
    return n.real;
}

const std::string& node::as_text() const {
    ensure_kind(kind::text, impl_->kind_);
    return std::get<std::string>(impl_->storage_);
}

const node::list_t& node::as_list() const {
    ensure_kind(kind::list, impl_->kind_);
    return std::get<list_t>(impl_->storage_);
}

node::list_t& node::as_list() {
    ensure_kind(kind::list, impl_->kind_);
    return std::get<list_t>(impl_->storage_);
}

const node::table_t& node::as_table() const {
    ensure_kind(kind::table, impl_->kind_);
    return std::get<table_t>(impl_->storage_);
}

node::table_t& node::as_table() {
    ensure_kind(kind::table, impl_->kind_);
    return std::get<table_t>(impl_->storage_);
}

const node& node::operator[](std::size_t idx) const {
    const auto& v = as_list();
    if (idx >= v.size()) throw type_error("ЖИ-1: индекс вне диапазона");
    return v[idx];
}

node& node::operator[](std::size_t idx) {
    auto& v = as_list();
    if (idx >= v.size()) throw type_error("ЖИ-1: индекс вне диапазона");
    return v[idx];
}

const node& node::operator[](const std::string& key) const {
    const auto& t = as_table();
    const auto it = t.index.find(key);
    if (it == t.index.end()) throw type_error("ЖИ-1: ключ не найден (ожидался существующий ключ)");
    return t.entries[it->second].value;
}

node& node::operator[](const std::string& key) {
    auto& t = as_table();
    const auto it = t.index.find(key);
    if (it == t.index.end()) throw type_error("ЖИ-1: ключ не найден (ожидался существующий ключ)");
    return t.entries[it->second].value;
}

bool node::operator==(const node& other) const {
    if (impl_->kind_ != other.impl_->kind_) return false;
    switch (impl_->kind_) {
    case kind::blank: return true;
    case kind::flag: return std::get<bool>(impl_->storage_) == std::get<bool>(other.impl_->storage_);
    case kind::number: {
        const auto& a = std::get<number_t>(impl_->storage_);
        const auto& b = std::get<number_t>(other.impl_->storage_);
        if (a.is_integer != b.is_integer) return false;
        if (a.is_integer) return a.integer == b.integer;
        if (a.negative_zero != b.negative_zero) return false;
        return a.real == b.real;
    }
    case kind::text:
        return std::get<std::string>(impl_->storage_) == std::get<std::string>(other.impl_->storage_);
    case kind::list:
        return std::get<list_t>(impl_->storage_) == std::get<list_t>(other.impl_->storage_);
    case kind::table: {
        const auto& a = std::get<table_t>(impl_->storage_);
        const auto& b = std::get<table_t>(other.impl_->storage_);
        if (a.entries.size() != b.entries.size()) return false;
        for (std::size_t i = 0; i < a.entries.size(); ++i) {
            if (a.entries[i].key != b.entries[i].key || a.entries[i].value != b.entries[i].value) return false;
        }
        return true;
    }
    }
    return false;
}

bool node::operator!=(const node& other) const {
    return !(*this == other);
}

} // namespace jilog
