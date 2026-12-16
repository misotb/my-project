#include "test_framework.hpp"
#include "helpers.hpp"
#include "lablog/lablog.hpp"
#include <filesystem>

TEST(iterator_sorted_and_full) {
    auto dir = make_temp_dir("iter");
    lablog::logger log(dir);
    log.record(30, "c");
    log.record(10, "a");
    log.record(20, "b");
    std::vector<std::uint64_t> keys;
    std::vector<std::string> vals;
    for (auto it = log.begin(); it != log.end(); ++it) {
        auto kv = *it;
        keys.push_back(kv.first);
        vals.push_back(kv.second);
    }
    EQ_NUM(keys.size(), 3u);
    EQ_NUM(keys[0], 10u);
    EQ_NUM(keys[1], 20u);
    EQ_NUM(keys[2], 30u);
    CHECK(vals[0] == "a");
    CHECK(vals[1] == "b");
    CHECK(vals[2] == "c");
    std::filesystem::remove_all(dir);
}

TEST(range_half_open) {
    auto dir = make_temp_dir("range");
    lablog::logger log(dir);
    log.record(10, "a");
    log.record(20, "b");
    log.record(30, "c");
    log.record(40, "d");
    auto r = log.range(10, 30);
    EQ_NUM(r.size(), 2u);
    EQ_NUM(r[0].first, 10u);
    EQ_NUM(r[1].first, 20u);
    auto empty = log.range(15, 20);
    EQ_NUM(empty.size(), 0u);
    auto one = log.range(30, 31);
    EQ_NUM(one.size(), 1u);
    EQ_NUM(one[0].first, 30u);
    std::filesystem::remove_all(dir);
}

TEST(iterator_skips_erased_snapshot_label) {
    auto dir = make_temp_dir("itersnap");
    lablog::logger log(dir);
    log.record(1, "1");
    log.record(2, "2");
    auto it = log.begin(); // snapshot has 1,2
    log.erase(1);
    std::vector<std::uint64_t> keys;
    for (; it != log.end(); ++it) keys.push_back((*it).first);
    // documented: erased labels are skipped
    EQ_NUM(keys.size(), 1u);
    EQ_NUM(keys[0], 2u);
    std::filesystem::remove_all(dir);
}
