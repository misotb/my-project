#include "test_framework.hpp"
#include "helpers.hpp"

#include "jilog/jilog.hpp"

#include <string>

namespace {
std::string d(const jilog::node& n) { return dump2(n); }
}

TEST(write_pretty_layout) {
    const auto n = reader2().parse("{\"a\":[1,2],\"b\":null,\"e\":[],\"f\":{}}");
    EQ(dump2(n, true),
       "{\n"
       "  \"a\": [\n"
       "    1,\n"
       "    2\n"
       "  ],\n"
       "  \"b\": null,\n"
       "  \"e\": [],\n"
       "  \"f\": {}\n"
       "}\n");
}

TEST(write_golden_g4) {
    const auto n = reader2().parse("{\"a\":[1,2],\"b\":null}");
    EQ(dump2(n, true),
       "{\n"
       "  \"a\": [\n"
       "    1,\n"
       "    2\n"
       "  ],\n"
       "  \"b\": null\n"
       "}\n");
}

TEST(write_control_escapes) {
    EQ(d(reader2().parse("\"\\b\\f\\n\\r\\t\\\"\\\\\"")), "\"\\b\\f\\n\\r\\t\\\"\\\\\"");
    EQ(d(reader2().parse("\"\\u0001\"")), "\"\\u0001\"");
}

TEST(write_non_ascii_escaped) {
    const auto n = reader2().parse("\"\\u00e9\"");
    EQ(d(n), "\"\\u00e9\"");
    const auto emoji = reader2().parse("\"\\ud83d\\ude00\"");
    EQ(d(emoji), "\"\\ud83d\\ude00\"");
}

TEST(write_number_form_variant_a2) {
    EQ(d(reader2().parse("25")), "25");
    EQ(d(reader2().parse("25.0")), "2.5e+1");
    EQ(d(reader2().parse("2.5e+1")), "2.5e+1");
    EQ(d(reader2().parse("-0")), "0");
}

TEST(roundtrip_nodes) {
    const char* inputs[] = {
        "null", "true", "false", "0", "-0", "123", "0.5", "1e10", "1E-10",
        "2.50e1", "\"a\\u0000b\\nc\"", "[]", "{}", "[1,[2,3]]",
        "{\"a\":[1,2],\"b\":null}", "{\"u\":\"\\u00b0C\"}",
    };
    for (const char* s : inputs) {
        const auto n = reader2().parse(s);
        CHECK(reader2().parse(d(n)) == n);
    }
}

TEST(golden_set) {
    EQ(d(reader2().parse("null")), "null");
    EQ(d(reader2().parse("true")), "true");
    EQ(d(reader2().parse("[]")), "[]");
    EQ(d(reader2().parse("{}")), "{}");
    EQ(d(reader2().parse("\"A\\n\\\\\"")), "\"A\\n\\\\\"");
    EQ(d(reader2().parse("\"\\/\"")), "\"/\"");
    EQ(d(reader2().parse("-12")), "-12");
}

TEST(misinterpretation_variants) {
    EQ(d(reader2().parse("25")), "25");
    EQ(d(reader2().parse("25.0")), "2.5e+1");
    EQ(d(reader2().parse("-0")), "0");
    THROWS(reader2().parse("\"\\uD83D\""), jilog::syntax_error);
    THROWS(reader2().parse("1e400"), jilog::syntax_error);
    const auto t = reader2().parse("{\"b\":2,\"a\":1}");
    EQ(d(t), "{\"b\":2,\"a\":1}");
    EQ(d(reader2().parse("\"\\/\"")), "\"/\"");
    THROWS(reader2().parse("[1,]"), jilog::syntax_error);
    THROWS(reader2().parse("//x"), jilog::syntax_error);
    jilog::reader::options o;
    o.max_depth = 3;
    THROWS(jilog::reader(o).parse("[[[[1]]]]"), jilog::syntax_error);
}
