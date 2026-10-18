#include "TestFramework.h"

int main() {
    int failedCases = 0;
    for (const test::Case& c : test::Registry()) {
        int before = test::Failures();
        c.fn();
        bool ok = test::Failures() == before;
        if (!ok) ++failedCases;
        std::printf("[%s] %s\n", ok ? " OK " : "FAIL", c.name);
    }
    std::printf("\n%d tests, %d failed, %d failed checks\n", int(test::Registry().size()), failedCases,
                test::Failures());
    return test::Failures() == 0 ? 0 : 1;
}
