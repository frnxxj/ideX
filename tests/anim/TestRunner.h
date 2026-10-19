#pragma once

// Minimal test runner shared by the ideX test executables (include from exactly one .cpp per executable:
// it replaces the global operator new to count allocations).
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

// ---------------------------------------------------------------------------
// Allocation counter (global operator new replacement) for the zero-allocation tests.
// ---------------------------------------------------------------------------
static std::atomic<long long> g_allocations{0};

void* operator new(std::size_t size) {
    ++g_allocations;
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

// ---------------------------------------------------------------------------
// Tiny test runner
// ---------------------------------------------------------------------------
struct TestCase {
    const char* name;
    void (*fn)();
};
static std::vector<TestCase>& Registry() {
    static std::vector<TestCase> r;
    return r;
}
struct Registrar {
    Registrar(const char* name, void (*fn)()) { Registry().push_back({name, fn}); }
};
static int g_failures = 0;
static const char* g_current = "";

#define TEST(name)                                     \
    static void name();                                \
    static Registrar name##_registrar(#name, &name);   \
    static void name()

#define CHECK(cond)                                                                        \
    do {                                                                                   \
        if (!(cond)) {                                                                     \
            ++g_failures;                                                                  \
            std::printf("  FAILED %s:%d [%s]: %s\n", __FILE__, __LINE__, g_current, #cond); \
        }                                                                                  \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                                      \
    do {                                                                                           \
        double va_ = double(a), vb_ = double(b);                                                   \
        if (!(std::fabs(va_ - vb_) <= double(eps))) {                                              \
            ++g_failures;                                                                          \
            std::printf("  FAILED %s:%d [%s]: %s = %g, expected %g (eps %g)\n", __FILE__, __LINE__, \
                        g_current, #a, va_, vb_, double(eps));                                     \
        }                                                                                          \
    } while (0)

inline int RunAllTests() {
    for (const TestCase& t : Registry()) {
        g_current = t.name;
        int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "[ OK ]" : "[FAIL]", t.name);
    }
    std::printf("%zu tests, %d failed checks\n", Registry().size(), g_failures);
    return g_failures == 0 ? 0 : 1;
}
