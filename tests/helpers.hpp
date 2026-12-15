#pragma once

#include "jilog/jilog.hpp"

#include <initializer_list>
#include <sstream>
#include <utility>
#include <string>

inline jilog::node make_table(std::initializer_list<std::pair<std::string, jilog::node>> pairs) {
    jilog::node::table_t t;
    for (const auto& kv : pairs) {
        t.index.emplace(kv.first, t.entries.size());
        t.entries.push_back(jilog::node::table_entry{kv.first, kv.second});
    }
    return jilog::node::make_table(std::move(t));
}

inline jilog::reader reader2() {
    jilog::reader::options o;
    o.variant_a = 2;
    o.variant_b = 0;
    o.variant_c = 0;
    o.max_depth = 160;
    return jilog::reader(o);
}

inline jilog::writer writer2(bool pretty = false) {
    jilog::writer::options o;
    o.pretty = pretty;
    o.indent = 2;
    o.variant_a = 2;
    o.variant_d = 1;
    return jilog::writer(o);
}

inline jilog::writer writer_for(const jilog::reader::options& o) {
    jilog::writer::options wo;
    wo.variant_a = o.variant_a;
    return jilog::writer(wo);
}

inline std::string dump2(const jilog::node& n, bool pretty = false) {
    return writer2(pretty).dump(n);
}

inline std::string error_prefix(std::size_t line, std::size_t col) {
    return "ЖИ-1: строка " + std::to_string(line) + ", столбец " + std::to_string(col) + ":";
}
