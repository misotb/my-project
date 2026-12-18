#pragma once

#include "lablog/lablog.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

inline std::filesystem::path make_temp_dir(const std::string& name) {
    static std::mt19937_64 rng(123456789);
    for (int i = 0; i < 1000; ++i) {
        auto p = std::filesystem::temp_directory_path() /
                 ("lablog_" + name + "_" + std::to_string(rng()));
        std::error_code ec;
        if (std::filesystem::create_directories(p, ec)) return p;
    }
    throw std::runtime_error("cannot create temp dir");
}

inline std::vector<unsigned char> read_bytes(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    in.seekg(0, std::ios::end);
    auto sz = in.tellg();
    if (sz < 0) return {};
    in.seekg(0, std::ios::beg);
    std::vector<unsigned char> b(static_cast<std::size_t>(sz));
    if (sz > 0) in.read(reinterpret_cast<char*>(b.data()), sz);
    return b;
}

inline void write_bytes(const std::filesystem::path& p, const std::vector<unsigned char>& b) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}

inline std::string hex_bytes(const std::vector<unsigned char>& b) {
    static const char* d = "0123456789abcdef";
    std::string out;
    for (std::size_t i = 0; i < b.size(); ++i) {
        if (i) out.push_back(' ');
        out.push_back(d[(b[i] >> 4) & 0xF]);
        out.push_back(d[b[i] & 0xF]);
    }
    return out;
}

inline std::vector<unsigned char> hex_to_bytes(const std::string& s) {
    std::vector<unsigned char> out;
    int hi = -1;
    for (char c : s) {
        int v = -1;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
        else continue;
        if (hi < 0) hi = v;
        else {
            out.push_back(static_cast<unsigned char>((hi << 4) | v));
            hi = -1;
        }
    }
    return out;
}
