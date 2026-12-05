#pragma once

#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace mypaint::test {

namespace detail {

template <typename T, typename = void>
struct IsOstreamable : std::false_type {};

template <typename T>
struct IsOstreamable<T, std::void_t<decltype(std::declval<std::ostream&>() << std::declval<const T&>())>>
    : std::true_type {};

template <typename T>
inline std::string FormatValue(const T& value) {
    if constexpr (std::is_same_v<std::decay_t<T>, bool>) {
        return value ? "true" : "false";
    } else if constexpr (std::is_same_v<std::decay_t<T>, uint8_t> ||
                         std::is_same_v<std::decay_t<T>, int8_t>) {
        std::ostringstream oss;
        oss << static_cast<int>(value);
        return oss.str();
    } else if constexpr (std::is_enum_v<std::decay_t<T>>) {
        std::ostringstream oss;
        oss << static_cast<std::underlying_type_t<std::decay_t<T>>>(value);
        return oss.str();
    } else if constexpr (IsOstreamable<T>::value) {
        std::ostringstream oss;
        oss << value;
        return oss.str();
    } else {
        return "<value>";
    }
}

} // namespace detail

struct AssertionFailure : public std::exception {
    std::string message;
    explicit AssertionFailure(std::string msg) : message(std::move(msg)) {}
    const char* what() const noexcept override { return message.c_str(); }
};

struct TestCaseEntry {
    const char* name = nullptr;
    void (*fn)() = nullptr;
};

inline std::vector<TestCaseEntry>& GetTestRegistry() {
    static std::vector<TestCaseEntry> registry;
    return registry;
}

struct TestRegistrar {
    TestRegistrar(const char* name, void (*fn)()) {
        GetTestRegistry().push_back(TestCaseEntry{name, fn});
    }
};

inline void FailAssert(const char* file, int line, const std::string& msg) {
    std::ostringstream oss;
    oss << file << "(" << line << "): " << msg;
    throw AssertionFailure(oss.str());
}

template <typename A, typename B>
inline void AssertEq(const A& actual, const B& expected, const char* actualExpr, const char* expectedExpr, const char* file, int line) {
    if (!(actual == expected)) {
        std::ostringstream oss;
        oss << "ASSERT_EQ(" << actualExpr << ", " << expectedExpr << ") failed: actual="
            << detail::FormatValue(actual) << ", expected=" << detail::FormatValue(expected);
        FailAssert(file, line, oss.str());
    }
}

inline void AssertNear(double actual, double expected, double eps, const char* actualExpr, const char* expectedExpr, const char* file, int line) {
    const double diff = std::fabs(actual - expected);
    if (std::isnan(diff) || diff > eps) {
        std::ostringstream oss;
        oss << "ASSERT_NEAR(" << actualExpr << ", " << expectedExpr << ", " << eps
            << ") failed: actual=" << actual << ", expected=" << expected << ", diff=" << diff;
        FailAssert(file, line, oss.str());
    }
}

inline int RunAllTests() {
    const auto& tests = GetTestRegistry();
    int passed = 0;
    int failed = 0;
    const auto suiteStart = std::chrono::steady_clock::now();

    std::cout << "[==========] Running " << tests.size() << " test case(s).\n";
    for (const auto& tc : tests) {
        const auto start = std::chrono::steady_clock::now();
        try {
            tc.fn();
            const auto end = std::chrono::steady_clock::now();
            const auto ms = std::chrono::duration<double, std::milli>(end - start).count();
            ++passed;
            std::cout << "[  PASSED  ] " << tc.name << " (" << ms << " ms)\n";
        } catch (const AssertionFailure& ex) {
            const auto end = std::chrono::steady_clock::now();
            const auto ms = std::chrono::duration<double, std::milli>(end - start).count();
            ++failed;
            std::cout << "[  FAILED  ] " << tc.name << " (" << ms << " ms)\n"
                      << "             " << ex.what() << "\n";
        } catch (const std::exception& ex) {
            const auto end = std::chrono::steady_clock::now();
            const auto ms = std::chrono::duration<double, std::milli>(end - start).count();
            ++failed;
            std::cout << "[  FAILED  ] " << tc.name << " (" << ms << " ms)\n"
                      << "             Uncaught std::exception: " << ex.what() << "\n";
        } catch (...) {
            const auto end = std::chrono::steady_clock::now();
            const auto ms = std::chrono::duration<double, std::milli>(end - start).count();
            ++failed;
            std::cout << "[  FAILED  ] " << tc.name << " (" << ms << " ms)\n"
                      << "             Uncaught unknown exception\n";
        }
    }

    const auto suiteEnd = std::chrono::steady_clock::now();
    const auto totalMs = std::chrono::duration<double, std::milli>(suiteEnd - suiteStart).count();
    std::cout << "[==========] Total: " << tests.size()
              << ", Passed: " << passed
              << ", Failed: " << failed
              << " (" << totalMs << " ms)\n";
    return failed == 0 ? 0 : 1;
}

} // namespace mypaint::test

#define MYPAINT_TEST_CONCAT_INNER(a, b) a##b
#define MYPAINT_TEST_CONCAT(a, b) MYPAINT_TEST_CONCAT_INNER(a, b)

#define TEST_CASE(TestName)                                                                 \
    static void MYPAINT_TEST_CONCAT(TestFn_, TestName)();                                   \
    static ::mypaint::test::TestRegistrar MYPAINT_TEST_CONCAT(TestReg_, TestName)(          \
        #TestName, &MYPAINT_TEST_CONCAT(TestFn_, TestName));                                \
    static void MYPAINT_TEST_CONCAT(TestFn_, TestName)()

#define ASSERT_TRUE(expr)                                                                   \
    do {                                                                                    \
        if (!(expr)) {                                                                      \
            ::mypaint::test::FailAssert(__FILE__, __LINE__,                                 \
                std::string("ASSERT_TRUE(") + #expr + ") failed");                          \
        }                                                                                   \
    } while (false)

#define ASSERT_FALSE(expr)                                                                  \
    do {                                                                                    \
        if (expr) {                                                                         \
            ::mypaint::test::FailAssert(__FILE__, __LINE__,                                 \
                std::string("ASSERT_FALSE(") + #expr + ") failed");                         \
        }                                                                                   \
    } while (false)

#define ASSERT_EQ(actual, expected)                                                         \
    ::mypaint::test::AssertEq((actual), (expected), #actual, #expected, __FILE__, __LINE__)

#define ASSERT_NEAR(actual, expected, eps)                                                  \
    ::mypaint::test::AssertNear(                                                            \
        static_cast<double>(actual),                                                        \
        static_cast<double>(expected),                                                      \
        static_cast<double>(eps),                                                           \
        #actual, #expected, __FILE__, __LINE__)
