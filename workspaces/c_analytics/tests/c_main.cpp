#include <exception>
#include <iostream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

#include "c_test_framework.hpp"

int main() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    int failed = 0;
    for (std::size_t index = 0; index < testfw::registry().size(); ++index) {
        const testfw::Case& item = testfw::registry()[index];
        const int before = testfw::failureCount();
        try {
            item.run();
        } catch (const std::exception& error) {
            testfw::reportFailure(item.name, 0, std::string("抛出异常：") + error.what());
        } catch (...) {
            testfw::reportFailure(item.name, 0, "抛出未知异常");
        }

        const bool passed = testfw::failureCount() == before;
        std::cout << (passed ? "[PASS] " : "[FAIL] ") << item.name << "\n";
        if (!passed) {
            ++failed;
        }
    }

    const int total = static_cast<int>(testfw::registry().size());
    std::cout << "\n通过 " << total - failed << " / " << total << " 个用例\n";
    return failed == 0 ? 0 : 1;
}
