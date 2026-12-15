#include "test_framework.hpp"
#include "helpers.hpp"

#include "jilog/jilog.hpp"

#include <sstream>
#include <string>

TEST(node_deep_copy) {
    auto n = make_table({{"a", jilog::node::make_list({jilog::node(1), jilog::node("x")})}});
    auto copy = n;
    copy.as_table().entries[0].value.as_list()[0] = jilog::node(42);
    CHECK(n["a"][0].as_integer() == 1);
    CHECK(copy["a"][0].as_integer() == 42);
}

TEST(node_move_leaves_blank) {
    auto n = jilog::node::make_list({jilog::node(1)});
    auto moved = std::move(n);
    CHECK(n.get_kind() == jilog::node::kind::blank);
    CHECK(moved[0].as_integer() == 1);
}

TEST(node_out_of_range_and_type_error) {
    auto n = jilog::node::make_list({jilog::node(1)});
    THROWS((void)n[1], jilog::type_error);
    THROWS((void)n["missing"], jilog::type_error);
    THROWS((void)jilog::node(1).as_flag(), jilog::type_error);
    CHECK(jilog::node(true).as_flag());
}

TEST(node_deep_equality_insertion_order) {
    auto a = make_table({{"x", jilog::node(1)}, {"y", jilog::node(2)}});
    auto b = make_table({{"y", jilog::node(2)}, {"x", jilog::node(1)}});
    CHECK(a != b);
    auto a2 = a;
    CHECK(a == a2);
    CHECK(jilog::node(1) != jilog::node(1.0));
}

TEST(node_ostream_compact) {
    std::ostringstream os;
    os << jilog::node::make_list({jilog::node(1), jilog::node(nullptr)});
    EQ(os.str(), "[1,null]");
}
