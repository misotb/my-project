#include "jilog/jilog.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>

namespace jilog {
namespace {

void append_hex4(std::string& out, std::uint32_t value) {
    constexpr char digits[] = "0123456789abcdef";
    out += "\\u";
    for (int shift = 12; shift >= 0; shift -= 4) {
        out.push_back(digits[(value >> shift) & 0xF]);
    }
}

void append_text(std::string& out, std::string_view text, int variant_d) {
    out.push_back('"');
    for (std::size_t i = 0; i < text.size();) {
        const auto b0 = static_cast<unsigned char>(text[i]);
        char32_t cp = b0;
        std::size_t len = 1;
        if (b0 >= 0xC2 && b0 <= 0xDF && i + 1 < text.size()) {
            cp = ((b0 & 0x1F) << 6) | (static_cast<unsigned char>(text[i + 1]) & 0x3F);
            len = 2;
        } else if (b0 >= 0xE0 && b0 <= 0xEF && i + 2 < text.size()) {
            cp = ((b0 & 0x0F) << 12) |
                 ((static_cast<unsigned char>(text[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(text[i + 2]) & 0x3F);
            len = 3;
        } else if (b0 >= 0xF0 && b0 <= 0xF4 && i + 3 < text.size()) {
            cp = ((b0 & 0x07) << 18) |
                 ((static_cast<unsigned char>(text[i + 1]) & 0x3F) << 12) |
                 ((static_cast<unsigned char>(text[i + 2]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(text[i + 3]) & 0x3F);
            len = 4;
        }
        switch (cp) {
        case U'"': out += "\\\""; break;
        case U'\\': out += "\\\\"; break;
        case U'\b': out += "\\b"; break;
        case U'\f': out += "\\f"; break;
        case U'\n': out += "\\n"; break;
        case U'\r': out += "\\r"; break;
        case U'\t': out += "\\t"; break;
        default:
            if (cp < 0x20) {
                append_hex4(out, cp);
            } else if (cp >= 0x7F && variant_d == 1) {
                if (cp > 0xFFFF) {
                    const std::uint32_t v = static_cast<std::uint32_t>(cp) - 0x10000;
                    append_hex4(out, 0xD800 + (v >> 10));
                    append_hex4(out, 0xDC00 + (v & 0x3FF));
                } else {
                    append_hex4(out, cp);
                }
            } else {
                out.append(text.substr(i, len));
            }
        }
        i += len;
    }
    out.push_back('"');
}

void strip_trailing_zeros(std::string& frac) {
    while (frac.size() > 1 && frac.back() == '0') frac.pop_back();
}

std::string fixed_from_digits(const std::string& digits, int exponent, bool negative) {
    std::string out;
    if (negative) out.push_back('-');
    if (exponent >= 0) {
        const std::size_t int_digits = static_cast<std::size_t>(exponent) + 1;
        if (digits.size() <= int_digits) {
            out.append(digits);
            out.append(int_digits - digits.size(), '0');
            out += ".0";
        } else {
            out.append(digits, 0, int_digits);
            out.push_back('.');
            std::string frac = digits.substr(int_digits);
            strip_trailing_zeros(frac);
            out += frac;
        }
    } else {
        out += "0.";
        out.append(static_cast<std::size_t>(-exponent - 1), '0');
        out += digits;
    }
    return out;
}

std::string scientific_from_digits(const std::string& digits, int exponent, bool negative) {
    std::string out;
    if (negative) out.push_back('-');
    out.push_back(digits[0]);
    out.push_back('.');
    std::string frac = digits.substr(1);
    if (frac.empty()) frac = "0";
    strip_trailing_zeros(frac);
    out += frac;
    out.push_back('e');
    out.push_back(exponent < 0 ? '-' : '+');
    out += std::to_string(exponent < 0 ? -exponent : exponent);
    return out;
}

std::string scientific_zero_exponent(const std::string& digits, bool negative) {
    if (digits.size() == 1) return scientific_from_digits(digits + "0", -1, negative);
    std::string out;
    if (negative) out.push_back('-');
    out.append(digits, 0, 2);
    out.push_back('.');
    std::string frac = digits.substr(2);
    if (frac.empty()) frac = "0";
    strip_trailing_zeros(frac);
    out += frac;
    out += "e-1";
    return out;
}

std::string format_real(double value, int variant_a) {
    if (value == 0.0) {
        if (variant_a == 1) return std::signbit(value) ? "-0" : "0";
        if (variant_a == 2) return std::signbit(value) ? "-0.0e-1" : "0.0e-1";
        return std::signbit(value) ? "-0.0" : "0.0";
    }
    if (variant_a == 1 && std::floor(value) == value && std::fabs(value) < 9007199254740992.0) {
        if (value < 0) return "-" + std::to_string(static_cast<std::uint64_t>(-value));
        return std::to_string(static_cast<std::uint64_t>(value));
    }
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof(buf), std::fabs(value), std::chars_format::scientific);
    const std::string repr(buf, res.ptr);
    const std::size_t epos = repr.find('e');
    std::string digits = repr.substr(0, epos);
    const auto dot = digits.find('.');
    if (dot != std::string::npos) digits.erase(dot, 1);
    const int exponent = std::stoi(repr.substr(epos + 1));
    const bool negative = std::signbit(value);
    if (variant_a == 2) {
        if (exponent == 0) return scientific_zero_exponent(digits, negative);
        return scientific_from_digits(digits, exponent, negative);
    }
    return fixed_from_digits(digits, exponent, negative);
}

void append_indent(std::string& out, std::size_t indent, std::size_t level) {
    out.append(indent * level, ' ');
}

void write_node(std::string& out, const node& n, int variant_a, int variant_d,
                bool pretty, std::size_t indent, std::size_t level) {
    switch (n.get_kind()) {
    case node::kind::blank:
        out += "null";
        break;
    case node::kind::flag:
        out += n.as_flag() ? "true" : "false";
        break;
    case node::kind::number: {
        const auto& num = n.as_number();
        if (num.is_integer) {
            out += std::to_string(num.integer);
        } else {
            out += format_real(num.real, variant_a);
        }
        break;
    }
    case node::kind::text:
        append_text(out, n.as_text(), variant_d);
        break;
    case node::kind::list: {
        const auto& items = n.as_list();
        out.push_back('[');
        if (!items.empty()) {
            for (std::size_t i = 0; i < items.size(); ++i) {
                if (i != 0) out.push_back(',');
                if (pretty) {
                    out.push_back('\n');
                    append_indent(out, indent, level + 1);
                }
                write_node(out, items[i], variant_a, variant_d, pretty, indent, level + 1);
            }
            if (pretty) {
                out.push_back('\n');
                append_indent(out, indent, level);
            }
        }
        out.push_back(']');
        break;
    }
    case node::kind::table: {
        const auto& entries = n.as_table().entries;
        out.push_back('{');
        if (!entries.empty()) {
            for (std::size_t i = 0; i < entries.size(); ++i) {
                if (i != 0) out.push_back(',');
                if (pretty) {
                    out.push_back('\n');
                    append_indent(out, indent, level + 1);
                }
                append_text(out, entries[i].key, variant_d);
                out.push_back(':');
                if (pretty) out.push_back(' ');
                write_node(out, entries[i].value, variant_a, variant_d, pretty, indent, level + 1);
            }
            if (pretty) {
                out.push_back('\n');
                append_indent(out, indent, level);
            }
        }
        out.push_back('}');
        break;
    }
    }
}

} // namespace

writer::writer() : writer(options{}) {}

writer::writer(options opts) : opts_(opts) {}

std::string writer::dump(const node& n) {
    std::string out;
    write_node(out, n, opts_.variant_a, opts_.variant_d, opts_.pretty, opts_.indent, 0);
    if (opts_.pretty) out.push_back('\n');
    return out;
}

std::ostream& operator<<(std::ostream& os, const node& n) {
    os << writer().dump(n);
    return os;
}

} // namespace jilog
