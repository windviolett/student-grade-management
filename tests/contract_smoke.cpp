#include "sgm/contracts.hpp"
#ifdef SGM_MODULE_PUBLIC_HEADER
#include SGM_MODULE_PUBLIC_HEADER
#endif
#include <type_traits>
#include <iostream>

static_assert(std::is_abstract<sgm::IDataStore>::value, "store contract must remain abstract");
static_assert(std::is_abstract<sgm::IAccessControl>::value, "access contract must remain abstract");
static_assert(std::is_abstract<sgm::IIdentityService>::value, "identity implementation is still required");
static_assert(std::is_abstract<sgm::IAcademicService>::value, "academic implementation is still required");
static_assert(std::is_abstract<sgm::IAnalyticsService>::value, "analytics implementation is still required");
static_assert(std::is_abstract<sgm::IReportService>::value, "report implementation is still required");
static_assert(std::has_virtual_destructor<sgm::IDataStore>::value, "safe polymorphic destruction");

int main() {
    // Explicit checks run in Release builds as well; no assert/NDEBUG dependency.
    sgm::Result<sgm::Student> untouched;
    if (untouched.ok() || untouched.status.code != sgm::ErrorCode::NotImplemented) return 1;
    const sgm::Result<int> ok = sgm::Result<int>::success(7);
    if (!ok.ok() || ok.value != 7) return 2;
    const sgm::Result<int> denied = sgm::Result<int>::failure(
        sgm::ErrorCode::PermissionDenied, "outside assigned class");
    if (denied.ok() || denied.status.code != sgm::ErrorCode::PermissionDenied) return 3;
    sgm::StudentSummary empty;
    if (empty.averageAvailable || empty.gpaAvailable) return 4;
    std::cout << "C++11 contract checks passed; business features are not implemented.\n";
    return 0;
}
