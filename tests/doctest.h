#ifndef JILOG_MINI_DOCTEST_H
#define JILOG_MINI_DOCTEST_H
// Minimal local test shim (not the real doctest) to keep build offline.
// Supports a tiny subset used in this project.
#include <cstdlib>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace doctest {
struct TestCase { void (*fn)(); const char* name; };
inline std::vector<TestCase>& registry() { static std::vector<TestCase> r; return r; }
struct Reg { Reg(void (*fn)(), const char* name) { registry().push_back({fn,name}); } };
struct Context { int run() {
    int failed = 0;
    for (auto& t : registry()) {
        try { t.fn(); std::cout << "[OK] " << t.name << "\n"; }
        catch (const std::exception& e) { ++failed; std::cout << "[FAIL] " << t.name << ": " << e.what() << "\n"; }
        catch (...) { ++failed; std::cout << "[FAIL] " << t.name << ": unknown exception\n"; }
    }
    std::cout << (failed==0 ? "ALL TESTS PASSED\n" : "TESTS FAILED\n");
    return failed == 0 ? 0 : 1;
}};
inline void fail(const char* expr, const char* file, int line, const std::string& msg = "") {
    std::ostringstream oss; oss << file << ":" << line << " CHECK failed: " << expr;
    if (!msg.empty()) { oss << " (" << msg << ")"; }
    throw std::runtime_error(oss.str());
}
} // namespace doctest

#define TEST_CASE(name) static void name(); static doctest::Reg reg_##name(name, #name); static void name()
#define CHECK(expr) do { if (!(expr)) doctest::fail(#expr, __FILE__, __LINE__); } while(false)
#define CHECK_EQ(a,b) do { auto va=(a); auto vb=(b); if (!(va==vb)) { std::ostringstream _m; _m<<va<<" != "<<vb; doctest::fail(#a " == " #b, __FILE__, __LINE__, _m.str()); } } while(false)
#define CHECK_THROWS_AS(expr, exc) do { bool _th=false; try { (void)(expr); } catch (const exc&) { _th=true; } catch (...) {} if(!_th) doctest::fail(#expr " throws " #exc, __FILE__, __LINE__); } while(false)

#define CHECK_NOTHROW(expr) do { try { (void)(expr); } catch (const std::exception& e) { doctest::fail(#expr " nothrow", __FILE__, __LINE__, e.what()); } catch (...) { doctest::fail(#expr " nothrow", __FILE__, __LINE__, "unknown"); } } while(false)

#ifdef DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
int main() { doctest::Context ctx; return ctx.run(); }
#endif
#endif
