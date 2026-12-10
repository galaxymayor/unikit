#pragma once

// Minimal dependency-free test helpers.
#include <cstdio>
#include <cstdlib>

namespace unikit_test {
inline int& failures() {
    static int n = 0;
    return n;
}
inline int& checks() {
    static int n = 0;
    return n;
}
}  // namespace unikit_test

#define CHECK(cond)                                                                           \
    do {                                                                                      \
        ++unikit_test::checks();                                                                  \
        if (!(cond)) {                                                                        \
            ++unikit_test::failures();                                                            \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);     \
        }                                                                                     \
    } while (0)

#define TEST_SUMMARY(name)                                                                    \
    (std::printf("%s: %d checks, %d failures\n", name, unikit_test::checks(), unikit_test::failures()), \
     unikit_test::failures() == 0 ? 0 : 1)
