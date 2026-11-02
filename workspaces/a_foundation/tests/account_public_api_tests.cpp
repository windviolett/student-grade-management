// Contract-level consumer: deliberately no foundation src/ or support/ headers.
#include "sgm/foundation/module.hpp"
#include <iostream>
#include <stdexcept>

using namespace sgm;
using namespace sgm::foundation;

namespace {
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

// Test-only dependencies. These are not a persistence or login implementation.
class Store final : public IDataStore {
public:
    DatabaseState state;
    std::vector<AuditEvent> committed;
    bool failCommit = false;
    Store() {
        AccountRecord admin;
        admin.info.accountId = "A001"; admin.info.username = "admin";
        admin.info.role = Role::Admin; admin.info.mustChangePassword = false;
        state.accounts.push_back(admin);
        AccountRecord student;
        student.info.accountId = "S001"; student.info.username = "student";
        student.info.studentId = "S001"; student.info.mustChangePassword = false;
        state.accounts.push_back(student);
    }
    Result<DatabaseState> snapshot() const override {
        return Result<DatabaseState>::success(state);
    }
    Status commit(std::uint64_t revision, const DatabaseState& next,
                  const std::vector<AuditEvent>& events) override {
        if (failCommit) return Status::failure(ErrorCode::IoError, "injected failure");
        if (revision != state.revision) return Status::failure(ErrorCode::Conflict, "stale revision");
        DatabaseState replacement = next;
        replacement.revision = revision + 1;
        std::vector<AuditEvent> log = committed;
        log.insert(log.end(), events.begin(), events.end());
        using std::swap;
        swap(state, replacement); committed.swap(log);
        return Status::success();
    }
};

class Sessions final : public IAccessControl, public IAccountSessionInvalidator {
public:
    explicit Sessions(const Store& store) : store_(store) {}
    bool studentRevoked = false;
    std::size_t invalidations = 0;
    Result<Principal> principal(const SessionToken& token) const override {
        Id id;
        if (token == "TEST_ONLY_ADMIN") id = "A001";
        if (token == "TEST_ONLY_STUDENT" && !studentRevoked) id = "S001";
        for (std::size_t i = 0; i < store_.state.accounts.size(); ++i) {
            const AccountInfo& info = store_.state.accounts[i].info;
            if (id.empty() || info.accountId != id || !info.enabled) continue;
            Principal p;
            p.accountId = id; p.role = info.role;
            p.mustChangePassword = info.mustChangePassword;
            return Result<Principal>::success(p);
        }
        return Result<Principal>::failure(ErrorCode::Unauthenticated, "inactive test session");
    }
    Status check(const SessionToken& token, Operation op, const ResourceScope&) const override {
        const Result<Principal> p = principal(token);
        if (!p.ok()) return p.status;
        if (op != Operation::ManageAccounts || p.value.role != Role::Admin)
            return Status::failure(ErrorCode::PermissionDenied, "account management denied");
        return Status::success();
    }
    void revokeAccounts(const std::vector<Id>& ids) noexcept override {
        ++invalidations;
        for (std::size_t i = 0; i < ids.size(); ++i)
            if (ids[i] == "S001") studentRevoked = true;
    }
private:
    const Store& store_;
};

class Audit final : public IAuditSink {
public:
    std::vector<AuditEvent> events;
    Status record(const AuditEvent& event) override {
        events.push_back(event);
        return Status::success();
    }
};

void exercisePublicFactory() {
    Store store; Sessions sessions(store); Audit audit;
    std::unique_ptr<IIdentityService> identity = createAccountIdentityService(
        store, sessions, audit, sessions);
    CHECK(identity);
    Result<std::vector<AccountInfo> > accounts = identity->listAccounts("TEST_ONLY_ADMIN");
    CHECK(accounts.ok() && accounts.value.size() == 2 && audit.events.size() == 1);
    accounts.value[0].username = "copy only";
    CHECK(store.state.accounts[0].info.username == "admin");
    CHECK(identity->listAccounts("TEST_ONLY_STUDENT").status.code == ErrorCode::PermissionDenied);
    CHECK(identity->setAccountsEnabled("TEST_ONLY_ADMIN", {"S001", "missing"}, false).code
          == ErrorCode::NotFound);
    CHECK(store.state.revision == 0 && store.state.accounts[1].info.enabled);
    CHECK(sessions.invalidations == 0);
    store.failCommit = true;
    CHECK(identity->setAccountsEnabled("TEST_ONLY_ADMIN", {"S001"}, false).code == ErrorCode::IoError);
    CHECK(sessions.invalidations == 0 && sessions.principal("TEST_ONLY_STUDENT").ok());
    store.failCommit = false;
    CHECK(identity->setAccountsEnabled("TEST_ONLY_ADMIN", {"S001"}, false).ok());
    CHECK(store.state.revision == 1 && store.committed.size() == 1);
    CHECK(sessions.invalidations == 1 && sessions.studentRevoked);
    CHECK(identity->setAccountsEnabled("TEST_ONLY_ADMIN", {"S001"}, true).ok());
    CHECK(store.state.accounts[1].info.enabled && sessions.invalidations == 1);
    CHECK(!sessions.principal("TEST_ONLY_STUDENT").ok());
    CHECK(identity->login("unused", "unused").status.code == ErrorCode::NotImplemented);
}
} // namespace

int main() {
    try {
        exercisePublicFactory();
        std::cout << "Public account factory, dependency wiring and failure behavior passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Public account integration failed: " << error.what() << '\n';
        return 1;
    }
}
