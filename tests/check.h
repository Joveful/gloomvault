#pragma once

// Minimal test harness. Kept tiny so the project needs no downloads; can be swapped
// for doctest later without changing test bodies much.

#include <cstdio>
#include <functional>
#include <vector>

namespace gvtest {

struct TestCase {
    const char* name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> r;
    return r;
}
inline int& failures() {
    static int f = 0;
    return f;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

}  // namespace gvtest

#define GV_CONCAT2(a, b) a##b
#define GV_CONCAT(a, b) GV_CONCAT2(a, b)
#define TEST_CASE(name)                                                              \
    static void GV_CONCAT(gv_test_fn_, __LINE__)();                                  \
    static gvtest::Registrar GV_CONCAT(gv_test_reg_, __LINE__)(name, &GV_CONCAT(gv_test_fn_, __LINE__)); \
    static void GV_CONCAT(gv_test_fn_, __LINE__)()

#define CHECK(expr)                                                                  \
    do {                                                                             \
        if (!(expr)) {                                                               \
            std::printf("  %s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr);   \
            ++gvtest::failures();                                                    \
        }                                                                            \
    } while (0)
