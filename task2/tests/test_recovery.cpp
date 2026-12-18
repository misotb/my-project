#include "test_framework.hpp"
#include "helpers.hpp"
#include "lablog/lablog.hpp"

#include <filesystem>
#include <random>

TEST(empty_journal_zero_bytes) {
    auto dir = make_temp_dir("empty");
    std::filesystem::create_directories(dir);
    write_bytes(dir / "journal.bin", {});
    {
        lablog::logger log(dir);
        EQ_NUM(log.size(), 0u);
        log.record(1, "ok");
        CHECK(*log.read(1) == "ok");
    }
    {
        lablog::logger log(dir);
        CHECK(*log.read(1) == "ok");
    }
    std::filesystem::remove_all(dir);
}

TEST(tail_truncation_recovers_prefix) {
    auto dir = make_temp_dir("tail");
    {
        lablog::logger log(dir);
        log.record(1, "one");
        log.record(2, "two");
        log.record(3, "three");
        log.flush();
    }
    const auto good = read_bytes(dir / "journal.bin");
    // last record is erase? no, all records. find cut points: 1 byte, half of last record, whole last+1
    auto cut_and_check = [&](std::size_t cut) {
        auto broken = good;
        CHECK(good.size() > cut);
        broken.resize(good.size() - cut);
        auto d2 = make_temp_dir("tail_case");
        std::filesystem::create_directories(d2);
        write_bytes(d2 / "journal.bin", broken);
        {
            lablog::logger log(d2);
            // first two records must survive when cutting last record partially/fully
            // for small cuts into last record, first 2 remain
            CHECK(*log.read(1) == "one");
            CHECK(*log.read(2) == "two");
            // third may or may not depending on cut; but no crash and consistency
            auto v3 = log.read(3);
            if (v3.has_value()) CHECK(*v3 == "three");
        }
        std::filesystem::remove_all(d2);
    };

    // last record (key=3, "three") payload = 1+8+4+5=18, record = 4+18+4 = 26 bytes
    cut_and_check(1);   // cut 1 byte from end -> tail truncated
    cut_and_check(13);  // cut half of last record
    cut_and_check(26);  // remove whole last record exactly
    std::filesystem::remove_all(dir);
}

TEST(bit_flip_in_payload_discards_tail) {
    auto dir = make_temp_dir("bitflip");
    {
        lablog::logger log(dir);
        log.record(1, "one");
        log.record(2, "two");
        log.flush();
    }
    auto bytes = read_bytes(dir / "journal.bin");
    // flip a byte inside payload of second record (after header and first record)
    // header 16, first record: payload len 1+8+4+3=16 => total 24, so second starts at 40
    CHECK(bytes.size() > 45);
    bytes[45] ^= 0xFF; // inside second payload
    auto d2 = make_temp_dir("bitflip2");
    std::filesystem::create_directories(d2);
    write_bytes(d2 / "journal.bin", bytes);
    {
        lablog::logger log(d2);
        CHECK(*log.read(1) == "one");
        CHECK(!log.read(2).has_value());
        EQ_NUM(log.size(), 1u);
    }
    std::filesystem::remove_all(dir);
    std::filesystem::remove_all(d2);
}

TEST(random_garbage_never_crashes) {
    std::mt19937 rng(42);
    for (int i = 0; i < 100; ++i) {
        auto dir = make_temp_dir("garbage");
        std::vector<unsigned char> b(100);
        for (auto& x : b) x = static_cast<unsigned char>(rng() & 0xFF);
        write_bytes(dir / "journal.bin", b);
        bool ok = false;
        try {
            lablog::logger log(dir);
            // opened => partial recovery is fine
            ok = true;
            (void)log.size();
        } catch (const lablog::error&) {
            ok = true;
        } catch (...) {
            ok = false;
        }
        CHECK(ok);
        std::filesystem::remove_all(dir);
    }
}

TEST(unknown_version_throws) {
    auto dir = make_temp_dir("ver");
    std::filesystem::create_directories(dir);
    // header with version 2
    std::vector<unsigned char> b = {0x4C,0x41,0x42,0x4C, 0x02,0x00,0x00,0x00, 0,0,0,0,0,0,0,0};
    write_bytes(dir / "journal.bin", b);
    bool caught = false;
    try {
        lablog::logger log(dir);
    } catch (const lablog::unknown_version& e) {
        caught = true;
        CHECK(e.version() == 2);
    } catch (...) {
    }
    CHECK(caught);
    std::filesystem::remove_all(dir);
}
