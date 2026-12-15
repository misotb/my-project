#include "test_framework.hpp"
#include "helpers.hpp"

#include "jilog/jilog.hpp"

#include <string>

namespace {
std::string d(const jilog::node& n) { return dump2(n); }
}

const std::string kd1 =
    "{\n"
    "  \"sensor\" : \"t-04\" ,\n"
    "  \"readings\" : [ 1 , 2.50e1 , -0 ] ,\n"
    "  \"meta\" : { \"unit\" : \"\\u00b0C\" , \"unit\" : \"\\u00b0K\" } ,\n"
    "  \"ok\" : true\n"
    "}\n";

TEST(control_doc_1) {
    const auto n = reader2().parse(kd1);
    EQ(dump2(n, true),
       "{\n"
       "  \"sensor\": \"t-04\",\n"
       "  \"readings\": [\n"
       "    1,\n"
       "    2.5e+1,\n"
       "    0\n"
       "  ],\n"
       "  \"meta\": {\n"
       "    \"unit\": \"\\u00b0K\"\n"
       "  },\n"
       "  \"ok\": true\n"
       "}\n");
    EQ(n["meta"]["unit"].as_text(), "\xC2\xB0" "K");
}

TEST(control_doc_2) {
    THROWS_WITH_PREFIX(reader2().parse("[\n  1, 2, // \xD1\x82\xD1\x80\xD0\xB8\n]\n"), error_prefix(2, 9));
}

TEST(reference_table_utf8_bytes) {
    EQ(reader2().parse("\"\xC3\xA9\"").as_text(), "\xC3\xA9");
    EQ(d(reader2().parse("\"\xC3\xA9\"")), "\"\\u00e9\"");
    EQ(reader2().parse("\"\xD0\xB6\"").as_text(), "\xD0\xB6");
    EQ(d(reader2().parse("\"\xD0\xB6\"")), "\"\\u0436\"");
    EQ(reader2().parse("\"\xF0\x9F\x98\x80\"").as_text(), "\xF0\x9F\x98\x80");
    EQ(d(reader2().parse("\"\xF0\x9F\x98\x80\"")), "\"\\ud83d\\ude00\"");
    EQ(d(reader2().parse("\"\\u007f\"")), "\"\\u007f\"");
    EQ(d(reader2().parse("\"\\u0080\"")), "\"\\u0080\"");
    EQ(d(reader2().parse("\"\\u07ff\"")), "\"\\u07ff\"");
    EQ(d(reader2().parse("\"\\u0800\"")), "\"\\u0800\"");
    EQ(d(reader2().parse("\"\\uffff\"")), "\"\\uffff\"");
    EQ(d(reader2().parse("\"\\u0000\"")), "\"\\u0000\"");
    EQ(d(reader2().parse("\"\\u001f\"")), "\"\\u001f\"");
    EQ(d(reader2().parse("\"\\b\"")), "\"\\b\"");
    EQ(d(reader2().parse("\"\\f\"")), "\"\\f\"");
    EQ(d(reader2().parse("\"\\n\"")), "\"\\n\"");
    EQ(d(reader2().parse("\"\\r\"")), "\"\\r\"");
    EQ(d(reader2().parse("\"\\t\"")), "\"\\t\"");
    EQ(d(reader2().parse("\"\\\"\"")), "\"\\\"\"");
    EQ(d(reader2().parse("\"\\\\\"")), "\"\\\\\"");
    EQ(d(reader2().parse("\"\\/\"")), "\"/\"");
}

TEST(reference_table_error_coordinates) {
    THROWS_WITH_PREFIX(reader2().parse("\n  {\"a\":}"), error_prefix(2, 8));
    THROWS_WITH_PREFIX(reader2().parse("{\"a\":1,\"b\":}"), error_prefix(1, 12));
    THROWS_WITH_PREFIX(reader2().parse("[\n 1,\n 2,\n]"), error_prefix(4, 1));
    THROWS_WITH_PREFIX(reader2().parse("\xF0\x9F"), error_prefix(1, 1));
    THROWS_WITH_PREFIX(reader2().parse("\"\xF0\x9F\""), error_prefix(1, 2));
    THROWS_WITH_PREFIX(reader2().parse("1 2"), error_prefix(1, 3));
}
