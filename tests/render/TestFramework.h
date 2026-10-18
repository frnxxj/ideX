#pragma once

// Minimal assert-style test runner: TEST(name) { CHECK(...); } registers a test case,
// failures are reported and counted, main() returns non-zero if any check failed.

#include <cmath>
#include <cstdio>
#include <vector>

namespace test {

struct Case {
    const char* name;
    void (*fn)();
};

inline std::vector<Case>& Registry() {
    static std::vector<Case> cases;
    return cases;
}

inline int& Failures() {
    static int failures = 0;
    return failures;
}

inline void Fail(const char* file, int line, const char* expr) {
    std::printf("  FAILED %s(%d): %s\n", file, line, expr);
    ++Failures();
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { Registry().push_back({name, fn}); }
};

} // namespace test

#define TEST(name)                                                 \
    static void name();                                            \
    static const test::Registrar name##_registrar(#name, &name);   \
    static void name()

#define CHECK(expr)                                  \
    do {                                             \
        if (!(expr)) test::Fail(__FILE__, __LINE__, #expr); \
    } while (0)

// Stops the current test on failure (use when later checks would crash).
#define REQUIRE(expr)                                      \
    do {                                                   \
        if (!(expr)) {                                     \
            test::Fail(__FILE__, __LINE__, #expr);         \
            return;                                        \
        }                                                  \
    } while (0)

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs(double(a) - double(b)) <= double(eps))
