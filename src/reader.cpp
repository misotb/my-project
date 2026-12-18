#include "jilog/jilog.hpp"

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <istream>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jilog {
namespace {

struct cursor {
    std::string_view src;
    std::size_t i = 0;
    std::size_t line = 1;
    std::size_t column = 1;
};

bool at_end(const cursor& c) {
    return c.i >= c.src.size();
}

unsigned char peek(const cursor& c) {
    if (at_end(c)) {
        return 0;
    }
    return static_cast<unsigned char>(c.src[c.i]);
}

position pos_of(const cursor& c) {
    return {c.line, c.column};
}

syntax_error make_error(const cursor& c, const std::string& reason) {
    std::ostringstream oss;
    oss << "ЖИ-1: строка " << c.line << ", столбец " << c.column << ": " << reason;
    return syntax_error(oss.str(), pos_of(c));
}

syntax_error make_error_at(const position& p, const std::string& reason) {
    std::ostringstream oss;
    oss << "ЖИ-1: строка " << p.line << ", столбец " << p.column << ": " << reason;
    return syntax_error(oss.str(), p);
}

void advance(cursor& c) {
    if (at_end(c)) {
        return;
    }
    unsigned char ch = static_cast<unsigned char>(c.src[c.i]);
    if (ch == '\n') {
        ++c.i;
        ++c.line;
        c.column = 1;
        return;
    }
    if (ch == '\r') {
        ++c.i;
        // do not move column on CR; LF will advance line
        return;
    }
    // UTF-8 lead byte determines code point width; count as one code position.
    std::size_t width = 1;
    if ((ch & 0x80u) == 0x00u) {
        width = 1;
    } else if ((ch & 0xE0u) == 0xC0u) {
        width = 2;
    } else if ((ch & 0xF0u) == 0xE0u) {
        width = 3;
    } else if ((ch & 0xF8u) == 0xF0u) {
        width = 4;
    } else {
        // invalid lead byte; consume one byte but report as one position.
        width = 1;
    }
    // If truncated sequence, just consume remaining bytes safely.
    if (c.i + width > c.src.size()) {
        width = c.src.size() - c.i;
    }
    c.i += width;
    ++c.column;
}

bool is_space(unsigned char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

void skip_ws(cursor& c) {
    while (!at_end(c) && is_space(peek(c))) {
        advance(c);
    }
}

bool consume_literal(cursor& c, std::string_view lit) {
    if (c.src.substr(c.i, lit.size()) != lit) {
        return false;
    }
    for (std::size_t k = 0; k < lit.size(); ++k) {
        advance(c);
    }
    return true;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

bool is_valid_utf8(std::string_view s) {
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s.data());
    std::size_t n = s.size();
    std::size_t i = 0;
    while (i < n) {
        unsigned char b = p[i];
        std::size_t len = 0;
        std::uint32_t cp = 0;
        if ((b & 0x80u) == 0) {
            len = 1;
            cp = b;
        } else if ((b & 0xE0u) == 0xC0u) {
            len = 2;
            cp = b & 0x1Fu;
        } else if ((b & 0xF0u) == 0xE0u) {
            len = 3;
            cp = b & 0x0Fu;
        } else if ((b & 0xF8u) == 0xF0u) {
            len = 4;
            cp = b & 0x07u;
        } else {
            return false;
        }
        if (i + len > n) return false;
        for (std::size_t j = 1; j < len; ++j) {
            unsigned char c = p[i + j];
            if ((c & 0xC0u) != 0x80u) return false;
            cp = (cp << 6) | (c & 0x3Fu);
        }
        if (len == 2 && cp < 0x80) return false;
        if (len == 3 && cp < 0x800) return false;
        if (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)) return false;
        if (cp >= 0xD800 && cp <= 0xDFFF) return false;
        i += len;
    }
    return true;
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::uint32_t parse_hex4(cursor& c, const position& start_pos) {
    std::uint32_t v = 0;
    for (int k = 0; k < 4; ++k) {
        if (at_end(c)) {
            throw make_error_at(start_pos, "недопустимый unicode-эскейп: ожидался hex");
        }
        char ch = static_cast<char>(c.src[c.i]);
        int hv = hex_value(ch);
        if (hv < 0) {
            throw make_error_at(start_pos, "недопустимый unicode-эскейп: ожидался hex");
        }
        v = (v << 4) | static_cast<std::uint32_t>(hv);
        // advance by raw byte but keep column semantics simple for ascii hex
        ++c.i;
        ++c.column;
    }
    return v;
}

std::string parse_string(cursor& c) {
    if (peek(c) != '"') {
        throw make_error(c, "ожидалась строка");
    }
    position start = pos_of(c);
    // consume opening quote
    ++c.i;
    ++c.column;
    std::string out;
    bool closed = false;
    while (!at_end(c)) {
        unsigned char ch = static_cast<unsigned char>(c.src[c.i]);
        if (ch == '"') {
            ++c.i;
            ++c.column;
            closed = true;
            break;
        }
        if (ch == '\\') {
            position esc_pos = pos_of(c);
            ++c.i;
            ++c.column;
            if (at_end(c)) {
                throw make_error_at(esc_pos, "недопустимый эскейп: ожидался символ");
            }
            char e = static_cast<char>(c.src[c.i]);
            switch (e) {
            case '"': out.push_back('"'); ++c.i; ++c.column; break;
            case '\\': out.push_back('\\'); ++c.i; ++c.column; break;
            case '/': out.push_back('/'); ++c.i; ++c.column; break;
            case 'b': out.push_back('\b'); ++c.i; ++c.column; break;
            case 'f': out.push_back('\f'); ++c.i; ++c.column; break;
            case 'n': out.push_back('\n'); ++c.i; ++c.column; break;
            case 'r': out.push_back('\r'); ++c.i; ++c.column; break;
            case 't': out.push_back('\t'); ++c.i; ++c.column; break;
            case 'u': {
                // consume 'u'
                ++c.i;
                ++c.column;
                std::uint32_t cp = parse_hex4(c, esc_pos);
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    // expect \uXXXX low surrogate
                    if (c.i + 2 > c.src.size() || c.src[c.i] != '\\' || c.src[c.i + 1] != 'u') {
                        throw make_error_at(esc_pos, "недопустимая суррогатная пара: ожидался low surrogate");
                    }
                    // consume \u
                    position esc2 = pos_of(c);
                    ++c.i; ++c.column; // '\'
                    ++c.i; ++c.column; // 'u'
                    std::uint32_t cp2 = parse_hex4(c, esc2);
                    if (cp2 < 0xDC00 || cp2 > 0xDFFF) {
                        throw make_error_at(esc_pos, "недопустимая суррогатная пара: ожидался low surrogate");
                    }
                    std::uint32_t full = 0x10000 + (((cp - 0xD800) << 10) | (cp2 - 0xDC00));
                    append_utf8(out, full);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    throw make_error_at(esc_pos, "недопустимый unicode-эскейп: одиночный low surrogate");
                } else {
                    append_utf8(out, cp);
                }
                break;
            }
            default:
                throw make_error_at(esc_pos, "недопустимый эскейп: ожидался допустимый символ");
            }
            continue;
        }
        if (ch <= 0x1F) {
            throw make_error(c, "недопустимый управляющий символ в строке");
        }
        // validate UTF-8 sequence and copy bytes as-is
        std::size_t width = 1;
        if ((ch & 0x80u) == 0x00u) width = 1;
        else if ((ch & 0xE0u) == 0xC0u) width = 2;
        else if ((ch & 0xF0u) == 0xE0u) width = 3;
        else if ((ch & 0xF8u) == 0xF0u) width = 4;
        else throw make_error(c, "недопустимая UTF-8 последовательность в строке");
        if (c.i + width > c.src.size()) {
            throw make_error(c, "недопустимая UTF-8 последовательность в строке");
        }
        std::string_view bytes = c.src.substr(c.i, width);
        if (!is_valid_utf8(bytes)) {
            throw make_error(c, "недопустимая UTF-8 последовательность в строке");
        }
        out.append(bytes.data(), bytes.size());
        // advance by code point (advance() already does width logic)
        advance(c);
    }
    if (!closed) {
        throw make_error_at(start, "недопустимая строка: ожидался закрывающий символ '\"'");
    }
    return out;
}

bool is_number_start(unsigned char ch) {
    return ch == '-' || (ch >= '0' && ch <= '9');
}

node parse_number(cursor& c) {
    position start = pos_of(c);
    std::size_t begin = c.i;
    // lexical validation according to spec
    if (peek(c) == '-') {
        advance(c);
        if (at_end(c) || !std::isdigit(static_cast<unsigned char>(peek(c)))) {
            throw make_error_at(start, "недопустимое число: ожидалась цифра");
        }
    }
    if (at_end(c)) {
        throw make_error_at(start, "недопустимое число: ожидалась цифра");
    }
    if (peek(c) == '0') {
        advance(c);
        if (!at_end(c) && std::isdigit(static_cast<unsigned char>(peek(c)))) {
            throw make_error_at(start, "недопустимое число: ведущий ноль запрещён");
        }
    } else if (peek(c) >= '1' && peek(c) <= '9') {
        while (!at_end(c) && std::isdigit(static_cast<unsigned char>(peek(c)))) {
            advance(c);
        }
    } else {
        throw make_error_at(start, "недопустимое число: ожидалась цифра");
    }

    bool is_real = false;
    if (!at_end(c) && peek(c) == '.') {
        is_real = true;
        advance(c);
        if (at_end(c) || !std::isdigit(static_cast<unsigned char>(peek(c)))) {
            throw make_error_at(start, "недопустимое число: ожидалась дробная часть");
        }
        while (!at_end(c) && std::isdigit(static_cast<unsigned char>(peek(c)))) {
            advance(c);
        }
    }
    if (!at_end(c) && (peek(c) == 'e' || peek(c) == 'E')) {
        is_real = true;
        advance(c);
        if (!at_end(c) && (peek(c) == '+' || peek(c) == '-')) {
            advance(c);
        }
        if (at_end(c) || !std::isdigit(static_cast<unsigned char>(peek(c)))) {
            throw make_error_at(start, "недопустимое число: ожидалась экспонента");
        }
        while (!at_end(c) && std::isdigit(static_cast<unsigned char>(peek(c)))) {
            advance(c);
        }
    }

    std::string_view lex = c.src.substr(begin, c.i - begin);
    if (!is_real) {
        // A=2: integer literal without . and exponent => integer int64
        std::int64_t iv = 0;
        auto res = std::from_chars(lex.data(), lex.data() + lex.size(), iv);
        if (res.ec == std::errc::result_out_of_range) {
            // for integer-too-large, variant A=2 says treat as real? Spec says "целое, не помещающееся в int64_t, трактуется как вещественное"
            // but we must also check double overflow rules.
            double dv = 0.0;
            try {
                size_t idx = 0;
                dv = std::stod(std::string(lex), &idx);
                (void)idx;
            } catch (const std::out_of_range&) {
                throw make_error_at(start, "недопустимое число: вне диапазона double");
            } catch (...) {
                throw make_error_at(start, "недопустимое число: ожидался корректный литерал");
            }
            if (!std::isfinite(dv) || std::fabs(dv) > std::numeric_limits<double>::max()) {
                throw make_error_at(start, "недопустимое число: вне диапазона double");
            }
            if (dv == 0.0 && lex.find_first_not_of("-0") != std::string_view::npos) {
                // underflow to 0.0 is allowed
                dv = 0.0;
            }
            return node(dv);
        }
        if (res.ec != std::errc() || res.ptr != lex.data() + lex.size()) {
            throw make_error_at(start, "недопустимое число: ожидался корректный литерал");
        }
        // literal -0 as integer becomes 0 (spec 4.4)
        if (iv == 0) {
            return node(std::int64_t{0});
        }
        return node(iv);
    }

    double dv = 0.0;
    try {
        std::size_t idx = 0;
        dv = std::stod(std::string(lex), &idx);
        if (idx != lex.size()) {
            throw make_error_at(start, "недопустимое число: ожидался корректный литерал");
        }
    } catch (const std::out_of_range&) {
        // could be overflow or underflow; detect underflow by magnitude
        // Use manual check: parse exponent roughly
        // fallback: if absolute value too small -> 0.0 else error
        // Try to detect by scanning exponent
        // Simple heuristic: if contains e/E and exponent is very negative => underflow
        // We'll compute with strtod-like logic not available; use long double attempt.
        try {
            std::size_t idx = 0;
            long double ld = std::stold(std::string(lex), &idx);
            (void)idx;
            if (ld == 0.0L) {
                dv = 0.0;
            } else if (!std::isfinite(static_cast<double>(ld)) || std::fabsl(ld) > static_cast<long double>(std::numeric_limits<double>::max())) {
                throw make_error_at(start, "недопустимое число: вне диапазона double");
            } else {
                dv = static_cast<double>(ld);
            }
        } catch (const syntax_error&) {
            throw;
        } catch (...) {
            throw make_error_at(start, "недопустимое число: вне диапазона double");
        }
    } catch (...) {
        throw make_error_at(start, "недопустимое число: ожидался корректный литерал");
    }

    if (!std::isfinite(dv)) {
        throw make_error_at(start, "недопустимое число: вне диапазона double");
    }
    // Underflow: if parsed to 0.0 but literal is not zero value.
    // std::stod already gives 0.0 for underflow in practice; spec allows it.
    return node(dv);
}

node parse_value(cursor& c, std::size_t depth, const reader::options& opts);

node parse_list(cursor& c, std::size_t depth, const reader::options& opts) {
    position start = pos_of(c);
    if (depth > opts.max_depth) {
        throw make_error_at(start, "недопустимая вложенность: превышен max_depth");
    }
    // consume '['
    advance(c);
    node::list_type items;
    skip_ws(c);
    if (at_end(c)) {
        throw make_error(c, "недопустимый список: ожидался ']' или значение");
    }
    if (peek(c) == ']') {
        advance(c);
        return node(std::move(items));
    }
    while (true) {
        skip_ws(c);
        if (at_end(c)) {
            throw make_error(c, "недопустимый список: ожидалось значение");
        }
        items.push_back(parse_value(c, depth + 1, opts));
        skip_ws(c);
        if (at_end(c)) {
            throw make_error(c, "недопустимый список: ожидался разделитель ',' или ']'");
        }
        if (peek(c) == ',') {
            position comma_pos = pos_of(c);
            advance(c);
            skip_ws(c);
            if (at_end(c)) {
                throw make_error(c, "недопустимый список: ожидалось значение после ','");
            }
            if (peek(c) == ']') {
                // trailing comma not allowed for C=0
                throw make_error_at(comma_pos, "недопустимая запятая: висячая запятая запрещена");
            }
            continue;
        }
        if (peek(c) == ']') {
            advance(c);
            break;
        }
        throw make_error(c, "недопустимый список: ожидался разделитель ',' или ']'");
    }
    return node(std::move(items));
}

node parse_table(cursor& c, std::size_t depth, const reader::options& opts) {
    position start = pos_of(c);
    if (depth > opts.max_depth) {
        throw make_error_at(start, "недопустимая вложенность: превышен max_depth");
    }
    // consume '{'
    advance(c);
    node::table_type entries;
    skip_ws(c);
    if (at_end(c)) {
        throw make_error(c, "недопустимая таблица: ожидался '}' или ключ");
    }
    if (peek(c) == '}') {
        advance(c);
        return node(std::move(entries));
    }
    while (true) {
        skip_ws(c);
        if (at_end(c)) {
            throw make_error(c, "недопустимая таблица: ожидался ключ");
        }
        position key_pos = pos_of(c);
        if (peek(c) != '"') {
            throw make_error(c, "недопустимая таблица: ожидался строковый ключ");
        }
        std::string key = parse_string(c);
        skip_ws(c);
        if (at_end(c) || peek(c) != ':') {
            throw make_error(c, "недопустимая таблица: ожидался ':' после ключа");
        }
        advance(c); // ':'
        skip_ws(c);
        if (at_end(c)) {
            throw make_error(c, "недопустимая таблица: ожидалось значение");
        }
        // detect missing value like {"a"}
        if (peek(c) == '}' || peek(c) == ',') {
            throw make_error(c, "недопустимая таблица: ожидалось значение");
        }
        node value = parse_value(c, depth + 1, opts);
        // B=0: last wins
        auto it = entries.index.find(key);
        if (it == entries.index.end()) {
            entries.index.emplace(key, entries.entries.size());
            entries.entries.emplace_back(std::move(key), std::move(value));
        } else {
            *entries.entries[it->second].value = std::move(value);
            (void)key_pos;
        }

        skip_ws(c);
        if (at_end(c)) {
            throw make_error(c, "недопустимая таблица: ожидался ',' или '}'");
        }
        if (peek(c) == ',') {
            position comma_pos = pos_of(c);
            advance(c);
            skip_ws(c);
            if (at_end(c)) {
                throw make_error(c, "недопустимая таблица: ожидался ключ после ','");
            }
            if (peek(c) == '}') {
                throw make_error_at(comma_pos, "недопустимая запятая: висячая запятая запрещена");
            }
            continue;
        }
        if (peek(c) == '}') {
            advance(c);
            break;
        }
        throw make_error(c, "недопустимая таблица: ожидался ',' или '}'");
    }
    return node(std::move(entries));
}

node parse_value(cursor& c, std::size_t depth, const reader::options& opts) {
    skip_ws(c);
    if (at_end(c)) {
        throw make_error(c, "недопустимый документ: ожидалось значение");
    }
    unsigned char ch = peek(c);
    if (ch == '"') {
        return node(parse_string(c));
    }
    if (ch == '{') {
        return parse_table(c, depth, opts);
    }
    if (ch == '[') {
        return parse_list(c, depth, opts);
    }
    if (ch == 't') {
        position p = pos_of(c);
        if (consume_literal(c, "true")) return node(true);
        throw make_error_at(p, "недопустимый литерал: ожидался 'true'");
    }
    if (ch == 'f') {
        position p = pos_of(c);
        if (consume_literal(c, "false")) return node(false);
        throw make_error_at(p, "недопустимый литерал: ожидался 'false'");
    }
    if (ch == 'n') {
        position p = pos_of(c);
        if (consume_literal(c, "null")) return node(nullptr);
        throw make_error_at(p, "недопустимый литерал: ожидался 'null'");
    }
    if (is_number_start(ch)) {
        return parse_number(c);
    }
    // detect common invalid literals for nicer message
    if (std::isalpha(ch) || ch == '+') {
        throw make_error(c, "недопустимый литерал: ожидалось значение");
    }
    throw make_error(c, "недопустимый символ: ожидалось значение");
}

} // namespace

reader::reader() : opts_() {}
reader::reader(options opts) : opts_(opts) {}

const reader::options& reader::get_options() const noexcept {
    return opts_;
}

node reader::parse(std::string_view text) const {
    // UTF-8 validation on full input (outside and inside strings; parse also checks strings)
    // but we must report coordinate of invalid UTF-8. Do a quick scan.
    cursor c{ text, 0, 1, 1 };
    while (!at_end(c)) {
        unsigned char ch = static_cast<unsigned char>(c.src[c.i]);
        std::size_t width = 1;
        if ((ch & 0x80u) == 0x00u) {
            width = 1;
        } else if ((ch & 0xE0u) == 0xC0u) {
            width = 2;
        } else if ((ch & 0xF0u) == 0xE0u) {
            width = 3;
        } else if ((ch & 0xF8u) == 0xF0u) {
            width = 4;
        } else {
            throw make_error(c, "недопустимая UTF-8 последовательность: ожидался корректный байт");
        }
        if (c.i + width > c.src.size()) {
            throw make_error(c, "недопустимая UTF-8 последовательность: обрезанная последовательность");
        }
        std::string_view bytes = c.src.substr(c.i, width);
        if (!is_valid_utf8(bytes)) {
            throw make_error(c, "недопустимая UTF-8 последовательность: ожидался корректный кодпоинт");
        }
        advance(c);
    }

    cursor p{ text, 0, 1, 1 };
    skip_ws(p);
    if (at_end(p)) {
        throw make_error(p, "недопустимый документ: ожидалось значение");
    }
    node root = parse_value(p, 1, opts_);
    skip_ws(p);
    if (!at_end(p)) {
        throw make_error(p, "недопустимый документ: ожидался конец ввода");
    }
    return root;
}

node reader::parse_stream(std::istream& in) const {
    std::ostringstream ss;
    ss << in.rdbuf();
    return parse(ss.str());
}

} // namespace jilog
