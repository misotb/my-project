#pragma once

#include <cmath>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace mini {

struct test_case {
  std::string name;
  void (*function)();
};

inline std::vector<test_case>& registry() {
  static std::vector<test_case> cases;
  return cases;
}

struct registrar {
  registrar(const char* name, void (*function)()) { registry().push_back({name, function}); }
};

inline int& failure_count() {
  static int count = 0;
  return count;
}

inline void report(const char* file, int line, const std::string& message) {
  ++failure_count();
  std::cerr << "    FAIL " << file << ':' << line << ": " << message << '\n';
}

template <typename T>
std::string printable(const T& value) {
  std::ostringstream out;
  out << value;
  return out.str();
}

template <typename A, typename B>
void expect_equal(const char* expression_a, const char* expression_b, const A& a, const B& b,
                  const char* file, int line) {
  if (!(a == b)) {
    report(file, line, std::string("EXPECT_EQ(") + expression_a + ", " + expression_b +
                           ") -> " + printable(a) + " != " + printable(b));
  }
}

inline int run(const std::string& filter) {
  int failed = 0;
  for (const auto& test : registry()) {
    if (!filter.empty() && test.name.find(filter) == std::string::npos) {
      continue;
    }
    const int before = failure_count();
    std::cout << "[ RUN      ] " << test.name << '\n';
    try {
      test.function();
    } catch (const std::exception& ex) {
      report("test", 0, "unexpected exception: " + std::string(ex.what()));
    } catch (...) {
      report("test", 0, "unexpected unknown exception");
    }
    if (failure_count() == before) {
      std::cout << "[       OK ] " << test.name << '\n';
    } else {
      ++failed;
      std::cout << "[  FAILED  ] " << test.name << '\n';
    }
  }
  std::cout << "Failures: " << failure_count() << '\n';
  return failed;
}

}  // namespace mini

#define TEST(name)                                                              \
  static void name();                                                           \
  static ::mini::registrar registrar_##name(#name, &name);                      \
  static void name()

#define EXPECT_TRUE(expression)                                                 \
  do {                                                                          \
    if (!(expression)) {                                                        \
      ::mini::report(__FILE__, __LINE__, "EXPECT_TRUE(" #expression ")");       \
    }                                                                           \
  } while (false)

#define EXPECT_FALSE(expression)                                                \
  do {                                                                          \
    if (expression) {                                                           \
      ::mini::report(__FILE__, __LINE__, "EXPECT_FALSE(" #expression ")");      \
    }                                                                           \
  } while (false)

#define ASSERT_TRUE(expression)                                                 \
  do {                                                                          \
    if (!(expression)) {                                                        \
      ::mini::report(__FILE__, __LINE__, "ASSERT_TRUE(" #expression ")");       \
      return;                                                                   \
    }                                                                           \
  } while (false)

#define EXPECT_EQ(a, b) ::mini::expect_equal(#a, #b, (a), (b), __FILE__, __LINE__)

#define EXPECT_NEAR(a, b, tolerance)                                            \
  do {                                                                          \
    const double lhs = static_cast<double>(a);                                  \
    const double rhs = static_cast<double>(b);                                  \
    const double eps = static_cast<double>(tolerance);                          \
    if (!(std::fabs(lhs - rhs) <= eps)) {                                       \
      ::mini::report(__FILE__, __LINE__, std::string("EXPECT_NEAR(" #a ", " #b   \
                                                     ") -> ") +                 \
                                         std::to_string(lhs) + " vs " +         \
                                         std::to_string(rhs));                  \
    }                                                                           \
  } while (false)

#define EXPECT_THROWS(stmt, exception_type)                                     \
  do {                                                                          \
    bool caught = false;                                                        \
    try {                                                                       \
      stmt;                                                                     \
    } catch (const exception_type&) {                                           \
      caught = true;                                                            \
    }                                                                           \
    if (!caught) {                                                              \
      ::mini::report(__FILE__, __LINE__, "EXPECT_THROWS(" #stmt ", " #exception_type ")"); \
    }                                                                           \
  } while (false)
