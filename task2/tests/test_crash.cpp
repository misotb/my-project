#include "test_framework.hpp"
#include "helpers.hpp"
#include "lablog/lablog.hpp"
#include <filesystem>
#include <stdexcept>

TEST(crash_injection_consistency) {
    auto dir = make_temp_dir("crash");
    // baseline
    {
        lablog::logger log(dir);
        log.record(1, "one");
        log.flush();
    }
    // inject crash during next record at various points
    for (std::size_t cut : {1ul, 8ul, 20ul, 100ul}) {
        auto d2 = make_temp_dir("crash_case");
        std::filesystem::copy(dir, d2, std::filesystem::copy_options::recursive);
        lablog::config cfg;
        cfg.crash_hook = [cut](std::size_t written) {
            if (written >= cut) throw lablog::io_error("injected", std::make_error_code(std::errc::io_error));
        };
        try {
            lablog::logger log(d2, cfg);
            log.record(2, "two");
            log.flush();
        } catch (const lablog::io_error&) {
        }
        // reopen must be consistent
        {
            lablog::logger log(d2);
            auto v1 = log.read(1);
            CHECK(v1.has_value());
            CHECK(*v1 == "one");
            auto v2 = log.read(2);
            // either absent or present with full value "two" (if crash after fsync/commit) - but we threw before fsync in hook
            if (v2.has_value()) CHECK(*v2 == "two");
            // size is 1 or 2 only
            CHECK(log.size() == 1 || log.size() == 2);
        }
        std::filesystem::remove_all(d2);
    }

    // simulate crash after bytes but before fsync
    {
        auto d2 = make_temp_dir("crash_nofsync");
        std::filesystem::copy(dir, d2, std::filesystem::copy_options::recursive);
        lablog::config cfg;
        cfg.crash_without_fsync = true;
        cfg.crash_hook = [](std::size_t) {}; // no-op hook, trigger via flag
        try {
            lablog::logger log(d2, cfg);
            log.record(2, "two");
        } catch (const lablog::io_error&) {
        }
        {
            lablog::logger log(d2);
            CHECK(*log.read(1) == "one");
            auto v2 = log.read(2);
            // may be missing because not fsynced; but must not be corrupted
            if (v2.has_value()) CHECK(*v2 == "two");
        }
        std::filesystem::remove_all(d2);
    }

    std::filesystem::remove_all(dir);
}
