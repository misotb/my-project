#pragma once

#include "lablog/error.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace lablog {

using label_t = std::uint64_t;
using value_t = std::string;

struct config {
    std::size_t ram_limit = 1024 * 1024;
    // F=1: deferred grouped fsync, N = 4 + (v mod 4). For v=2 N=6.
    std::size_t fsync_group_n = 6;
    // Test hook: called after N bytes were written to journal in current append.
    // Throw io_error to simulate crash/failure.
    std::function<void(std::size_t bytes_written)> crash_hook = nullptr;
    // If true, throw io_error after simulated write without fsync.
    bool crash_without_fsync = false;
};

enum class op_code : std::uint8_t { record = 0x01, erase = 0x02 };

struct journal_record {
    op_code op = op_code::record;
    label_t label = 0;
    value_t value;
};

std::uint32_t crc32(const void* data, std::size_t size);
std::uint32_t crc32_bytes(const std::string& s);

class logger {
public:
    class iterator {
    public:
        using value_type = std::pair<label_t, value_t>;

        iterator() = default;
        iterator(const logger* owner, std::vector<label_t> labels, std::size_t pos, bool is_end = false);

        value_type operator*() const;
        iterator& operator++();
        bool operator==(const iterator& other) const;
        bool operator!=(const iterator& other) const;

    private:
        void skip_missing_forward() const;

        const logger* owner_ = nullptr;
        std::vector<label_t> labels_;
        mutable std::size_t pos_ = 0;
        mutable bool is_end_ = false;
    };

    explicit logger(std::filesystem::path dir, config cfg = {});
    ~logger();

    logger(const logger&) = delete;
    logger& operator=(const logger&) = delete;
    logger(logger&&) = delete;
    logger& operator=(logger&&) = delete;

    std::optional<value_t> record(label_t label, value_t value);
    std::optional<value_t> read(const label_t& label) const;
    std::optional<value_t> erase(const label_t& label);

    std::size_t size() const;
    std::size_t journal_size() const;

    iterator begin() const;
    iterator end() const;
    std::vector<std::pair<label_t, value_t>> range(label_t from, label_t to) const;

    void summary();
    void compact();
    void flush();

    // test accessors
    std::size_t ram_entries() const;
    std::size_t evicted_entries() const;

private:
    struct entry {
        value_t value;
        bool in_ram = false;
        std::size_t approx_ram = 0;
        bool clock_ref = false;
    };

    void load();
    void load_journal(const std::filesystem::path& path, bool allow_missing);
    void load_summary(const std::filesystem::path& path);
    void apply_replay(const journal_record& rec);

    void append_journal(const journal_record& rec);
    void ensure_journal_open();
    void maybe_fsync_after_append();
    void do_fsync();
    void sync_dir();

    void apply_record_memory(label_t label, value_t value, bool from_replay);
    void apply_erase_memory(label_t label, bool from_replay);

    std::optional<value_t> read_from_disk(const label_t& label) const;
    void touch_ram(label_t label);
    void maybe_evict();
    std::size_t entry_ram_bytes(const label_t& label, const value_t& value) const;

    void rewrite_journal_with_live_records();
    std::vector<journal_record> live_records_sorted() const;

    std::filesystem::path dir_;
    std::filesystem::path journal_path_;
    std::filesystem::path summary_path_;
    config cfg_;

    std::map<label_t, entry> entries_; // sorted by label (C6/S support)

    // CLOCK list over labels currently in RAM.
    std::vector<label_t> clock_hand_labels_;
    std::size_t clock_hand_ = 0;
    std::size_t ram_bytes_ = 0;

    mutable int journal_fd_ = -1;
    std::size_t journal_bytes_ = 0;
    std::size_t pending_ops_since_fsync_ = 0;
    bool closed_ = false;
};

} // namespace lablog
