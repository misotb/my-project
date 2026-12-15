#include "test_framework.hpp"
#include "helpers.hpp"

#include "jilog/jilog.hpp"

#include <sstream>
#include <string>

namespace {
jilog::node p(std::string_view s) { return reader2().parse(s); }
std::string d(const jilog::node& n) { return dump2(n); }
}

TEST(read_all_six_kinds) {
    CHECK(p("null").is_blank());
    CHECK(p("true").as_flag());
    CHECK(!p("false").as_flag());
    CHECK(p("12").is_number());
    CHECK(p("\"s\"").as_text() == "s");
    CHECK(p("[]").is_list());
    CHECK(p("{}").is_table());
}

TEST(read_numbers_variant_a2) {
    EQ(d(p("0")), "0");
    EQ(d(p("-0")), "0");
    EQ(d(p("123")), "123");
    EQ(d(p("-123")), "-123");
    EQ(d(p("0.5")), "5.0e-1");
    EQ(d(p("1e10")), "1.0e+10");
    EQ(d(p("1E-10")), "1.0e-10");
    EQ(d(p("1e+3")), "1.0e+3");
    EQ(d(p("2.50e1")), "2.5e+1");
}

TEST(read_empty_containers_and_single) {
    EQ(d(p("[]")), "[]");
    EQ(d(p("{}")), "{}");
    EQ(d(p("[1]")), "[1]");
}

TEST(read_all_escapes) {
    EQ(p("\"\\b\\f\\n\\r\\t\\\"\\\\\\/\"").as_text(), std::string("\b\f\n\r\t\"\\/"));
    EQ(d(p("\"\\/\"")), "\"/\"");
}

TEST(read_unicode_and_surrogates) {
    EQ(p("\"\\u0041\"").as_text(), "A");
    EQ(p("\"\\uD83D\\uDE00\"").as_text(), "\xF0\x9F\x98\x80");
    THROWS(p("\"\\uDE00\\uD83D\""), jilog::syntax_error);
    THROWS(p("\"\\uD83D\""), jilog::syntax_error);
    THROWS(p("\"\\u12\""), jilog::syntax_error);
    THROWS(p("\"\\x41\""), jilog::syntax_error);
}

TEST(read_control_chars_in_string) {
    const auto n = p("\"a\\u0000b\\nc\"");
    EQ(n.as_text(), std::string("a\0b\nc", 5));
    EQ(d(n), "\"a\\u0000b\\nc\"");
}

TEST(read_depth_boundaries) {
    std::string under(159, '[');
    under += "1";
    under.append(159, ']');
    CHECK(p(under).is_list());
    std::string over(161, '[');
    over += "1";
    over.append(161, ']');
    THROWS(p(over), jilog::syntax_error);
}

TEST(read_whitespace_crlf) {
    EQ(d(p(" \t\r\n [ 1 , 2 ] \r\n")), "[1,2]");
}

TEST(read_negative_empty_input) {
    THROWS_WITH_PREFIX(p(""), error_prefix(1, 1));
    THROWS_WITH_PREFIX(p("{"), error_prefix(1, 2));
    THROWS_WITH_PREFIX(p("[1,"), error_prefix(1, 4));
    THROWS_WITH_PREFIX(p("{\"a\" 1}"), error_prefix(1, 6));
    THROWS_WITH_PREFIX(p("[1,]"), error_prefix(1, 4));
    THROWS_WITH_PREFIX(p("{\"a\":1,}"), error_prefix(1, 8));
}

TEST(read_negative_numbers) {
    for (const char* s : {"01", "1.", ".5", "1e", "+1", "NaN", "Infinity", "-"}) {
        bool threw = false;
        try { p(s); } catch (const jilog::syntax_error&) { threw = true; }
        CHECK(threw);
    }
}

TEST(read_number_range) {
    THROWS(p("1e400"), jilog::syntax_error);
    const auto n = p("1e-400");
    CHECK(n.is_number());
    EQ(d(n), "0.0e-1");
}

TEST(read_invalid_utf8) {
    THROWS(p("\"\xC3\""), jilog::syntax_error);
    THROWS(p("\xC3"), jilog::syntax_error);
}

TEST(read_table_key_errors) {
    THROWS(p("{\"a\"}"), jilog::syntax_error);
    THROWS(p("{\"a\"::1}"), jilog::syntax_error);
    THROWS(p("{a:1}"), jilog::syntax_error);
    THROWS(p("{\"a\":{\"b\":1}}x"), jilog::syntax_error);
}

TEST(read_duplicate_keys_last_wins) {
    const auto n = p("{\"a\":1,\"a\":2,\"b\":3}");
    EQ_NUM(n["a"].as_integer(), 2);
    EQ_NUM(n["b"].as_integer(), 3);
    EQ(d(n), "{\"a\":2,\"b\":3}");
    const auto m = p("{\"a\":{\"x\":1,\"x\":2}}");
    EQ_NUM(m["a"]["x"].as_integer(), 2);
}

TEST(read_stream_matches_parse) {
    std::istringstream in("{\"k\":[1,2]}");
    CHECK(reader2().parse_stream(in) == p("{\"k\":[1,2]}"));
}
