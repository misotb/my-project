#include "test_framework.hpp"
#include "helpers.hpp"
#include "lablog/lablog.hpp"

#include <filesystem>

TEST(basic_record_read_erase) {
    auto dir = make_temp_dir("basic");
    lablog::logger log(dir);
    CHECK(log.size() == 0);
    CHECK(!log.read(1).has_value());
    auto old = log.erase(1);
    CHECK(!old.has_value());
    CHECK(log.size() == 0);

    auto o1 = log.record(10, "a");
    CHECK(!o1.has_value());
    CHECK(log.size() == 1);
    CHECK(*log.read(10) == "a");

    auto o2 = log.record(10, "b");
    CHECK(o2.has_value());
    CHECK(*o2 == "a");
    CHECK(*log.read(10) == "b");

    auto e = log.erase(10);
    CHECK(e.has_value());
    CHECK(*e == "b");
    CHECK(!log.read(10).has_value());
    CHECK(log.size() == 0);
    std::filesystem::remove_all(dir);
}

TEST(size_sequence) {
    auto dir = make_temp_dir("size");
    lablog::logger log(dir);
    log.record(1, "1");
    log.record(1, "2");
    log.erase(1);
    log.record(2, "x");
    EQ_NUM(log.size(), 1u);
    std::filesystem::remove_all(dir);
}

TEST(reopen_persists_and_tombstone) {
    auto dir = make_temp_dir("reopen");
    {
        lablog::logger log(dir);
        log.record(1, "one");
        log.record(2, "two");
        log.erase(1);
        log.record(3, "three");
        log.flush();
    }
    {
        lablog::logger log(dir);
        CHECK(!log.read(1).has_value());
        CHECK(*log.read(2) == "two");
        CHECK(*log.read(3) == "three");
        EQ_NUM(log.size(), 2u);
    }
    std::filesystem::remove_all(dir);
}

TEST(io_error_for_invalid_directory) {
    auto dir = make_temp_dir("ioerr");
    std::ofstream(dir / "not_a_dir") << "x";
    bool ok = false;
    try {
        lablog::logger log(dir / "not_a_dir");
    } catch (const lablog::io_error& e) {
        ok = true;
        CHECK(std::string(e.what()).size() > 0);
    }
    CHECK(ok);
}

TEST(error_hierarchy) {
    auto dir = make_temp_dir("hier");
    bool ok = false;
    try {
        std::vector<unsigned char> b = {0x4C,0x41,0x42,0x4C, 0x02,0,0,0, 0,0,0,0,0,0,0,0};
        std::filesystem::create_directories(dir);
        write_bytes(dir / "journal.bin", b);
        lablog::logger log(dir);
    } catch (const std::exception& e) {
        ok = (dynamic_cast<const lablog::error*>(&e) != nullptr);
    }
    CHECK(ok);
    auto dir2 = make_temp_dir("hier2");
    bool ok2 = false;
    try {
        std::vector<unsigned char> b = {0x4C,0x41,0x42,0x4C, 0x02,0,0,0, 0,0,0,0,0,0,0,0};
        std::filesystem::create_directories(dir2);
        write_bytes(dir2 / "journal.bin", b);
        lablog::logger log(dir2);
    } catch (const lablog::corrupt_error& e) {
        ok2 = true;
    }
    CHECK(ok2);
}
