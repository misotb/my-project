#include "doctest.h"
#include "jilog/jilog.hpp"

#include <string>

using jilog::node;
using jilog::reader;
using jilog::writer;

static std::string prefix(const std::string& s) {
    auto col = s.find("столбец ");
    if (col == std::string::npos) return s;
    auto colon = s.find(':', col);
    if (colon == std::string::npos) return s;
    return s.substr(0, colon + 1);
}

TEST_CASE(mand_numbers_all) {
    reader r;
    CHECK_EQ(r.parse("0").as_integer(), 0);
    CHECK_EQ(r.parse("-0").as_integer(), 0); // A=2
    CHECK_EQ(r.parse("123").as_integer(), 123);
    CHECK_EQ(r.parse("-123").as_integer(), -123);
    CHECK(r.parse("0.5").is_number());
    CHECK(r.parse("1e10").is_number());
    CHECK(r.parse("1E-10").is_number());
    CHECK(r.parse("1e+3").is_number());
    CHECK(r.parse("2.50e1").is_number());
}

TEST_CASE(mand_depth_coord) {
    reader r;
    std::string bad = "1";
    for (int i = 0; i < 161; ++i) bad = "[" + bad + "]";
    try {
        r.parse(bad);
        CHECK(false);
    } catch (const jilog::syntax_error& e) {
        std::string msg = e.what();
        // 161st opening '[' is at column 161 (1-based) and exceeds max_depth=160
        CHECK(msg.find("ЖИ-1: строка 1, столбец 161:") == 0);
        CHECK(msg.find("max_depth") != std::string::npos);
    }
}

TEST_CASE(mand_utf8_truncated) {
    reader r;
    std::string bad = "\"\xC2"; // truncated 2-byte in string
    bad += "\"";
    CHECK_THROWS_AS(r.parse(bad), jilog::syntax_error);
    std::string bad2 = "\xC2"; // truncated outside string
    CHECK_THROWS_AS(r.parse(bad2), jilog::syntax_error);
}

TEST_CASE(mand_table_errors) {
    reader r;
    CHECK_THROWS_AS(r.parse("{\"a\"}"), jilog::syntax_error); // no value
    CHECK_THROWS_AS(r.parse("{\"a\"::1}"), jilog::syntax_error); // two colons
    CHECK_THROWS_AS(r.parse("{a:1}"), jilog::syntax_error); // unquoted key (C=0)
}

TEST_CASE(mand_error_prefix_template) {
    reader r;
    try {
        r.parse("[1,]");
        CHECK(false);
    } catch (const jilog::syntax_error& e) {
        std::string msg = e.what();
        CHECK(prefix(msg) == "ЖИ-1: строка 1, столбец 3:");
        CHECK(msg.find("недопустим") != std::string::npos || msg.find("ожидал") != std::string::npos);
    }
}

TEST_CASE(mand_B0_nested_duplicate_last_wins) {
    auto n = reader().parse("{\"a\":{\"x\":1,\"x\":2}}");
    CHECK_EQ(n["a"]["x"].as_integer(), 2);
    CHECK_EQ(n["a"].as_table().entries.size(), 1u);
}

TEST_CASE(mand_roundtrip_suite) {
    const char* docs[] = {
        "null", "true", "false", "0", "-0", "123", "-123", "0.5", "1e10", "1E-10", "1e+3", "2.50e1",
        "[]", "{}", "[1]", "\"hello\"", "\"A\\n\\\\\"", "\"\\u0041\"", "\"\\uD83D\\uDE00\"",
        "{\"a\":[1,2],\"b\":null}"
    };
    reader r;
    for (const char* d : docs) {
        node n = r.parse(d);
        std::string dumped = writer().dump(n);
        node n2 = r.parse(dumped);
        CHECK(n == n2);
    }
}

TEST_CASE(mand_number_forms_A2) {
    // A=2: integers minimal; reals always exponential. 
    // "25 / 25.0 / 2.5e+1" must be checked on your form.
    CHECK_EQ(writer().dump(node(std::int64_t{25})), "25");
    // 25.0 as real in A=2 should be exponential
    CHECK_EQ(writer().dump(node(25.0)), "2.5e+1");
    // parsed 2.5e+1
    CHECK_EQ(writer().dump(reader().parse("2.5e+1")), "2.5e+1");
}

TEST_CASE(mand_misinterpretations) {
    // 1. Numbers always double - wrong (A=2 distinguishes)
    CHECK(reader().parse("1").is_integer_number());
    CHECK(!reader().parse("1.0").is_integer_number());

    // 2. -0 is -0.0 wrong for A=2 => integer 0
    auto mz = reader().parse("-0");
    CHECK(mz.is_integer_number());
    CHECK_EQ(writer().dump(mz), "0");

    // 3. column in bytes wrong - code points (not bytes)
    try {
        // raw UTF-8: "é" is 2 bytes but 1 code point; columns: " (1) é(2) "(3) space(4) x(5)
        reader().parse(std::string("\"\xC3\xA9\" x"));
        CHECK(false);
    } catch (const jilog::syntax_error& e) {
        std::string msg = e.what();
        CHECK(msg.find("столбец 5:") != std::string::npos);
    }

    // 4. exponent/trailing zeros preserved - no, normalized
    CHECK_EQ(writer().dump(reader().parse("2.50e1")), "2.5e+1");

    // 5. keys sorted - no, insertion order
    auto t = reader().parse("{\"b\":1,\"a\":2}");
    CHECK_EQ(t.as_table().entries[0].key, "b");
    CHECK_EQ(t.as_table().entries[1].key, "a");

    // 6. \/ preserved - no
    CHECK_EQ(writer().dump(reader().parse("\"\\/\"")), "\"/\"");

    // 7. lone surrogate is error
    CHECK_THROWS_AS(reader().parse("\"\\uD83D\""), jilog::syntax_error);

    // 8. overflow is 0/inf - no, syntax_error
    CHECK_THROWS_AS(reader().parse("1e400"), jilog::syntax_error);

    // 9. trailing comma/comments are part of ЖИ-1 - no for C=0
    CHECK_THROWS_AS(reader().parse("[1,]"), jilog::syntax_error);

    // 10. max_depth only for lists - no, tables too
    std::string bad = "1";
    for (int i = 0; i < 161; ++i) bad = "{\"a\":" + bad + "}";
    CHECK_THROWS_AS(reader().parse(bad), jilog::syntax_error);
}

TEST_CASE(ref_tables_utf8_bytes) {
    // byte-precise output checks including multibyte UTF-8 input
    reader r;
    // é as UTF-8 bytes C3 A9 in string
    std::string in = std::string("\"") + "\xC3\xA9" + "\"";
    auto n = r.parse(in);
    std::string out = writer().dump(n);
    // D=1 => escaped as \u00e9
    CHECK_EQ(out, "\"\\u00e9\"");

    // Cyrillic Ж in error message is present (we don't check bytes fully here but check UTF-8 passes)
    CHECK(r.parse("\"тест\"").as_text().size() == 8); // 4 chars * 2 bytes
}
