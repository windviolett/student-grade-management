#ifndef SGM_C_TESTS_TEST_FRAMEWORK_HPP
#define SGM_C_TESTS_TEST_FRAMEWORK_HPP

#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace testfw {

struct Case {
    const char* name;
    void (*run)();
};
// 用函数内的静态容器汇集不同源文件中注册的测试用例。
inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

struct Registrar {
    Registrar(const char* name, void (*run)()) { registry().push_back(Case{name, run}); }
};

inline int& failureCount() {
    static int count = 0;
    return count;
}

inline void reportFailure(const char* file, int line, const std::string& message) {
    ++failureCount();
    std::cout << "    断言失败 " << file << ":" << line << "  " << message << "\n";
}

template <typename T>
std::string toText(const T& value) {
    std::ostringstream stream;
    stream << value;
    return stream.str();
}

}
// 宏为每个测试同时声明函数和注册对象，主程序只需遍历注册表。
#define SGM_TEST(name)                                              \
    static void name();                                             \
    static ::testfw::Registrar sgmRegistrar_##name(#name, name);    \
    static void name()

#define SGM_CHECK(condition)                                                                    \
    do {                                                                                        \
        if (!(condition)) {                                                                     \
            ::testfw::reportFailure(__FILE__, __LINE__, "不满足条件: " #condition);             \
        }                                                                                       \
    } while (false)

#define SGM_CHECK_EQ(actual, expected)                                                          \
    do {                                                                                        \
        const auto& actualValue = (actual);                                                     \
        const auto& expectedValue = (expected);                                                 \
        if (!(actualValue == expectedValue)) {                                                  \
            ::testfw::reportFailure(__FILE__, __LINE__, std::string("期望 ") +                  \
                                                             ::testfw::toText(expectedValue) +  \
                                                             "，实际 " +                        \
                                                             ::testfw::toText(actualValue));    \
        }                                                                                       \
    } while (false)

#define SGM_CHECK_NEAR(actual, expected, epsilon)                                               \
    do {                                                                                        \
        const double actualValue = (actual);                                                    \
        const double expectedValue = (expected);                                                \
        const double diff = actualValue > expectedValue ? actualValue - expectedValue           \
                                                         : expectedValue - actualValue;          \
        if (!(diff <= (epsilon))) {                                                             \
            ::testfw::reportFailure(__FILE__, __LINE__, std::string("期望 ") +                  \
                                                             ::testfw::toText(expectedValue) +  \
                                                             "，实际 " +                        \
                                                             ::testfw::toText(actualValue));    \
        }                                                                                       \
    } while (false)

#define SGM_CHECK_CONTAINS(haystack, needle)                                                    \
    do {                                                                                        \
        const std::string haystackValue = (haystack);                                           \
        const std::string needleValue = (needle);                                               \
        if (haystackValue.find(needleValue) == std::string::npos) {                             \
            ::testfw::reportFailure(__FILE__, __LINE__, "输出中缺少：" + needleValue);           \
        }                                                                                       \
    } while (false)

#endif
