#include "test_framework.hpp"
#include "helpers.hpp"
#include "lablog/lablog.hpp"
#include <filesystem>

TEST(summary_roundtrip_100) {
    auto dir = make_temp_dir("summary");
    {
        lablog::logger log(dir);
        for (int i = 0; i < 100; ++i) log.record(static_cast<std::uint64_t>(i), "v" + std::to_string(i));
        log.summary();
        CHECK(std::filesystem::exists(dir / "summary.bin"));
        CHECK(read_bytes(dir / "journal.bin").size() == 16); // header only
    }
    {
        lablog::logger log(dir);
        EQ_NUM(log.size(), 100u);
        for (int i = 0; i < 100; ++i) CHECK(*log.read(static_cast<std::uint64_t>(i)) == "v" + std::to_string(i));
    }
    std::filesystem::remove_all(dir);
}

TEST(summary_plus_journal_overlay) {
    auto dir = make_temp_dir("overlay");
    {
        lablog::logger log(dir);
        log.record(1, "old1");
        log.record(2, "old2");
        log.summary();
        log.record(2, "new2");
        log.erase(1);
        log.record(3, "three");
        log.flush();
    }
    {
        lablog::logger log(dir);
        CHECK(!log.read(1).has_value());
        CHECK(*log.read(2) == "new2");
        CHECK(*log.read(3) == "three");
        EQ_NUM(log.size(), 2u);
    }
    std::filesystem::remove_all(dir);
}

TEST(compact_keeps_state) {
    auto dir = make_temp_dir("compact");
    {
        lablog::logger log(dir);
        for (int i = 0; i < 10; ++i) log.record(1, std::to_string(i)); // overwrites
        log.erase(2);
        log.record(3, "3");
        log.compact();
    }
    {
        lablog::logger log(dir);
        CHECK(*log.read(1) == "9");
        CHECK(!log.read(2).has_value());
        CHECK(*log.read(3) == "3");
        EQ_NUM(log.size(), 2u);
    }
    std::filesystem::remove_all(dir);
}
