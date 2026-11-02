#ifndef SGM_A_ACCOUNT_TEST_SUPPORT_HPP
#define SGM_A_ACCOUNT_TEST_SUPPORT_HPP

// TEST/DEMO ONLY. No real authentication, password hashing, file storage or log
// persistence is supplied here. This header must not enter the production lib.
#include "account_identity_service.hpp"
#include "session_registry.hpp"
#include <algorithm>
#include <stdexcept>

namespace sgm { namespace foundation { namespace test_support {

inline AccountRecord sampleAccount(const Id& id, const std::string& name, Role role) {
    AccountRecord account;
    account.info.accountId = id; account.info.username = name; account.info.role = role;
    account.info.mustChangePassword = false;
    if (role == Role::Student) account.info.studentId = id;
    if (role == Role::Teacher) account.info.teacherId = id;
    account.password.algorithm = "TEST_ONLY_NOT_A_PASSWORD_ALGORITHM";
    account.password.digest = "PRIVATE_FIXTURE_DIGEST";
    return account;
}

inline DatabaseState sampleState() {
    DatabaseState state;
    state.accounts.push_back(sampleAccount("A001", "admin", Role::Admin));
    state.accounts.push_back(sampleAccount("T001", "teacher1", Role::Teacher));
    state.accounts.push_back(sampleAccount("S001", "student1", Role::Student));
    state.accounts.push_back(sampleAccount("S002", "student2", Role::Student));
    Teacher teacher; teacher.teacherId = "T001"; teacher.name = "Sample teacher";
    state.teachers.push_back(teacher);
    Course course; course.courseId = "CPP"; course.name = "C++";
    state.courses.push_back(course);
    ClassInfo group; group.classId = "C01"; group.name = "Sample class";
    group.teacherId = "T001"; group.courseIds.push_back("CPP");
    state.classes.push_back(group);
    for (int i = 1; i <= 2; ++i) {
        Student student; student.studentId = i == 1 ? "S001" : "S002";
        student.name = i == 1 ? "Sample student 1" : "Sample student 2";
        student.classId = "C01"; student.gradeLevel = "2026";
        state.students.push_back(student);
    }
    return state;
}

class MemoryStore : public IDataStore {
public:
    explicit MemoryStore(const DatabaseState& state) : state_(state) {}
    ErrorCode snapshotFailure = ErrorCode::Ok, commitFailure = ErrorCode::Ok;
    std::size_t commitCalls = 0;
    std::vector<AuditEvent> committedEvents;
    const DatabaseState& peek() const { return state_; }
    Result<DatabaseState> snapshot() const override {
        if (snapshotFailure != ErrorCode::Ok)
            return Result<DatabaseState>::failure(snapshotFailure, "injected read failure");
        return Result<DatabaseState>::success(state_);
    }
    Status commit(std::uint64_t expected, const DatabaseState& next,
                   const std::vector<AuditEvent>& events) override {
        ++commitCalls;
        if (expected != state_.revision) return Status::failure(ErrorCode::Conflict, "stale revision");
        if (events.empty()) return Status::failure(ErrorCode::InvalidArgument, "audit event required");
        if (commitFailure != ErrorCode::Ok) return Status::failure(commitFailure, "injected commit failure");
        // Build both replacements before changing either live test collection.
        DatabaseState replacement = next;
        replacement.revision = state_.revision + 1;
        std::vector<AuditEvent> log = committedEvents;
        log.insert(log.end(), events.begin(), events.end());
        using std::swap;
        swap(state_, replacement);
        committedEvents.swap(log);
        return Status::success();
    }
private:
    DatabaseState state_; // Controlled fixtures only; not a full schema validator.
};

class RecordingAudit : public IAuditSink {
public:
    bool fail = false;
    std::vector<AuditEvent> events;
    Status record(const AuditEvent& event) override {
        if (fail) return Status::failure(ErrorCode::AuditUnavailable, "injected audit failure");
        events.push_back(event);
        return Status::success();
    }
};

class SeededAccess : public IAccessControl {
public:
    SeededAccess(const MemoryStore& store, const SessionRegistry& sessions)
        : store_(store), sessions_(sessions) {}
    bool denyAdmin = false;
    mutable std::size_t policyChecks = 0;
    Result<Principal> principal(const SessionToken& token) const override {
        const Result<Id> id = sessions_.accountFor(token);
        if (!id.ok()) return Result<Principal>::failure(id.status.code, id.status.message);
        const std::vector<AccountRecord>& accounts = store_.peek().accounts;
        for (std::size_t i = 0; i < accounts.size(); ++i) {
            const AccountInfo& account = accounts[i].info;
            if (account.accountId != id.value) continue;
            if (!account.enabled) break;
            Principal p; p.accountId = account.accountId; p.role = account.role;
            p.studentId = account.studentId; p.teacherId = account.teacherId;
            p.mustChangePassword = account.mustChangePassword;
            return Result<Principal>::success(p);
        }
        return Result<Principal>::failure(ErrorCode::Unauthenticated, "account is inactive");
    }
    Status check(const SessionToken& token, Operation operation, const ResourceScope&) const override {
        ++policyChecks;
        const Result<Principal> p = principal(token);
        if (!p.ok()) return p.status;
        if (p.value.mustChangePassword)
            return Status::failure(ErrorCode::PasswordChangeRequired, "initial password unchanged");
        if (operation != Operation::ManageAccounts)
            return Status::failure(ErrorCode::NotImplemented, "test policy covers account management only");
        if (denyAdmin || p.value.role != Role::Admin)
            return Status::failure(ErrorCode::PermissionDenied, "not allowed by account policy");
        return Status::success();
    }
private:
    const MemoryStore& store_;
    const SessionRegistry& sessions_;
};

inline SessionToken adminToken() { return "TEST_ONLY_ADMIN_SESSION"; }
inline SessionToken teacherToken() { return "TEST_ONLY_TEACHER_SESSION"; }
inline SessionToken studentToken() { return "TEST_ONLY_STUDENT_SESSION"; }
inline SessionToken secondStudentToken() { return "TEST_ONLY_SECOND_STUDENT_SESSION"; }

struct Fixture {
    MemoryStore store;
    SessionRegistry sessions;
    RecordingAudit audit;
    SeededAccess access;
    AccountIdentityService identity;
    explicit Fixture(const DatabaseState& state = sampleState())
        : store(state), access(store, sessions), identity(store, access, audit, sessions) {
        if (!sessions.add(adminToken(), "A001").ok() ||
            !sessions.add(teacherToken(), "T001").ok() ||
            !sessions.add(studentToken(), "S001").ok() ||
            !sessions.add(secondStudentToken(), "S002").ok())
            throw std::logic_error("invalid test fixture sessions");
    }
};

inline bool enabled(const DatabaseState& state, const Id& id) {
    for (std::size_t i = 0; i < state.accounts.size(); ++i)
        if (state.accounts[i].info.accountId == id) return state.accounts[i].info.enabled;
    throw std::logic_error("missing fixture account");
}

} } }
#endif
