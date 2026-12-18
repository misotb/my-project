#include "doctest.h"
#include "jilog/jilog.hpp"

#include <string>

using jilog::reader;
using jilog::writer;

TEST_CASE(control_doc_1) {
    const std::string kd1 =
        "{\n"
        "  \"sensor\" : \"t-04\" ,\n"
        "  \"readings\" : [ 1 , 2.50e1 , -0 ] ,\n"
        "  \"meta\" : { \"unit\" : \"\\u00b0C\" , \"unit\" : \"\\u00b0K\" } ,\n"
        "  \"ok\" : true\n"
        "}\n";
    // v=2 => A=2, B=0, C=0, D=1
    // A2: 1 integer, 2.50e1 real -> exponential form "2.5e+1", -0 integer -> 0
    // B0: last wins => unit becomes K
    // D1: non-ascii escaped
    const std::string expected =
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
        "}\n";
    reader r;
    auto n = r.parse(kd1);
    writer w({true, 2});
    CHECK_EQ(w.dump(n), expected);
}

TEST_CASE(control_doc_2) {
    const std::string kd2 =
        "[\n"
        "  1, 2, // три\n"
        "]\n";
    // v=2 => C=0 strict: comments and trailing comma are errors.
    // The comment starts at line 2, column 9 ('/').
    try {
        reader().parse(kd2);
        CHECK(false);
    } catch (const jilog::syntax_error& e) {
        std::string msg = e.what();
        CHECK(msg.find("ЖИ-1: строка 2, столбец 9:") == 0);
    }
}
