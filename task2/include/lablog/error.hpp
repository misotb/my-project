#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <system_error>

namespace lablog {

class error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class io_error : public error {
public:
    io_error(const std::string& message, std::error_code code)
        : error(message + ": " + code.message()), code_(code) {}

    const std::error_code& code() const noexcept { return code_; }

private:
    std::error_code code_;
};

class corrupt_error : public error {
public:
    corrupt_error(const std::string& message, std::uint64_t offset)
        : error(message + " at offset " + std::to_string(offset)), offset_(offset) {}

    std::uint64_t offset() const noexcept { return offset_; }

private:
    std::uint64_t offset_ = 0;
};

class unknown_version : public corrupt_error {
public:
    unknown_version(std::uint32_t version, std::uint64_t offset)
        : corrupt_error("unknown version " + std::to_string(version), offset),
          version_(version) {}

    std::uint32_t version() const noexcept { return version_; }

private:
    std::uint32_t version_ = 0;
};

} // namespace lablog
