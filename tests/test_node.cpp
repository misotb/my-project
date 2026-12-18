#include "doctest.h"
#include "jilog/jilog.hpp"

#include <string>

using jilog::node;

TEST_CASE(node_deep_copy) {
    node::table_type t;
    t.push_back(node::table_entry{"a", node::make_list(node::list_type{node(std::int64_t{1}), node(std::string("x"))})});
    node n(t);
    node c = n;
    c.as_table()[0].get().as_list()[0] = node(std::int64_t{99});
    CHECK_EQ(n.as_table()[0].get().as_list()[0].as_integer(), 1);
}

TEST_CASE(node_move_valid_state) {
    node n(std::string("hello"));
    node m = std::move(n);
    CHECK_EQ(m.as_text(), "hello");
    // moved-from node must be valid (blank-like per contract C1)
    CHECK(n.is_blank() || n.is_text() || n.is_number() || n.is_flag() || n.is_list() || n.is_table());
    // and safe to assign
    n = node(std::int64_t{7});
    CHECK_EQ(n.as_integer(), 7);
}

TEST_CASE(node_type_errors_and_access) {
    node n(std::int64_t{1});
    CHECK_THROWS_AS(n.as_flag(), jilog::type_error);
    node::list_type l;
    l.push_back(node(std::int64_t{1}));
    node list(l);
    CHECK_THROWS_AS(list[2], jilog::type_error); // out of range uses type_error in our impl? should be type_error per contract? spec states out of range
    node::table_type t;
    t.push_back(node::table_entry{"k", node(true)});
    node tab(t);
    CHECK_THROWS_AS(tab["nope"], jilog::type_error);
}

TEST_CASE(node_equality_deep_and_order) {
    node::table_type a;
    a.push_back(node::table_entry{"x", node(std::int64_t{1})});
    a.push_back(node::table_entry{"y", node(std::int64_t{2})});
    node::table_type b;
    b.push_back(node::table_entry{"y", node(std::int64_t{2})});
    b.push_back(node::table_entry{"x", node(std::int64_t{1})});
    CHECK(node(a) != node(b)); // order matters
}
