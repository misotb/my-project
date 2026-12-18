#include "lablog/lablog.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <system_error>

namespace lablog {
namespace {

std::error_code errno_ec() { return std::error_code(errno, std::generic_category()); }

std::vector<unsigned char> make_header_bytes() {
    return std::vector<unsigned char>{
        0x4C, 0x41, 0x42, 0x4C, // LABL
        0x01, 0x00, 0x00, 0x00, // version 1
        0x00, 0x00, 0x00, 0x00, // reserved
        0x00, 0x00, 0x00, 0x00
    };
}

void write_all_fd(int fd, const unsigned char* data, std::size_t size, const std::filesystem::path& path) {
    std::size_t off = 0;
    while (off < size) {
        ssize_t w = ::write(fd, data + off, size - off);
        if (w < 0) throw io_error("cannot write " + path.string(), errno_ec());
        off += static_cast<std::size_t>(w);
    }
}

void fsync_fd(int fd, const std::filesystem::path& path) {
    if (::fsync(fd) != 0) throw io_error("cannot fsync " + path.string(), errno_ec());
}

} // namespace

logger::logger(std::filesystem::path dir, config cfg)
    : dir_(std::move(dir)), journal_path_(dir_ / "journal.bin"), summary_path_(dir_ / "summary.bin"), cfg_(std::move(cfg)) {
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    if (ec) throw io_error("cannot create dir " + dir_.string(), ec);

    load();
    // Ensure journal exists with header.
    if (!std::filesystem::exists(journal_path_)) {
        const auto h = make_header_bytes();
        int fd = ::open(journal_path_.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd < 0) throw io_error("cannot create journal " + journal_path_.string(), errno_ec());
        try {
            write_all_fd(fd, h.data(), h.size(), journal_path_);
            fsync_fd(fd, journal_path_);
        } catch (...) {
            ::close(fd);
            throw;
        }
        ::close(fd);
        sync_dir();
        journal_bytes_ = h.size();
    } else {
        // if exists but empty (0 bytes) -> append header
        const auto sz = std::filesystem::file_size(journal_path_, ec);
        if (ec) throw io_error("cannot stat journal " + journal_path_.string(), ec);
        if (sz == 0) {
            const auto h = make_header_bytes();
            int fd = ::open(journal_path_.c_str(), O_WRONLY | O_APPEND | O_CLOEXEC, 0644);
            if (fd < 0) throw io_error("cannot open journal " + journal_path_.string(), errno_ec());
            try {
                write_all_fd(fd, h.data(), h.size(), journal_path_);
                fsync_fd(fd, journal_path_);
            } catch (...) {
                ::close(fd);
                throw;
            }
            ::close(fd);
            journal_bytes_ = h.size();
        }
    }
    ensure_journal_open();
    // Seek to end not needed with O_APPEND, but track size.
    if (journal_bytes_ == 0) {
        std::error_code ec2;
        journal_bytes_ = static_cast<std::size_t>(std::filesystem::file_size(journal_path_, ec2));
        if (ec2) journal_bytes_ = 0;
    }
}

logger::~logger() {
    try {
        if (journal_fd_ >= 0) {
            if (pending_ops_since_fsync_ > 0) {
                ::fsync(journal_fd_);
            }
            ::close(journal_fd_);
            journal_fd_ = -1;
        }
    } catch (...) {
        if (journal_fd_ >= 0) {
            ::close(journal_fd_);
            journal_fd_ = -1;
        }
    }
}

void logger::load() {
    // Load summary first, then journal (journal overlays summary)
    load_summary(summary_path_);
    load_journal(journal_path_, true);
}

void logger::apply_replay(const journal_record& rec) {
    if (rec.op == op_code::record) {
        apply_record_memory(rec.label, rec.value, true);
    } else {
        apply_erase_memory(rec.label, true);
    }
}

std::size_t logger::entry_ram_bytes(const label_t&, const value_t& value) const {
    // rough accounting: key + value + overhead
    return sizeof(label_t) + value.size() + sizeof(entry) + 32;
}

void logger::touch_ram(label_t label) {
    auto it = entries_.find(label);
    if (it == entries_.end() || !it->second.in_ram) return;
    it->second.clock_ref = true;
}

void logger::maybe_evict() {
    if (cfg_.ram_limit == 0) return;
    std::size_t steps = 0;
    const std::size_t max_steps = clock_hand_labels_.size() * 2 + 2;
    while (ram_bytes_ > cfg_.ram_limit && !clock_hand_labels_.empty()) {
        if (clock_hand_ >= clock_hand_labels_.size()) clock_hand_ = 0;
        const label_t cand = clock_hand_labels_[clock_hand_];
        auto it = entries_.find(cand);
        if (it == entries_.end() || !it->second.in_ram) {
            clock_hand_labels_.erase(clock_hand_labels_.begin() + static_cast<long>(clock_hand_));
            if (clock_hand_ >= clock_hand_labels_.size()) clock_hand_ = 0;
            steps = 0;
            continue;
        }
        if (it->second.clock_ref) {
            it->second.clock_ref = false;
            clock_hand_ = (clock_hand_ + 1) % clock_hand_labels_.size();
            ++steps;
            if (steps > max_steps) {
                // force evict current hand to guarantee progress
                steps = 0;
                continue;
            }
            continue;
        }
        // evict
        ram_bytes_ -= std::min(ram_bytes_, it->second.approx_ram);
        it->second.value.clear();
        it->second.value.shrink_to_fit();
        it->second.in_ram = false;
        it->second.approx_ram = 0;
        it->second.clock_ref = false;
        clock_hand_labels_.erase(clock_hand_labels_.begin() + static_cast<long>(clock_hand_));
        if (clock_hand_ >= clock_hand_labels_.size()) clock_hand_ = 0;
        steps = 0;
        if (clock_hand_labels_.empty()) break;
    }
}

void logger::apply_record_memory(label_t label, value_t value, bool from_replay) {
    auto it = entries_.find(label);
    const std::size_t new_bytes = entry_ram_bytes(label, value);
    if (it != entries_.end()) {
        if (it->second.in_ram) {
            ram_bytes_ -= std::min(ram_bytes_, it->second.approx_ram);
            it->second.value = std::move(value);
            it->second.approx_ram = new_bytes;
            it->second.clock_ref = !from_replay; // on replay just load; on live touch
            ram_bytes_ += new_bytes;
        } else {
            // was evicted; bring into RAM with new value
            it->second.value = std::move(value);
            it->second.in_ram = true;
            it->second.approx_ram = new_bytes;
            it->second.clock_ref = true;
            ram_bytes_ += new_bytes;
            clock_hand_labels_.push_back(label);
        }
    } else {
        entry e;
        e.value = std::move(value);
        e.in_ram = true;
        e.approx_ram = new_bytes;
        e.clock_ref = true;
        ram_bytes_ += new_bytes;
        entries_.emplace(label, std::move(e));
        clock_hand_labels_.push_back(label);
    }
    maybe_evict();
}

void logger::apply_erase_memory(label_t label, bool) {
    auto it = entries_.find(label);
    if (it == entries_.end()) return;
    if (it->second.in_ram) {
        ram_bytes_ -= std::min(ram_bytes_, it->second.approx_ram);
    }
    // remove from clock list lazily? we'll erase by value (small lists in tests) or lazily.
    for (std::size_t i = 0; i < clock_hand_labels_.size(); ++i) {
        if (clock_hand_labels_[i] == label) {
            clock_hand_labels_.erase(clock_hand_labels_.begin() + static_cast<long>(i));
            if (clock_hand_ > i && clock_hand_ > 0) --clock_hand_;
            if (clock_hand_ >= clock_hand_labels_.size()) clock_hand_ = 0;
            break;
        }
    }
    entries_.erase(it);
}

std::optional<value_t> logger::record(label_t label, value_t value) {
    // C1: append journal first, then apply memory.
    std::optional<value_t> old;
    auto it = entries_.find(label);
    if (it != entries_.end()) {
        if (it->second.in_ram) old = it->second.value;
        else old = read_from_disk(label); // rare: overwritten evicted key; need old value
    }

    journal_record rec;
    rec.op = op_code::record;
    rec.label = label;
    rec.value = value;
    append_journal(rec);

    apply_record_memory(label, std::move(value), false);
    // compaction trigger T=2 for v=2 means only explicit compact() (per formula? wait)
    // T = (v + 3) mod 3. v=2 => (5 mod 3)=2. Yes T=2 => only explicit compact().
    return old;
}

std::optional<value_t> logger::read(const label_t& label) const {
    auto it = entries_.find(label);
    if (it == entries_.end()) return std::nullopt;
    if (it->second.in_ram) {
        // touch for CLOCK is logically a mutation of metadata; but method is const.
        // We'll cast away const for cache metadata.
        const_cast<logger*>(this)->touch_ram(label);
        return it->second.value;
    }
    // evicted: read from disk, load back into RAM (counts as access/touch)
    auto v = read_from_disk(label);
    if (!v.has_value()) return std::nullopt;
    // load into RAM
    const_cast<logger*>(this)->apply_record_memory(label, *v, false);
    // apply_record_memory sets clock_ref true; good.
    return v;
}

std::optional<value_t> logger::read_from_disk(const label_t& label) const {
    // Find latest state by scanning summary+journal is expensive but acceptable (small project).
    // Prefer latest journal state: since journal overlays summary, scan journal from end would be better.
    // Simpler: scan journal file bytes.
    std::optional<value_t> result;

    auto scan_file = [&](const std::filesystem::path& path, bool allow_missing) {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            if (allow_missing) return;
            throw io_error("cannot open file " + path.string(), errno_ec());
        }
        in.seekg(0, std::ios::end);
        std::streamoff sz = in.tellg();
        if (sz < 0) return;
        if (sz == 0) return;
        in.seekg(0, std::ios::beg);
        std::vector<unsigned char> bytes(static_cast<std::size_t>(sz));
        in.read(reinterpret_cast<char*>(bytes.data()), sz);
        if (bytes.size() < 16) return;
        // parse records
        std::size_t pos = 16;
        while (pos + 4 <= bytes.size()) {
            std::uint32_t payload_len = static_cast<std::uint32_t>(bytes[pos]) |
                                        (static_cast<std::uint32_t>(bytes[pos + 1]) << 8) |
                                        (static_cast<std::uint32_t>(bytes[pos + 2]) << 16) |
                                        (static_cast<std::uint32_t>(bytes[pos + 3]) << 24);
            std::size_t need = 4ull + payload_len + 4ull;
            if (pos + need > bytes.size()) break;
            const unsigned char* payload = bytes.data() + pos + 4;
            std::uint32_t stored_crc = static_cast<std::uint32_t>(bytes[pos + 4 + payload_len]) |
                                       (static_cast<std::uint32_t>(bytes[pos + 5 + payload_len]) << 8) |
                                       (static_cast<std::uint32_t>(bytes[pos + 6 + payload_len]) << 16) |
                                       (static_cast<std::uint32_t>(bytes[pos + 7 + payload_len]) << 24);
            std::uint32_t actual_crc = crc32(payload, payload_len);
            if (stored_crc != actual_crc) break;
            if (payload_len < 1) break;
            std::uint8_t op = payload[0];
            if (payload_len < 1 + 8) break;
            std::uint64_t lab = 0;
            for (int i = 0; i < 8; ++i) lab |= static_cast<std::uint64_t>(payload[1 + i]) << (8 * i);
            if (op == 0x01) {
                if (payload_len < 1 + 8 + 4) break;
                std::uint32_t vlen = static_cast<std::uint32_t>(payload[9]) |
                                     (static_cast<std::uint32_t>(payload[10]) << 8) |
                                     (static_cast<std::uint32_t>(payload[11]) << 16) |
                                     (static_cast<std::uint32_t>(payload[12]) << 24);
                if (payload_len != 1 + 8 + 4 + vlen) break;
                if (lab == label) {
                    result = std::string(reinterpret_cast<const char*>(payload + 13),
                                         reinterpret_cast<const char*>(payload + 13 + vlen));
                }
            } else if (op == 0x02) {
                if (payload_len != 1 + 8) break;
                if (lab == label) result.reset();
            } else {
                break;
            }
            pos += need;
        }
    };

    if (std::filesystem::exists(summary_path_)) scan_file(summary_path_, false);
    if (std::filesystem::exists(journal_path_)) scan_file(journal_path_, true);
    return result;
}

std::optional<value_t> logger::erase(const label_t& label) {
    auto it = entries_.find(label);
    std::optional<value_t> old;
    if (it == entries_.end()) {
        return std::nullopt;
    }
    if (it->second.in_ram) old = it->second.value;
    else old = read_from_disk(label);

    journal_record rec;
    rec.op = op_code::erase;
    rec.label = label;
    append_journal(rec);

    apply_erase_memory(label, false);
    return old;
}

std::size_t logger::size() const { return entries_.size(); }

logger::iterator::iterator(const logger* owner, std::vector<label_t> labels, std::size_t pos, bool is_end)
    : owner_(owner), labels_(std::move(labels)), pos_(pos), is_end_(is_end) {
    if (!is_end_) {
        skip_missing_forward();
        if (pos_ >= labels_.size()) is_end_ = true;
    }
}

void logger::iterator::skip_missing_forward() const {
    if (owner_ == nullptr) return;
    while (pos_ < labels_.size()) {
        // C5: множество меток фиксируется на момент создания; значения читаются при обращении.
        // Для стёртых меток до обращения: пропускаем (задокументировано в README).
        if (owner_->entries_.find(labels_[pos_]) != owner_->entries_.end()) return;
        ++pos_;
    }
}

logger::iterator::value_type logger::iterator::operator*() const {
    if (!is_end_) {
        skip_missing_forward();
        if (pos_ >= labels_.size()) {
            is_end_ = true;
            return {0, {}};
        }
    }
    const label_t label = labels_.at(pos_);
    auto v = owner_->read(label);
    if (!v.has_value()) {
        return {label, {}};
    }
    return {label, *v};
}

logger::iterator& logger::iterator::operator++() {
    ++pos_;
    if (pos_ >= labels_.size()) {
        is_end_ = true;
        return *this;
    }
    skip_missing_forward();
    if (pos_ >= labels_.size()) is_end_ = true;
    return *this;
}

bool logger::iterator::operator==(const iterator& other) const {
    if (owner_ != other.owner_) return false;
    if (is_end_ || other.is_end_) return is_end_ == other.is_end_;
    const bool end_a = (pos_ >= labels_.size());
    const bool end_b = (other.pos_ >= other.labels_.size());
    if (end_a || end_b) return end_a && end_b;
    return pos_ == other.pos_ && labels_.size() == other.labels_.size();
}

bool logger::iterator::operator!=(const iterator& other) const { return !(*this == other); }

logger::iterator logger::begin() const {
    std::vector<label_t> labels;
    labels.reserve(entries_.size());
    for (const auto& [k, _] : entries_) labels.push_back(k);
    return iterator(this, std::move(labels), 0);
}

logger::iterator logger::end() const {
    return iterator(this, {}, 0, true);
}

std::vector<std::pair<label_t, value_t>> logger::range(label_t from, label_t to) const {
    // S=1 for v=2: half-open numeric range [from, to), sorted by label (C6).
    std::vector<std::pair<label_t, value_t>> out;
    for (const auto& [k, e] : entries_) {
        if (k < from || k >= to) continue;
        (void)e;
        auto v = read(k);
        if (v.has_value()) out.emplace_back(k, *v);
    }
    return out;
}

void logger::flush() {
    if (pending_ops_since_fsync_ > 0) do_fsync();
}

std::size_t logger::ram_entries() const {
    std::size_t n = 0;
    for (const auto& [k, e] : entries_) if (e.in_ram) ++n;
    return n;
}

std::size_t logger::evicted_entries() const {
    std::size_t n = 0;
    for (const auto& [k, e] : entries_) if (!e.in_ram) ++n;
    return n;
}

} // namespace lablog
