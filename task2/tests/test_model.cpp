#include "test_framework.hpp"
#include "helpers.hpp"
#include "lablog/lablog.hpp"
#include <filesystem>
#include <map>
#include <random>

TEST(model_random_sequence) {
    std::mt19937_64 rng(123);
    for (int seed = 0; seed < 3; ++seed) {
        rng.seed(static_cast<unsigned>(seed + 1));
        auto dir = make_temp_dir("model");
        lablog::config cfg;
        cfg.ram_limit = 512;
        lablog::logger log(dir, cfg);
        std::map<std::uint64_t, std::string> model;
        std::uniform_int_distribution<int> opdist(0, 2);
        std::uniform_int_distribution<int> keydist(0, 30);
        for (int i = 0; i < 2000; ++i) {
            int op = opdist(rng);
            std::uint64_t key = static_cast<std::uint64_t>(keydist(rng));
            if (op == 0) {
                std::string val = "v" + std::to_string(i);
                auto old_model = model.count(key) ? std::optional<std::string>(model[key]) : std::nullopt;
                auto old_real = log.record(key, val);
                CHECK(old_real.has_value() == old_model.has_value());
                if (old_model.has_value()) CHECK(*old_real == *old_model);
                model[key] = val;
            } else if (op == 1) {
                auto old_model = model.count(key) ? std::optional<std::string>(model[key]) : std::nullopt;
                auto old_real = log.erase(key);
                CHECK(old_real.has_value() == old_model.has_value());
                if (old_model.has_value()) CHECK(*old_real == *old_model);
                model.erase(key);
            } else {
                auto rm = model.count(key) ? std::optional<std::string>(model[key]) : std::nullopt;
                auto rr = log.read(key);
                CHECK(rr.has_value() == rm.has_value());
                if (rm.has_value()) CHECK(*rr == *rm);
            }
            EQ_NUM(log.size(), model.size());
        }
        // iterator check
        std::vector<std::uint64_t> keys;
        for (auto it = log.begin(); it != log.end(); ++it) keys.push_back((*it).first);
        EQ_NUM(keys.size(), model.size());
        std::size_t idx = 0;
        for (const auto& [k, v] : model) {
            CHECK(keys[idx] == k);
            CHECK(*log.read(k) == v);
            ++idx;
        }
        log.flush();
        // reopen
        {
            lablog::logger log2(dir, cfg);
            EQ_NUM(log2.size(), model.size());
            for (const auto& [k, v] : model) {
                auto rr = log2.read(k);
                CHECK(rr.has_value());
                CHECK(*rr == v);
            }
        }
        std::filesystem::remove_all(dir);
    }
}
