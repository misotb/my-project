#include "lablog/lablog.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <system_error>
#include <vector>
#include <limits>

namespace lablog {
namespace {

constexpr std::uint32_t kMagic = 0x4C42414Cu; // 'LABL' little-endian bytes 4C 41 42 4C
constexpr std::uint32_t kVersion = 1;
constexpr std::size_t kHeaderSize = 16;

std::error_code errno_ec() { return std::error_code(errno, std::generic_category()); }

void write_u32_le(std::string& out, std::uint32_t v) {
    out.push_back(static_cast<char>(v & 0xFFu));
    out.push_back(static_cast<char>((v >> 8) & 0xFFu));
    out.push_back(static_cast<char>((v >> 16) & 0xFFu));
    out.push_back(static_cast<char>((v >> 24) & 0xFFu));
}

void write_u64_le(std::string& out, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<char>((v >> (8 * i)) & 0xFFu));
}

std::uint32_t read_u32_le(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint64_t read_u64_le(const unsigned char* p) {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(p[i]) << (8 * i);
    return v;
}

std::string encode_payload(const journal_record& rec) {
    std::string out;
    out.push_back(static_cast<char>(rec.op));
    write_u64_le(out, rec.label);
    if (rec.op == op_code::record) {
        write_u32_le(out, static_cast<std::uint32_t>(rec.value.size()));
        out.append(rec.value);
    }
    return out;
}

std::string encode_record_bytes(const journal_record& rec) {
    const std::string payload = encode_payload(rec);
    std::string out;
    out.reserve(4 + payload.size() + 4);
    write_u32_le(out, static_cast<std::uint32_t>(payload.size()));
    out.append(payload); // R=1: payload then CRC
    write_u32_le(out, crc32(payload.data(), payload.size()));
    return out;
}

std::vector<unsigned char> read_file_bytes(const std::filesystem::path& path, bool allow_missing) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (allow_missing) return {};
        throw io_error("cannot open file " + path.string(), errno_ec());
    }
    in.seekg(0, std::ios::end);
    std::streamoff sz = in.tellg();
    if (sz < 0) throw io_error("cannot stat file " + path.string(), errno_ec());
    in.seekg(0, std::ios::beg);
    std::vector<unsigned char> buf(static_cast<std::size_t>(sz));
    if (!buf.empty()) in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    if (!in.good() && !in.eof()) throw io_error("cannot read file " + path.string(), errno_ec());
    return buf;
}

void write_file_atomic(const std::filesystem::path& path, const std::vector<unsigned char>& bytes) {
    const std::filesystem::path tmp = path.string() + ".tmp";
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) throw io_error("cannot open temp file " + tmp.string(), errno_ec());
    std::size_t off = 0;
    while (off < bytes.size()) {
        ssize_t w = ::write(fd, bytes.data() + off, bytes.size() - off);
        if (w < 0) {
            auto ec = errno_ec();
            ::close(fd);
            ::unlink(tmp.c_str());
            throw io_error("cannot write temp file " + tmp.string(), ec);
        }
        off += static_cast<std::size_t>(w);
    }
    if (::fsync(fd) != 0) {
        auto ec = errno_ec();
        ::close(fd);
        ::unlink(tmp.c_str());
        throw io_error("cannot fsync temp file " + tmp.string(), ec);
    }
    if (::close(fd) != 0) {
        auto ec = errno_ec();
        ::unlink(tmp.c_str());
        throw io_error("cannot close temp file " + tmp.string(), ec);
    }
    std::error_code rec;
    std::filesystem::rename(tmp, path, rec);
    if (rec) {
        ::unlink(tmp.c_str());
        throw io_error("cannot rename temp file " + tmp.string(), rec);
    }
    // fsync directory for durability of rename
    int dfd = ::open(path.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd >= 0) {
        ::fsync(dfd); // best-effort but important; ignore error except we can throw
        int rc = ::fsync(dfd);
        (void)rc;
        ::close(dfd);
    }
}

std::vector<unsigned char> make_header() {
    std::vector<unsigned char> h(kHeaderSize, 0);
    // magic bytes: 4C 41 42 4C
    h[0] = 0x4C; h[1] = 0x41; h[2] = 0x42; h[3] = 0x4C;
    // version 1 LE
    h[4] = 0x01; h[5] = 0x00; h[6] = 0x00; h[7] = 0x00;
    return h;
}

void check_header(const std::vector<unsigned char>& bytes, const std::filesystem::path& path) {
    if (bytes.size() < kHeaderSize) {
        throw corrupt_error("file too small for header: " + path.string(), 0);
    }
    if (!(bytes[0] == 0x4C && bytes[1] == 0x41 && bytes[2] == 0x42 && bytes[3] == 0x4C)) {
        throw corrupt_error("bad magic in " + path.string(), 0);
    }
    const std::uint32_t ver = read_u32_le(bytes.data() + 4);
    if (ver != kVersion) {
        throw unknown_version(ver, 4);
    }
    for (std::size_t i = 8; i < 16; ++i) {
        if (bytes[i] != 0) throw corrupt_error("non-zero reserved header bytes in " + path.string(), i);
    }
}

struct parse_result {
    std::vector<journal_record> records;
    std::size_t good_bytes = 0; // bytes consumed including header
    bool had_tail = false;
};

parse_result parse_journal_bytes(const std::vector<unsigned char>& bytes, const std::filesystem::path& path) {
    parse_result res;
    if (bytes.empty()) {
        res.good_bytes = 0;
        return res;
    }
    check_header(bytes, path);
    std::size_t pos = kHeaderSize;
    res.good_bytes = kHeaderSize;
    while (pos < bytes.size()) {
        const std::size_t rec_start = pos;
        if (bytes.size() - pos < 4) {
            // truncated length field -> tail break
            res.had_tail = true;
            return res;
        }
        const std::uint32_t payload_len = read_u32_le(bytes.data() + pos);
        const std::size_t need = 4ull + static_cast<std::size_t>(payload_len) + 4ull; // R=1: len + payload + crc
        if (bytes.size() - pos < need) {
            // truncated record -> tail break
            res.had_tail = true;
            return res;
        }
        const unsigned char* payload = bytes.data() + pos + 4;
        const std::uint32_t stored_crc = read_u32_le(bytes.data() + pos + 4 + payload_len);
        const std::uint32_t actual_crc = crc32(payload, payload_len);
        if (stored_crc != actual_crc) {
            // damaged record. If this is at a point where it could be a torn tail, treat as tail.
            // But spec distinguishes: "битый байт внутри payload одной записи -> эта запись и всё после неё отбрасываются"
            // also "обрыв хвоста ... штатная ситуация".
            // We'll treat CRC mismatch as truncation/discard of this and following records.
            // For random garbage in whole file, header check will catch most; CRC mismatch after header -> corrupt/tail.
            // To satisfy "random garbage -> partial recovery or corrupt_error, never crash": we can throw corrupt_error if
            // it looks like corruption not at clean tail boundary? But easier/safer: discard tail (partial recovery) is allowed.
            // However test 12 says "битый байт внутри payload одной записи -> эта запись и всё после неё отбрасываются".
            // That means no exception, just discard.
            res.had_tail = true;
            return res;
        }
        if (payload_len < 1) {
            res.had_tail = true;
            return res;
        }
        journal_record rec;
        const std::uint8_t op = payload[0];
        if (op == static_cast<std::uint8_t>(op_code::record)) rec.op = op_code::record;
        else if (op == static_cast<std::uint8_t>(op_code::erase)) rec.op = op_code::erase;
        else {
            res.had_tail = true;
            return res;
        }
        std::size_t p = 1;
        if (payload_len - p < 8) { res.had_tail = true; return res; }
        rec.label = read_u64_le(payload + p);
        p += 8;
        if (rec.op == op_code::record) {
            if (payload_len - p < 4) { res.had_tail = true; return res; }
            const std::uint32_t vlen = read_u32_le(payload + p);
            p += 4;
            if (payload_len - p < vlen) { res.had_tail = true; return res; }
            rec.value.assign(reinterpret_cast<const char*>(payload + p), reinterpret_cast<const char*>(payload + p + vlen));
            p += vlen;
            if (p != payload_len) { res.had_tail = true; return res; }
        } else {
            if (p != payload_len) { res.had_tail = true; return res; }
        }
        res.records.push_back(std::move(rec));
        pos = rec_start + need;
        res.good_bytes = pos;
    }
    return res;
}

} // namespace

// ---- logger journal/file helpers ----

void logger::ensure_journal_open() {
    if (journal_fd_ >= 0) return;
    journal_fd_ = ::open(journal_path_.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (journal_fd_ < 0) throw io_error("cannot open journal " + journal_path_.string(), errno_ec());
}

void logger::do_fsync() {
    if (journal_fd_ < 0) return;
    if (::fsync(journal_fd_) != 0) throw io_error("cannot fsync journal " + journal_path_.string(), errno_ec());
    pending_ops_since_fsync_ = 0;
}

void logger::sync_dir() {
    int dfd = ::open(dir_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd >= 0) {
        if (::fsync(dfd) != 0) {
            auto ec = errno_ec();
            ::close(dfd);
            throw io_error("cannot fsync dir " + dir_.string(), ec);
        }
        ::close(dfd);
    }
}

void logger::maybe_fsync_after_append() {
    // F=1 for v=2: deferred grouped, not later than N ops, and mandatory at summary/compact/destructor.
    // N = 4 + (v mod 4) = 6
    if (cfg_.fsync_group_n == 0) {
        do_fsync();
        return;
    }
    if (pending_ops_since_fsync_ >= cfg_.fsync_group_n) {
        do_fsync();
    }
}

void logger::append_journal(const journal_record& rec) {
    ensure_journal_open();
    const std::string bytes = encode_record_bytes(rec);
    std::size_t off = 0;
    std::size_t written_total = 0;
    while (off < bytes.size()) {
        ssize_t w = ::write(journal_fd_, bytes.data() + off, bytes.size() - off);
        if (w < 0) {
            throw io_error("cannot write journal " + journal_path_.string(), errno_ec());
        }
        off += static_cast<std::size_t>(w);
        written_total += static_cast<std::size_t>(w);
        if (cfg_.crash_hook) {
            cfg_.crash_hook(written_total); // may throw to simulate crash
        }
    }
    journal_bytes_ += bytes.size();
    ++pending_ops_since_fsync_;

    // Simulate crash after record bytes are in file but before fsync.
    if (cfg_.crash_without_fsync) {
        if (cfg_.crash_hook) cfg_.crash_hook(SIZE_MAX);
        throw io_error("simulated crash before fsync", std::make_error_code(std::errc::io_error));
    }

    maybe_fsync_after_append();
}

void logger::load_journal(const std::filesystem::path& path, bool allow_missing) {
    const auto bytes = read_file_bytes(path, allow_missing);
    if (bytes.empty()) {
        if (std::filesystem::exists(path)) {
            // empty file: will be initialized with header on first use
            journal_bytes_ = 0;
            return;
        }
        journal_bytes_ = 0;
        return;
    }
    parse_result pr = parse_journal_bytes(bytes, path);
    for (const auto& r : pr.records) apply_replay(r);
    // If there was tail garbage/truncation, truncate file to good bytes.
    if (pr.had_tail && pr.good_bytes < bytes.size()) {
        // trim file to last good record boundary
        std::error_code ec;
        std::filesystem::resize_file(path, pr.good_bytes, ec);
        if (ec) throw io_error("cannot truncate journal " + path.string(), ec);
        int dfd = ::open(dir_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dfd >= 0) { ::fsync(dfd); ::close(dfd); }
    }
    journal_bytes_ = pr.good_bytes;
}

void logger::load_summary(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return;
    const auto bytes = read_file_bytes(path, false);
    if (bytes.empty()) throw corrupt_error("empty summary file " + path.string(), 0);
    check_header(bytes, path);
    // summary is header + record-encoded live records sorted by label
    parse_result pr = parse_journal_bytes(bytes, path);
    if (pr.had_tail) {
        throw corrupt_error("corrupted summary file " + path.string(), pr.good_bytes);
    }
    // apply as records (all should be record ops)
    for (const auto& r : pr.records) {
        if (r.op != op_code::record) throw corrupt_error("erase record in summary " + path.string(), 0);
        apply_replay(r);
    }
}

std::vector<journal_record> logger::live_records_sorted() const {
    std::vector<journal_record> out;
    out.reserve(entries_.size());
    for (const auto& [label, e] : entries_) {
        (void)e;
        // need value (may be evicted)
        journal_record r;
        r.op = op_code::record;
        r.label = label;
        if (e.in_ram) {
            r.value = e.value;
        } else {
            auto v = read_from_disk(label);
            if (!v.has_value()) {
                throw corrupt_error("missing evicted value for label during summary", 0);
            }
            r.value = *v;
        }
        out.push_back(std::move(r));
    }
    return out;
}

void logger::rewrite_journal_with_live_records() {
    const std::vector<unsigned char> header = make_header();
    std::vector<unsigned char> bytes = header;
    const auto recs = live_records_sorted();
    for (const auto& r : recs) {
        const std::string rec_bytes = encode_record_bytes(r);
        bytes.insert(bytes.end(), rec_bytes.begin(), rec_bytes.end());
    }
    write_file_atomic(journal_path_, bytes);
    // reopen fd
    if (journal_fd_ >= 0) {
        ::close(journal_fd_);
        journal_fd_ = -1;
    }
    ensure_journal_open();
    // after atomic replace, we're at new state; consider it fsynced.
    journal_bytes_ = bytes.size();
    pending_ops_since_fsync_ = 0;
}

void logger::summary() {
    // F=1 requires fsync before summary/compact
    if (pending_ops_since_fsync_ > 0) do_fsync();

    const std::vector<unsigned char> header = make_header();
    std::vector<unsigned char> bytes = header;
    const auto recs = live_records_sorted();
    for (const auto& r : recs) {
        const std::string rec_bytes = encode_record_bytes(r);
        bytes.insert(bytes.end(), rec_bytes.begin(), rec_bytes.end());
    }
    write_file_atomic(summary_path_, bytes);

    // after successful summary, truncate journal to header
    if (journal_fd_ >= 0) {
        ::close(journal_fd_);
        journal_fd_ = -1;
    }
    write_file_atomic(journal_path_, header);
    ensure_journal_open();
    journal_bytes_ = header.size();
    pending_ops_since_fsync_ = 0;
}

void logger::compact() {
    if (pending_ops_since_fsync_ > 0) do_fsync();
    // Compaction: drop applied history, keep live state as record ops; also can keep tombstones? 
    // C2 says tombstone survives compaction until label really disappeared from state.
    // If we rewrite journal to contain only live records, labels not present have disappeared => tombstones not needed.
    // That satisfies C2.
    rewrite_journal_with_live_records();
}

std::size_t logger::journal_size() const { return journal_bytes_; }

} // namespace lablog
