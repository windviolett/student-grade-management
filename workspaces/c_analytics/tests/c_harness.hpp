#ifndef SGM_C_TESTS_HARNESS_HPP
#define SGM_C_TESTS_HARNESS_HPP

#include <fstream>
#include <iterator>
#include <memory>
#include <string>

#include "c_fixture.hpp"
#include "sgm/analysis/module.hpp"

struct Harness {
    fixture::FakeStore store;
    fixture::FakeAccess access;
    fixture::FakeAudit audit;
    fixture::FakeAuditService auditService;
    std::unique_ptr<sgm::IAnalyticsService> analytics;
    std::unique_ptr<sgm::IReportService> reports;

    Harness()
        : store(fixture::sampleState()), access(&store),
          analytics(sgm::analysis::createAnalyticsService(store, access, audit)),
          reports(sgm::analysis::createReportService(store, access, auditService, audit)) {}

    void login(const std::string& token, const sgm::Principal& principal) {
        access.addSession(token, principal);
    }

    void loginAdmin(const std::string& token) {
        login(token, fixture::adminPrincipal());
    }

    void loginTeacher1(const std::string& token) {
        login(token, fixture::teacherPrincipal("T001", "AT001"));
    }

    void loginTeacher2(const std::string& token) {
        login(token, fixture::teacherPrincipal("T002", "AT002"));
    }

    void loginStudent(const std::string& token, const std::string& studentId,
                      const std::string& accountId) {
        login(token, fixture::studentPrincipal(studentId, accountId));
    }
};

inline std::string readAllText(const std::string& path) {
    std::ifstream file(path.c_str(), std::ios::in | std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

inline std::size_t countSubstring(const std::string& text, const std::string& needle) {
    std::size_t count = 0;
    std::string::size_type position = text.find(needle);
    while (position != std::string::npos) {
        ++count;
        position = text.find(needle, position + needle.size());
    }
    return count;
}

#endif

