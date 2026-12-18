#include "doctest.h"
#include "jilog/jilog.hpp"

#include <string>

using jilog::node;
using jilog::reader;
using jilog::writer;

TEST_CASE(writer_pretty_empty_and_format) {
    node::table_type t;
    t.push_back(node::table_entry{"a", node::make_list({node(std::int64_t{1}), node(std::int64_t{2})})});
    t.push_back(node::table_entry{"b", node(nullptr)});
    node n(t);
    std::string expected = "{\n  \"a\": [\n    1,\n    2\n  ],\n  \"b\": null\n}\n";
    CHECK_EQ(writer({true, 2}).dump(n), expected);
    CHECK_EQ(writer({true, 2}).dump(node::make_list()), "[]\n");
    CHECK_EQ(writer({true, 2}).dump(node::make_table()), "{}\n");
}

TEST_CASE(writer_escape_ascii_controls) {
    node n(std::string("A\n\"\\"));
    // D=1 escapes non-ascii but ASCII stays normal escaped
    CHECK_EQ(writer({false,2}).dump(n), "\"A\\n\\\"\\\\\"");
}

TEST_CASE(writer_escape_non_ascii_D1) {
    // U+00B0 degree sign should be escaped as \u00b0 for D=1
    node n(std::string("\xC2\xB0")); // UTF-8 for U+00B0
    CHECK_EQ(writer({false,2}).dump(n), "\"\\u00b0\"");
}

TEST_CASE(writer_number_A2_forms) {
    // A=2: integers minimal; reals exponential
    CHECK_EQ(writer().dump(node(std::int64_t{25})), "25");
    CHECK_EQ(writer().dump(node(std::int64_t{0})), "0");
    // -0 integer literal becomes 0
    CHECK_EQ(writer().dump(node(std::int64_t{0})), "0");
    // real
    std::string r = writer().dump(node(25.0));
    CHECK(r == "2.5e+1");
}
