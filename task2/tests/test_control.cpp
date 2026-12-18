#include "test_framework.hpp"
#include "helpers.hpp"
#include "lablog/lablog.hpp"

#include <filesystem>

namespace {
const std::string kJournal1 =
    "4c 41 42 4c 01 00 00 00 00 00 00 00 00 00 00 00 "
    "0f 00 00 00 "
    "01 11 00 00 00 00 00 00 00 02 00 00 00 34 32 "
    "69 06 a0 ab";

const std::string kJournal2 =
    "4c 41 42 4c 01 00 00 00 00 00 00 00 00 00 00 00 "
    "0f 00 00 00 "
    "01 11 00 00 00 00 00 00 00 02 00 00 00 34 32 "
    "69 06 a0 ab "
    "09 00 00 00 "
    "02 11 00 00 00 00 00 00 00 "
    "9d 0d ee 78";
}

TEST(control_seq_1_actual) {
    auto dir = make_temp_dir("kp1");
    {
        lablog::logger log(dir);
        auto old = log.record(17, "42");
        CHECK(!old.has_value());
        log.flush();
    }
    const auto bytes = read_bytes(dir / "journal.bin");
    EQ(hex_bytes(bytes), kJournal1);
    std::filesystem::remove_all(dir);
}

TEST(control_seq_2) {
    auto dir = make_temp_dir("kp2");
    {
        lablog::logger log(dir);
        log.record(17, "42");
        log.erase(17);
        log.flush();
    }
    const auto bytes = read_bytes(dir / "journal.bin");
    EQ(hex_bytes(bytes), kJournal2);
    {
        lablog::logger log(dir);
        auto v = log.read(17);
        CHECK(!v.has_value());
    }
    std::filesystem::remove_all(dir);
}
