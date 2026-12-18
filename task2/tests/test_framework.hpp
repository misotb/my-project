#pragma once

#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace tf {

struct test_case {
    std::string name;
    std::function<void()> fn;
};

inline std::vector<test_case>& registry() {
    static std::vector<test_case> cases;
    return cases;
}

struct registrar {
    registrar(const char* name, std::function<void()> fn) {
        registry().push_back({name, std::move(fn)});
    }
};

class failure : public std::exception {
public:
    failure(std::string message, const char* file, int line)
        : message_(std::move(message)), file_(file), line_(line) {}
    const char* what() const noexcept override { return message_.c_str(); }
    const char* file() const noexcept { return file_; }
    int line() const noexcept { return line_; }
private:
    std::string message_;
    const char* file_;
    int line_;
};

inline std::string pretty(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 0x20 || c > 0x7E) {
            static const char* hex = "0123456789abcdef";
            out += "\\x";
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0xF]);
        } else out.push_back(static_cast<char>(c));
    }
    return out;
}

inline void eq_str(const std::string& a, const std::string& b, const char* ae, const char* be,
                   const char* file, int line) {
    if (a != b) {
        std::ostringstream msg;
        msg << ae << " == " << be << " failed\n  actual:   [" << pretty(a) << "]\n  expected: [" << pretty(b) << "]";
        throw failure(msg.str(), file, line);
    }
}

inline void check(bool cond, const char* expr, const char* file, int line) {
    if (!cond) throw failure(std::string("check failed: ") + expr, file, line);
}

inline int run_all() {
    int failed = 0;
    for (const auto& tc : registry()) {
        try {
            tc.fn();
            std::cout << "[ OK ] " << tc.name << '\n';
        } catch (const failure& f) {
            ++failed;
            std::cout << "[FAIL] " << tc.name << " (" << f.file() << ':' << f.line() << ")\n"
                      << "       " << f.what() << '\n';
        } catch (const std::exception& e) {
            ++failed;
            std::cout << "[FAIL] " << tc.name << " (unexpected exception: " << e.what() << ")\n";
        } catch (...) {
            ++failed;
            std::cout << "[FAIL] " << tc.name << " (unknown exception)\n";
        }
    }
    std::cout << "tests: " << registry().size() << ", failed: " << failed << '\n';
    return failed == 0 ? 0 : 1;
}

} // namespace tf

#define TEST(name) \
    static void name(); \
    static ::tf::registrar reg_##name(#name, name); \
    static void name()

#define CHECK(expr) ::tf::check(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
#define EQ(a, b) ::tf::eq_str(std::string(a), std::string(b), #a, #b, __FILE__, __LINE__)
#define EQ_NUM(a, b) ::tf::check((a) == (b), #a " == " #b, __FILE__, __LINE__)
#define THROWS(expr, exc) \
    do { \
        bool caught = false; \
        try { (void)(expr); } catch (const exc&) { caught = true; } \
        CHECK(caught); \
    } while (false)
#define THROWS_WITH_PREFIX(expr, prefix) \
    do { \
        bool caught = false; \
        try { (void)(expr); } catch (const ::jilog::syntax_error& e) { \
            caught = std::string(e.what()).rfind(prefix, 0) == 0; \
        } \
        CHECK(caught); \
    } while (false)
