#include "check.h"

int main() {
    int failed_cases = 0;
    for (const auto& tc : gvtest::registry()) {
        const int before = gvtest::failures();
        tc.fn();
        const bool ok = gvtest::failures() == before;
        std::printf("[%s] %s\n", ok ? " ok " : "FAIL", tc.name);
        if (!ok) ++failed_cases;
    }
    std::printf("%zu tests, %d failed\n", gvtest::registry().size(), failed_cases);
    return failed_cases == 0 ? 0 : 1;
}
