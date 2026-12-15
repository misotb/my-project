#include "test_framework.hpp"
#include "helpers.hpp"

#include "jilog/jilog.hpp"

#include <cstdint>
#include <random>
#include <string>

TEST(fuzz_mutations_invariant) {
    const std::string seed =
        "{\"s\":\"\\u00b0C\",\"a\":[1,2.50e1,-0,true,null],\"m\":{\"k\":\"\\uD83D\\uDE00\"}}";
    std::mt19937 rng(20261215);
    std::uniform_int_distribution<int> op(0, 3);
    std::uniform_int_distribution<std::size_t> pos(0, seed.size());
    std::uniform_int_distribution<int> byte(0, 255);
    for (int i = 0; i < 10000; ++i) {
        std::string s = seed;
        switch (op(rng)) {
        case 0:
            if (!s.empty()) s.erase(pos(rng) % s.size(), 1);
            break;
        case 1:
            s.insert(pos(rng) % (s.size() + 1), 1, static_cast<char>(byte(rng)));
            break;
        case 2: {
            const std::size_t p = pos(rng) % (s.size() + 1);
            s += s.substr(0, p);
            break;
        }
        case 3:
            s.resize(pos(rng) % (s.size() + 1));
            break;
        }
        try {
            const auto n = reader2().parse(s);
            const auto out = dump2(n);
            CHECK(reader2().parse(out) == n);
        } catch (const jilog::syntax_error& e) {
            CHECK(std::string(e.what()).rfind("ЖИ-1: строка ", 0) == 0);
            CHECK(e.where().line >= 1);
            CHECK(e.where().column >= 1);
        }
    }
}
