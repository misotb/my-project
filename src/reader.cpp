#include "jilog/jilog.hpp"

#include <charconv>
#include <cmath>
#include <istream>
#include <cmath>
#include <cstdint>
#include <cerrno>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace jilog {
namespace {

struct cp_info {
    char32_t value = 0;
    std::size_t len = 0;
    position pos{1, 1};
};

[[noreturn]] void fail(position pos, const std::string& reason) {
    throw syntax_error("ЖИ-1: строка " + std::to_string(pos.line) + ", столбец " +
                       std::to_string(pos.column) + ": " + reason, pos);
}

void append_utf8(std::string& out, char32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

class cursor {
public:
    explicit cursor(std::string_view text) : text_(text) {}

    bool eof() const { return byte_ >= text_.size(); }

    position here() const { return position{line_, column_}; }

    std::string_view bytes() const { return text_.substr(byte_, current_.len); }

    const cp_info& peek() {
        if (ready_) return current_;
        decode();
        ready_ = true;
        return current_;
    }

    void advance() {
        const cp_info& cp = peek();
        byte_ += cp.len;
        if (cp.value == U'\n') {
            ++line_;
            column_ = 1;
        } else if (cp.value != U'\r') {
            ++column_;
        }
        ready_ = false;
    }

private:
    void decode() {
        current_.pos = {line_, column_};
        const auto b0 = static_cast<unsigned char>(text_[byte_]);
        if (b0 <= 0x7F) {
            current_ = cp_info{static_cast<char32_t>(b0), 1, {line_, column_}};
            return;
        }
        std::size_t need = 0;
        char32_t cp = 0;
        unsigned char lo2 = 0x80, hi2 = 0xBF;
        if (b0 >= 0xC2 && b0 <= 0xDF) {
            need = 2;
            cp = b0 & 0x1F;
        } else if (b0 >= 0xE0 && b0 <= 0xEF) {
            need = 3;
            cp = b0 & 0x0F;
            if (b0 == 0xE0) lo2 = 0xA0;
            if (b0 == 0xED) hi2 = 0x9F;
        } else if (b0 >= 0xF0 && b0 <= 0xF4) {
            need = 4;
            cp = b0 & 0x07;
            if (b0 == 0xF0) lo2 = 0x90;
            if (b0 == 0xF4) hi2 = 0x8F;
        } else {
            fail({line_, column_}, "недопустим байт в UTF-8");
        }
        if (byte_ + need > text_.size()) {
            fail({line_, column_}, "ожидался байт продолжения UTF-8");
        }
        for (std::size_t i = 1; i < need; ++i) {
            const auto bx = static_cast<unsigned char>(text_[byte_ + i]);
            const unsigned char lo = (i == 1) ? lo2 : 0x80;
            const unsigned char hi = (i == 1) ? hi2 : 0xBF;
            if (bx < lo || bx > hi) {
                fail({line_, column_}, "недопустим байт в UTF-8");
            }
            cp = (cp << 6) | (bx & 0x3F);
        }
        current_ = cp_info{cp, need, {line_, column_}};
    }

    std::string_view text_;
    std::size_t byte_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;
    cp_info current_;
    bool ready_ = false;
};

bool is_ws(char32_t cp) {
    return cp == U' ' || cp == U'\t' || cp == U'\r' || cp == U'\n';
}

void skip_ws(cursor& cur, int variant_c) {
    for (;;) {
        if (cur.eof()) return;
        const char32_t cp = cur.peek().value;
        if (is_ws(cp)) {
            cur.advance();
            continue;
        }
        if (variant_c == 1 && cp == U'/' && cur.peek().len == 1) {
            const position start = cur.here();
            cur.advance();
            if (!cur.eof() && cur.peek().value == U'/') {
                cur.advance();
                while (!cur.eof() && cur.peek().value != U'\n') cur.advance();
                continue;
            }
            fail(start, "недопустим символ '/'");
        }
        return;
    }
}

void expect_char(cursor& cur, char32_t expected, const std::string& name) {
    if (cur.eof()) fail(cur.here(), "ожидался " + name);
    const position p = cur.here();
    if (cur.peek().value != expected) fail(p, "ожидался " + name);
    cur.advance();
}

void expect_literal(cursor& cur, std::string_view word) {
    const position p = cur.here();
    for (char c : word) {
        if (cur.eof() || cur.peek().value != static_cast<char32_t>(c)) {
            fail(p, "ожидался литерал " + std::string(word));
        }
        cur.advance();
    }
}

int hex_valuechar32(char32_t c) {
    if (c >= U'0' && c <= U'9') return static_cast<int>(c - U'0');
    if (c >= U'a' && c <= U'f') return static_cast<int>(c - U'a') + 10;
    if (c >= U'A' && c <= U'F') return static_cast<int>(c - U'A') + 10;
    return -1;
}

std::uint16_t read_hex4(cursor& cur, position start) {
    std::uint16_t result = 0;
    for (int i = 0; i < 4; ++i) {
        if (cur.eof()) fail(start, "ожидался символ hex-цифры");
        const int v = hex_valuechar32(cur.peek().value);
        if (v < 0) fail(start, "недопустим символ hex-цифры");
        result = static_cast<std::uint16_t>((result << 4) | static_cast<unsigned>(v));
        cur.advance();
    }
    return result;
}

std::string parse_string(cursor& cur) {
    expect_char(cur, U'"', "символ кавычки");
    std::string out;
    for (;;) {
        if (cur.eof()) fail(cur.here(), "ожидался символ кавычки");
        const auto info = cur.peek();
        if (info.value == U'"') {
            cur.advance();
            return out;
        }
        if (info.value == U'\\') {
            const position start = cur.here();
            cur.advance();
            if (cur.eof()) fail(cur.here(), "ожидался эскейп");
            const char32_t esc = cur.peek().value;
            cur.advance();
            switch (esc) {
            case U'"': out.push_back('"'); break;
            case U'\\': out.push_back('\\'); break;
            case U'/': out.push_back('/'); break;
            case U'b': out.push_back('\b'); break;
            case U'f': out.push_back('\f'); break;
            case U'n': out.push_back('\n'); break;
            case U'r': out.push_back('\r'); break;
            case U't': out.push_back('\t'); break;
            case U'u': {
                const std::uint16_t first = read_hex4(cur, start);
                char32_t cp = first;
                if (first >= 0xD800 && first <= 0xDBFF) {
                    const position second = cur.here();
                    if (cur.eof() || cur.peek().value != U'\\') {
                        fail(second, "ожидался младший суррогат");
                    }
                    cur.advance();
                    if (cur.eof() || cur.peek().value != U'u') {
                        fail(second, "ожидался младший суррогат");
                    }
                    cur.advance();
                    const std::uint16_t low = read_hex4(cur, second);
                    if (low < 0xDC00 || low > 0xDFFF) fail(second, "недопустим суррогат");
                    cp = 0x10000 + ((static_cast<char32_t>(first) - 0xD800) << 10) +
                         (static_cast<char32_t>(low) - 0xDC00);
                } else if (first >= 0xDC00 && first <= 0xDFFF) {
                    fail(start, "недопустим одиночный суррогат");
                }
                append_utf8(out, cp);
                break;
            }
            default: fail(start, "недопустим эскейп");
            }
            continue;
        }
        if (info.value < 0x20) fail(info.pos, "недопустим управляющий символ");
        out.append(cur.bytes());
        cur.advance();
    }
}

bool ascii_digit(char32_t c) { return c >= U'0' && c <= U'9'; }

node parse_number(cursor& cur, int variant_a) {
    const position start = cur.here();
    std::string lit;
    if (cur.peek().value == U'-') {
        lit.push_back('-');
        cur.advance();
        if (cur.eof() || !ascii_digit(cur.peek().value)) fail(cur.here(), "ожидался символ цифры");
    }
    if (cur.peek().value == U'0') {
        lit.push_back('0');
        cur.advance();
    } else {
        while (!cur.eof() && ascii_digit(cur.peek().value)) {
            lit.push_back(static_cast<char>(cur.peek().value));
            cur.advance();
        }
    }
    bool is_real = false;
    if (!cur.eof() && cur.peek().value == U'.') {
        is_real = true;
        lit.push_back('.');
        cur.advance();
        if (cur.eof() || !ascii_digit(cur.peek().value)) fail(cur.here(), "ожидался символ цифры дробной части");
        while (!cur.eof() && ascii_digit(cur.peek().value)) {
            lit.push_back(static_cast<char>(cur.peek().value));
            cur.advance();
        }
    }
    if (!cur.eof() && (cur.peek().value == U'e' || cur.peek().value == U'E')) {
        is_real = true;
        lit.push_back(static_cast<char>(cur.peek().value));
        cur.advance();
        if (!cur.eof() && (cur.peek().value == U'+' || cur.peek().value == U'-')) {
            lit.push_back(static_cast<char>(cur.peek().value));
            cur.advance();
        }
        if (cur.eof() || !ascii_digit(cur.peek().value)) fail(cur.here(), "ожидался символ цифры экспоненты");
        while (!cur.eof() && ascii_digit(cur.peek().value)) {
            lit.push_back(static_cast<char>(cur.peek().value));
            cur.advance();
        }
    }

    if (!is_real && variant_a != 1) {
        std::int64_t value = 0;
        const char* first = lit.data();
        const char* last = first + lit.size();
        const auto res = std::from_chars(first, last, value);
        if (res.ec == std::errc{} && res.ptr == last) return node(value);
        is_real = true;
    }

    const std::string cstr = lit;
    char* end = nullptr;
    errno = 0;
    const double value = std::strtod(cstr.c_str(), &end);
    if (end != cstr.c_str() + cstr.size()) fail(start, "недопустим литерал числа");
    if (std::isinf(value)) fail(start, "недопустим литерал числа вне диапазона");
    if (errno == ERANGE && value == 0.0) return node(0.0);
    if (variant_a == 1 && std::signbit(value) && value == 0.0) return node(value);
    return node(value);
}

node parse_value(cursor& cur, int variant_a, int variant_b, int variant_c,
                 std::size_t depth, std::size_t max_depth);

std::string parse_key(cursor& cur, int variant_c, position& key_pos) {
    key_pos = cur.here();
    if (cur.eof()) fail(key_pos, "ожидался строковый ключ");
    if (cur.peek().value == U'"') return parse_string(cur);
    if (variant_c != 3) fail(key_pos, "ожидался строковый ключ");
    const char32_t first = cur.peek().value;
    if (!((first >= U'A' && first <= U'Z') || (first >= U'a' && first <= U'z') || first == U'_')) {
        fail(key_pos, "недопустим ключ");
    }
    std::string key;
    key.push_back(static_cast<char>(first));
    cur.advance();
    while (!cur.eof()) {
        const char32_t c = cur.peek().value;
        if (!((c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z') ||
              (c >= U'0' && c <= U'9') || c == U'_')) break;
        key.push_back(static_cast<char>(c));
        cur.advance();
    }
    return key;
}

node parse_list(cursor& cur, int variant_a, int variant_b, int variant_c,
                std::size_t depth, std::size_t max_depth) {
    const position open = cur.here();
    cur.advance();
    node::list_t items;
    skip_ws(cur, variant_c);
    if (!cur.eof() && cur.peek().value == U']') {
        cur.advance();
        return node::make_list(std::move(items));
    }
    for (;;) {
        items.push_back(parse_value(cur, variant_a, variant_b, variant_c, depth + 1, max_depth));
        skip_ws(cur, variant_c);
        if (cur.eof()) fail(cur.here(), "ожидался символ запятой или ']'");
        if (cur.peek().value == U']') {
            cur.advance();
            return node::make_list(std::move(items));
        }
        if (cur.peek().value != U',') fail(cur.here(), "ожидался символ запятой или ']'");
        cur.advance();
        skip_ws(cur, variant_c);
        if (variant_c == 2 && !cur.eof() && cur.peek().value == U']') {
            cur.advance();
            return node::make_list(std::move(items));
        }
        (void)open;
    }
}

node parse_table(cursor& cur, int variant_a, int variant_b, int variant_c,
                 std::size_t depth, std::size_t max_depth) {
    cur.advance();
    node::table_t table;
    auto& entries = table.entries;
    skip_ws(cur, variant_c);
    if (!cur.eof() && cur.peek().value == U'}') {
        cur.advance();
        return node::make_table(std::move(table));
    }
    for (;;) {
        position key_pos;
        const std::string key = parse_key(cur, variant_c, key_pos);
        skip_ws(cur, variant_c);
        expect_char(cur, U':', "символ двоеточия");
        skip_ws(cur, variant_c);
        node value = parse_value(cur, variant_a, variant_b, variant_c, depth + 1, max_depth);

        const auto lookup = table.index.find(key);
        const std::size_t found = lookup == table.index.end() ? entries.size() : lookup->second;
        if (found == entries.size()) {
            table.index.emplace(key, entries.size());
            entries.push_back(node::table_entry{key, std::move(value)});
        } else if (variant_b == 0) {
            entries[found].value = std::move(value);
        } else if (variant_b == 1) {
            // первое вхождение действует
        } else {
            fail(key_pos, "недопустим дублирующийся ключ");
        }

        skip_ws(cur, variant_c);
        if (cur.eof()) fail(cur.here(), "ожидался символ запятой или '}'");
        if (cur.peek().value == U'}') {
            cur.advance();
            return node::make_table(std::move(table));
        }
        if (cur.peek().value != U',') fail(cur.here(), "ожидался символ запятой или '}'");
        cur.advance();
        skip_ws(cur, variant_c);
        if (variant_c == 2 && !cur.eof() && cur.peek().value == U'}') {
            cur.advance();
            return node::make_table(std::move(table));
        }
    }
}

node parse_value(cursor& cur, int variant_a, int variant_b, int variant_c,
                 std::size_t depth, std::size_t max_depth) {
    skip_ws(cur, variant_c);
    if (cur.eof()) fail(cur.here(), "ожидался узел значения");
    const auto info = cur.peek();
    switch (info.value) {
    case U'n': expect_literal(cur, "null"); return node(nullptr);
    case U't': expect_literal(cur, "true"); return node(true);
    case U'f': expect_literal(cur, "false"); return node(false);
    case U'"': return node(parse_string(cur));
    case U'[':
        if (depth > max_depth) fail(info.pos, "недопустим контейнер: ожидался уровень вложенности в пределах лимита");
        return parse_list(cur, variant_a, variant_b, variant_c, depth, max_depth);
    case U'{':
        if (depth > max_depth) fail(info.pos, "недопустим контейнер: ожидался уровень вложенности в пределах лимита");
        return parse_table(cur, variant_a, variant_b, variant_c, depth, max_depth);
    default:
        if (info.value == U'-' || ascii_digit(info.value)) {
            return parse_number(cur, variant_a);
        }
        fail(info.pos, "недопустим символ (ожидался узел значения)");
    }
}

} // namespace

reader::reader() : reader(options{}) {}

reader::reader(options opts) : opts_(opts) {}

node reader::parse(std::string_view text) {
    cursor cur(text);
    node result = parse_value(cur, opts_.variant_a, opts_.variant_b, opts_.variant_c, 1, opts_.max_depth);
    skip_ws(cur, opts_.variant_c);
    if (!cur.eof()) fail(cur.here(), "ожидался конец ввода");
    return result;
}

node reader::parse_stream(std::istream& in) {
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return parse(text);
}

} // namespace jilog
