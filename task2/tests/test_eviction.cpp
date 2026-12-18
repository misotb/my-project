#include "test_framework.hpp"
#include "helpers.hpp"
#include "lablog/lablog.hpp"
#include <filesystem>

TEST(eviction_keeps_data_on_disk) {
    auto dir = make_temp_dir("evict");
    lablog::config cfg;
    cfg.ram_limit = 256; // tiny
    lablog::logger log(dir, cfg);
    for (int i = 0; i < 50; ++i) {
        log.record(static_cast<std::uint64_t>(i), std::string(40, static_cast<char>('a' + (i % 26))));
    }
    CHECK(log.size() == 50);
    CHECK(log.evicted_entries() > 0);
    for (int i = 0; i < 50; ++i) {
        auto v = log.read(static_cast<std::uint64_t>(i));
        CHECK(v.has_value());
        CHECK(v->size() == 40);
    }
    std::filesystem::remove_all(dir);
}

TEST(eviction_clock_behavior_basic) {
    auto dir = make_temp_dir("clock");
    lablog::config cfg;
    cfg.ram_limit = 200;
    lablog::logger log(dir, cfg);
    // Insert 3 entries, touch first repeatedly, force eviction; first should survive longer.
    log.record(1, std::string(30, '1'));
    log.record(2, std::string(30, '2'));
    log.record(3, std::string(30, '3'));
    CHECK(*log.read(1) == std::string(30, '1')); // give ref bit
    log.record(4, std::string(30, '4')); // should evict something
    // All data must still be readable (C7)
    CHECK(*log.read(1) == std::string(30, '1'));
    CHECK(*log.read(2) == std::string(30, '2'));
    CHECK(*log.read(3) == std::string(30, '3'));
    CHECK(*log.read(4) == std::string(30, '4'));
    std::filesystem::remove_all(dir);
}
