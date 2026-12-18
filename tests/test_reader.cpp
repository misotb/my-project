#include "doctest.h"
#include "jilog/jilog.hpp"

#include <string>

using jilog::node;
using jilog::reader;

static node P(const std::string& s) { return reader().parse(s); }

TEST_CASE(reader_top_level_types) {
    CHECK(P("null").is_blank());
    CHECK_EQ(P("true").as_flag(), true);
    CHECK_EQ(P("false").as_flag(), false);
    CHECK_EQ(P("123").as_integer(), 123);
    CHECK_EQ(P("\"hi\"").as_text(), "hi");
    CHECK(P("[]").is_list());
    CHECK(P("{}").is_table());
}

TEST_CASE(reader_numbers_A2) {
    CHECK_EQ(P("0").as_integer(), 0);
    CHECK_EQ(P("-0").as_integer(), 0); // -0 as integer for A=2 => stored as 0
    CHECK_EQ(P("123").as_integer(), 123);
    CHECK_EQ(P("-123").as_integer(), -123);
    CHECK(P("0.5").is_number());
    CHECK(P("1e10").is_number());
    CHECK(P("1E-10").is_number());
    CHECK(P("1e+3").is_number());
    CHECK(P("2.50e1").is_number());
}

TEST_CASE(reader_empty_and_single) {
    CHECK_EQ(P("[]").as_list().size(), 0u);
    CHECK_EQ(P("{}").as_table().size(), 0u);
    CHECK_EQ(P("[1]").as_list().size(), 1u);
}

TEST_CASE(reader_string_escapes) {
    CHECK_EQ(P("\"\\b\\f\\n\\r\\t\\\"\\\\\\/\"").as_text(), std::string("\b\f\n\r\t\"\\/"));
    CHECK_EQ(P("\"\\u0041\"").as_text(), "A");
}

TEST_CASE(reader_unicode_surrogates_and_errors) {
    CHECK_EQ(P("\"\\uD83D\\uDE00\"").as_text().size(), 4u); // UTF-8 encoding of U+1F600
    CHECK_THROWS_AS(P("\"\\uD83D\""), jilog::syntax_error); // lone high
    CHECK_THROWS_AS(P("\"\\uDE00\\uD83D\""), jilog::syntax_error); // reversed
    CHECK_THROWS_AS(P("\"\\u12\""), jilog::syntax_error);
    CHECK_THROWS_AS(P("\"\\x41\""), jilog::syntax_error);
}

TEST_CASE(reader_string_u0000_and_lf) {
    auto n = P("\"a\\u0000b\\n\"");
    CHECK_EQ(n.as_text(), std::string("a\0b\n", 4));
}

TEST_CASE(reader_depth_limit) {
    // E = 160 for v=2. Build nesting of depth 159 (ok) and 161 (bad)
    std::string ok = "1";
    for (int i = 0; i < 159; ++i) ok = "[" + ok + "]";
    CHECK_NOTHROW(P(ok));
    std::string bad = "1";
    for (int i = 0; i < 161; ++i) bad = "[" + bad + "]";
    CHECK_THROWS_AS(P(bad), jilog::syntax_error);
}

TEST_CASE(reader_whitespace_crlf) {
    auto n = P("{\r\n  \"a\" : [ 1 , 2 ]\r\n}\r\n");
    CHECK_EQ(n.as_table().size(), 1u);
}

TEST_CASE(reader_negative_cases) {
    CHECK_THROWS_AS(P(""), jilog::syntax_error);
    CHECK_THROWS_AS(P("{"), jilog::syntax_error);
    CHECK_THROWS_AS(P("[1,"), jilog::syntax_error);
    CHECK_THROWS_AS(P("{\"a\" 1}"), jilog::syntax_error);
    CHECK_THROWS_AS(P("[1,]"), jilog::syntax_error); // C=0 no trailing comma
    CHECK_THROWS_AS(P("{\"a\":1,}"), jilog::syntax_error);
    CHECK_THROWS_AS(P("01"), jilog::syntax_error);
    CHECK_THROWS_AS(P("1."), jilog::syntax_error);
    CHECK_THROWS_AS(P(".5"), jilog::syntax_error);
    CHECK_THROWS_AS(P("1e"), jilog::syntax_error);
    CHECK_THROWS_AS(P("+1"), jilog::syntax_error);
    CHECK_THROWS_AS(P("NaN"), jilog::syntax_error);
    CHECK_THROWS_AS(P("Infinity"), jilog::syntax_error);
    CHECK_THROWS_AS(P("-"), jilog::syntax_error);
    CHECK_THROWS_AS(P("1e400"), jilog::syntax_error);
    CHECK_NOTHROW(P("1e-400")); // underflow -> 0.0
}

TEST_CASE(reader_trailing_garbage_and_coords) {
    try {
        P("true false");
        CHECK(false);
    } catch (const jilog::syntax_error& e) {
        std::string msg = e.what();
        CHECK(msg.find("ЖИ-1: строка 1, столбец 6:") == 0);
    }
}

TEST_CASE(reader_duplicate_keys_B0_last_wins) {
    auto n = P("{\"a\":1,\"a\":2,\"b\":3}");
    CHECK_EQ(n.as_table().size(), 2u);
    CHECK_EQ(n["a"].as_integer(), 2);
    CHECK_EQ(n["b"].as_integer(), 3);
}
