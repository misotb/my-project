#include "doctest.h"
#include "jilog/jilog.hpp"

#include <string>

using jilog::reader;
using jilog::writer;

TEST_CASE(golden_g1_g7) {
    CHECK_EQ(writer().dump(reader().parse("null")), "null");
    CHECK_EQ(writer().dump(reader().parse("true")), "true");
    CHECK_EQ(writer().dump(reader().parse("[]")), "[]");
    CHECK_EQ(writer().dump(reader().parse("{}")), "{}");
    const std::string g4 = "{\"a\":[1,2],\"b\":null}";
    const std::string expected_g4 =
        "{\n"
        "  \"a\": [\n"
        "    1,\n"
        "    2\n"
        "  ],\n"
        "  \"b\": null\n"
        "}\n";
    CHECK_EQ(writer({true,2}).dump(reader().parse(g4)), expected_g4);
    CHECK_EQ(writer().dump(reader().parse("\"A\\n\\\\\"")), "\"A\\n\\\\\"");
    CHECK_EQ(writer().dump(reader().parse("\"\\/\"")), "\"/\"");
    CHECK_EQ(writer().dump(reader().parse("-12")), "-12");
}
