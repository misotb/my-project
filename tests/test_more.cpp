#include "test_framework.hpp"
#include "helpers.hpp"

#include "jilog/jilog.hpp"

#include <string>

TEST(interpretation_1_numbers_not_always_double) {
    jilog::reader::options o;
    o.variant_a = 0;
    EQ(writer_for(o).dump(jilog::reader(o).parse("25")), "25");
    EQ(writer_for(o).dump(jilog::reader(o).parse("25.0")), "25.0");
    EQ(dump2(reader2().parse("25.0")), "2.5e+1");
}

TEST(interpretation_2_minus_zero_integer) {
    EQ(dump2(reader2().parse("-0")), "0");
    jilog::reader::options o;
    o.variant_a = 1;
    EQ(writer_for(o).dump(jilog::reader(o).parse("-0")), "-0");
}

TEST(interpretation_3_codepoint_columns) {
    THROWS_WITH_PREFIX(reader2().parse("[\"\xC3\xA9\",x]"), error_prefix(1, 6));
    THROWS_WITH_PREFIX(reader2().parse("[\t x]"), error_prefix(1, 4));
}

TEST(interpretation_4_normalized_exponent) {
    EQ(dump2(reader2().parse("25.000e+0")), "2.5e+1");
    EQ(dump2(reader2().parse("2.5E+01")), "2.5e+1");
}

TEST(interpretation_5_insertion_order) {
    EQ(dump2(reader2().parse("{\"z\":1,\"a\":2}")), "{\"z\":1,\"a\":2}");
}

TEST(interpretation_6_slash_not_escaped) {
    EQ(dump2(reader2().parse("\"\\/\"")), "\"/\"");
}

TEST(interpretation_7_lone_surrogate) {
    THROWS_WITH_PREFIX(reader2().parse("\"\\uD83D\""), error_prefix(1, 8));
}

TEST(interpretation_8_overflow_error) {
    THROWS_WITH_PREFIX(reader2().parse("1e400"), error_prefix(1, 1));
}

TEST(interpretation_9_variant_c_strict) {
    THROWS(reader2().parse("[1,]"), jilog::syntax_error);
    THROWS(reader2().parse("[1, //x\n 2]"), jilog::syntax_error);
    THROWS(reader2().parse("{a:1}"), jilog::syntax_error);
}

TEST(interpretation_10_tables_are_depth) {
    jilog::reader::options o;
    o.max_depth = 2;
    THROWS_WITH_PREFIX(jilog::reader(o).parse("{\"a\":{\"b\":{\"c\":1}}}"), error_prefix(1, 11));
}

TEST(large_table_key_lookup) {
    jilog::node::table_t t;
    for (int i = 0; i < 100000; ++i) {
        const std::string key = "k" + std::to_string(i);
        t.index.emplace(key, t.entries.size());
        t.entries.push_back(jilog::node::table_entry{key, jilog::node(i)});
    }
    const auto n = jilog::node::make_table(std::move(t));
    EQ_NUM(n["k99999"].as_integer(), 99999);
    EQ_NUM(n["k0"].as_integer(), 0);
}

TEST(writer_does_not_modify_tree) {
    const auto n = reader2().parse("{\"a\":[1,2]}");
    const auto copy = n;
    dump2(n, true);
    CHECK(n == copy);
}

TEST(parse_does_not_retain_source_text) {
    std::string source = "{\"a\":\"x\"}";
    auto n = reader2().parse(source);
    source[6] = 'z';
    EQ(n["a"].as_text(), "x");
}
