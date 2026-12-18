#include "doctest.h"
#include "jilog/jilog.hpp"

#include <cstdint>
#include <random>
#include <string>

TEST_CASE(fuzz_mutations_no_crash) {
    // base includes all literal types and nesting
    const std::string base =
        "{\n"
        "  \"sensor\":\"t-04\",\n"
        "  \"readings\":[1,2.5e+1,0,true,false,null],\n"
        "  \"meta\":{\"unit\":\"\\u00b0C\",\"ok\":true},\n"
        "  \"text\":\"A\\n\\\\\\\"\"\n"
        "}\n";
    std::mt19937 rng(12345);
    std::uniform_int_distribution<int> opdist(0, 3);
    std::uniform_int_distribution<int> chdist(0, 255);
    std::uniform_int_distribution<size_t> posdist(0, base.size());

    for (int i = 0; i < 10000; ++i) {
        std::string s = base;
        int ops = 1 + (i % 3);
        for (int k = 0; k < ops; ++k) {
            if (s.empty()) break;
            int op = opdist(rng);
            size_t pos = std::min<size_t>(posdist(rng), s.size());
            if (op == 0 && !s.empty()) { // erase
                size_t p = std::min<size_t>(pos, s.size() - 1);
                s.erase(p, 1);
            } else if (op == 1) { // insert
                char c = static_cast<char>(chdist(rng));
                s.insert(s.begin() + static_cast<long>(pos), c);
            } else if (op == 2 && !s.empty()) { // duplicate fragment
                size_t p = std::min<size_t>(pos, s.size() - 1);
                size_t len = 1 + (rng() % std::min<size_t>(8, s.size() - p));
                std::string frag = s.substr(p, len);
                s.insert(s.begin() + static_cast<long>(pos), frag.begin(), frag.end());
            } else { // truncate
                size_t p = std::min<size_t>(pos, s.size());
                s.resize(p);
            }
        }
        try {
            jilog::reader r;
            auto n = r.parse(s);
            // round-trip shouldn't crash either
            auto dumped = jilog::writer().dump(n);
            auto n2 = r.parse(dumped);
            (void)n2;
        } catch (const jilog::error&) {
            // expected for malformed inputs
        } catch (const std::exception&) {
            // shouldn't happen, but count as failure in spirit; rethrow to fail test
            throw;
        }
    }
    CHECK(true);
}
