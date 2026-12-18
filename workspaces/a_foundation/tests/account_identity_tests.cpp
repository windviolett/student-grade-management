#include "account_collection.hpp"
#include "support/account_test_support.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <type_traits>

using namespace sgm;
using namespace sgm::foundation;
using namespace sgm::foundation::test_support;
namespace ops = sgm::foundation::account_ops;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)
// 检查公开列表是独立副本，并区分编号格式错误和账号不存在。
void publicCopiesAndLookup() {
    Fixture f;
    Result<std::vector<AccountInfo> > result = f.identity.listAccounts(adminToken());
    CHECK(result.ok() && result.value.size() == 4);
    CHECK(ops::findAccount(result.value, "S001").value.username == "student1");
    CHECK(ops::findAccount(result.value, "X999").status.code == ErrorCode::NotFound);
    CHECK(ops::findAccount(result.value, "").status.code == ErrorCode::InvalidArgument);
    result.value[0].username = "changed-copy";
    CHECK(f.store.peek().accounts[0].info.username == "admin");
}
void singleReferenceOverload() {
    ops::AccountList accounts = sampleState().accounts;
    CHECK(ops::setEnabled(accounts, Id("S001"), false).ok());
    CHECK(!accounts[2].info.enabled && accounts[3].info.enabled);
}
void batchReferenceOverload() {
    ops::AccountList accounts = sampleState().accounts;
    CHECK(ops::setEnabled(accounts, std::vector<Id>{"S001", "S002"}, false).ok());
    CHECK(!accounts[2].info.enabled && !accounts[3].info.enabled && accounts[1].info.enabled);
}
void missingTargetRollsBackWholeBatch() {
    Fixture f;
    const Status status = f.identity.setAccountsEnabled(adminToken(), {"S001", "X999"}, false);  // 第二个账号不存在。
    CHECK(status.code == ErrorCode::NotFound);
    CHECK(enabled(f.store.peek(), "S001") && f.store.commitCalls == 0);
    CHECK(f.access.principal(studentToken()).ok());
    CHECK(f.audit.events.size() == 1 && f.audit.events[0].outcome == ErrorCode::NotFound);
    CHECK(f.audit.events[0].target == "accounts(count=2)");
}
void invalidBatchesNeverWrite() {
    const std::vector<std::vector<Id> > batches = {
        {"A001", "A001"}, {"A001", "S001", "A001"}, {}, {"S001", "S001"},
        {"X999", "A001", "A001"}, {"A001", "X999", "A001"}, {"X999", "X999"},
        {"bad/id"}, {""}, {Id(33, 'A')}
    };
    for (std::size_t i = 0; i < batches.size(); ++i) {
        for (int state = 0; state < 2; ++state) {
            Fixture f;
            CHECK(f.identity.setAccountsEnabled(adminToken(), batches[i], state != 0).code
                  == ErrorCode::InvalidArgument);
            CHECK(f.store.commitCalls == 0 && enabled(f.store.peek(), "S001"));
            CHECK(enabled(f.store.peek(), "A001") && enabled(f.store.peek(), "S002"));
            CHECK(f.access.principal(adminToken()).ok() && f.access.principal(studentToken()).ok());
            std::ostringstream summary;
            summary << "accounts(count=" << batches[i].size() << ')';
            CHECK(f.audit.events.size() == 1 && f.audit.events[0].target == summary.str());
        }
    }
}
void lastAdministratorProtected() {
    ops::AccountList accounts = sampleState().accounts;  // 样例中仅有一名可用管理员。
    CHECK(ops::setEnabled(accounts, Id("A001"), false).code == ErrorCode::PermissionDenied);
    CHECK(accounts[0].info.enabled);
}
void ownAccountCannotBeDisabled() {
    DatabaseState state = sampleState();
    state.accounts.push_back(sampleAccount("A002", "admin2", Role::Admin));
    Fixture f(state);
    CHECK(f.identity.setAccountsEnabled(adminToken(), {"A001", "S001"}, false).code == ErrorCode::PermissionDenied);
    CHECK(f.store.commitCalls == 0 && enabled(f.store.peek(), "S001"));
    CHECK(enabled(f.store.peek(), "A001"));
    CHECK(f.access.principal(adminToken()).ok() && f.access.principal(studentToken()).ok());
    CHECK(f.audit.events.size() == 1 && f.audit.events[0].target == "A001,S001");
}
void listingIsAuditedWithoutCommit() {
    Fixture f;
    IIdentityService& api = f.identity;
    CHECK(api.listAccounts(adminToken()).ok());
    CHECK(f.store.commitCalls == 0 && f.store.peek().revision == 0);
    CHECK(f.audit.events.size() == 1 && f.audit.events[0].action == "account.list");
    CHECK(f.audit.events[0].actorKnown && f.audit.events[0].actorUsername == "admin");
}
void nonAdminsDenied() {
    const SessionToken tokens[] = {teacherToken(), studentToken()};
    for (std::size_t i = 0; i < 2; ++i) {
        Fixture f;
        const Result<std::vector<AccountInfo> > result = f.identity.listAccounts(tokens[i]);
        CHECK(result.status.code == ErrorCode::PermissionDenied && result.value.empty());
        CHECK(f.identity.setAccountsEnabled(tokens[i], {"A001", "A001"}, false).code == ErrorCode::PermissionDenied);
        CHECK(f.store.commitCalls == 0 && enabled(f.store.peek(), "S002"));
        CHECK(f.audit.events.size() == 2 && f.audit.events[0].actorKnown);
    }
}
void invalidSessionDeniedAndNotLogged() {
    Fixture f;
    const std::string secret = "unknown-private-token";
    CHECK(f.identity.listAccounts(secret).status.code == ErrorCode::Unauthenticated);
    CHECK(f.identity.setAccountsEnabled(secret, {"S001", secret}, false).code == ErrorCode::Unauthenticated);
    CHECK(f.audit.events.size() == 2 && !f.audit.events[0].actorKnown);
    CHECK(f.audit.events[1].target == "accounts(count=2)");
    for (std::size_t i = 0; i < f.audit.events.size(); ++i) {
        const AuditEvent& e = f.audit.events[i];
        CHECK((e.detail + e.target + e.actorAccountId + e.actorUsername).find(secret) == std::string::npos);
    }
    Fixture known;
    CHECK(known.identity.setAccountsEnabled(adminToken(), {"S001", secret}, false).code == ErrorCode::NotFound);
    CHECK(known.store.commitCalls == 0 && enabled(known.store.peek(), "S001"));
    CHECK(known.audit.events.size() == 1 && known.audit.events[0].target == "accounts(count=2)");
    CHECK((known.audit.events[0].detail + known.audit.events[0].target).find(secret) == std::string::npos);
}
void forcedPasswordChangeBlocksBusiness() {
    DatabaseState state = sampleState(); state.accounts[0].info.mustChangePassword = true;
    Fixture f(state);
    CHECK(f.identity.listAccounts(adminToken()).status.code == ErrorCode::PasswordChangeRequired);
    CHECK(f.identity.setAccountsEnabled(adminToken(), {"S001"}, false).code == ErrorCode::PasswordChangeRequired);
    CHECK(f.store.commitCalls == 0);
}
void injectedPolicyIsRespected() {
    Fixture f; f.access.denyAdmin = true;
    CHECK(f.identity.listAccounts(adminToken()).status.code == ErrorCode::PermissionDenied);
    CHECK(f.access.policyChecks == 1);
}
void successfulBatchCommitsOnceAndRevokes() {
    Fixture f;
    IIdentityService& api = f.identity;
    CHECK(api.setAccountsEnabled(adminToken(), {"S001", "S002"}, false).ok());
    CHECK(!enabled(f.store.peek(), "S001") && !enabled(f.store.peek(), "S002"));
    CHECK(f.store.commitCalls == 1 && f.store.peek().revision == 1);  // 一批账号共用一次提交和一个版本号。
    CHECK(f.store.committedEvents.size() == 1 && f.audit.events.empty());
    CHECK(f.store.committedEvents[0].action == "account.disable");
    CHECK(f.store.committedEvents[0].target == "S001,S002");
    CHECK(!f.access.principal(studentToken()).ok() && !f.access.principal(secondStudentToken()).ok());
    CHECK(f.access.principal(teacherToken()).ok());
    CHECK(f.store.peek().accounts[2].password.digest == "PRIVATE_FIXTURE_DIGEST");
}
void reenablingDoesNotResurrectOldSessions() {
    Fixture f;
    CHECK(f.identity.setAccountsEnabled(adminToken(), {"S001"}, false).ok());
    CHECK(f.identity.setAccountsEnabled(adminToken(), {"S001"}, true).ok());
    CHECK(enabled(f.store.peek(), "S001"));
    CHECK(f.access.principal(studentToken()).status.code == ErrorCode::Unauthenticated);  // 需重新登录。
    CHECK(f.sessions.add("new-test-student-session", "S001").ok());
    CHECK(f.access.principal("new-test-student-session").ok());
}
void failedCommitPreservesDataSessionsAndSuccessLog() {  // 提交失败时保留账号状态和会话。
    const ErrorCode errors[] = {ErrorCode::IoError, ErrorCode::Conflict, ErrorCode::AuditUnavailable};
    const std::vector<std::vector<Id> > batches = {{"S001"}, {"S002"}, {"S001", "S002"}};
    for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = 0; j < batches.size(); ++j) {
            for (int state = 0; state < 2; ++state) {
                Fixture f; f.store.commitFailure = errors[i];
                CHECK(f.identity.setAccountsEnabled(adminToken(), batches[j], state != 0).code == errors[i]);
                CHECK(f.store.commitCalls == 1);
                CHECK(enabled(f.store.peek(), "S001") && enabled(f.store.peek(), "S002"));
                CHECK(f.store.peek().revision == 0 && f.store.committedEvents.empty());
                CHECK(f.access.principal(studentToken()).ok() && f.access.principal(secondStudentToken()).ok());
                CHECK(f.audit.events.size() == 1 && f.audit.events[0].outcome == errors[i]);
                const std::string target = j == 0 ? "S001" : j == 1 ? "S002" : "S001,S002";
                CHECK(f.audit.events[0].target == target);
                CHECK(f.audit.events[0].action == (state ? "account.enable" : "account.disable"));
            }
        }
    }
}
void snapshotFailureIsNotAnEmptySuccess() {
    Fixture f; f.store.snapshotFailure = ErrorCode::IoError;
    const Result<std::vector<AccountInfo> > result = f.identity.listAccounts(adminToken());
    CHECK(!result.ok() && result.status.code == ErrorCode::IoError && result.value.empty());
    CHECK(f.identity.setAccountsEnabled(adminToken(), {"S001"}, false).code == ErrorCode::IoError);
    CHECK(f.store.commitCalls == 0);
}
void auditFailureBlocksQueryDataAndDenialSuccess() {
    Fixture f; f.audit.fail = true;
    const Result<std::vector<AccountInfo> > result = f.identity.listAccounts(adminToken());
    CHECK(result.status.code == ErrorCode::AuditUnavailable && result.value.empty());
    CHECK(f.identity.setAccountsEnabled(studentToken(), {"S002"}, false).code == ErrorCode::AuditUnavailable);
    CHECK(f.store.commitCalls == 0 && enabled(f.store.peek(), "S002"));
}
void anotherAdministratorCanBeDisabled() {
    DatabaseState state = sampleState();
    state.accounts.push_back(sampleAccount("A002", "admin2", Role::Admin));
    Fixture f(state); CHECK(f.sessions.add("second-admin-session", "A002").ok());
    CHECK(f.identity.setAccountsEnabled(adminToken(), {"A002"}, false).ok());
    CHECK(!enabled(f.store.peek(), "A002") && enabled(f.store.peek(), "A001"));
    CHECK(!f.sessions.accountFor("second-admin-session").ok());
}
void unfinishedMethodsRemainExplicit() {
    Fixture f;  // 这里用精简构造函数，未注入完整登录和密码服务。
    CHECK(f.identity.login("unused", "unused").status.code == ErrorCode::NotImplemented);
    CHECK(f.identity.logout(adminToken()).code == ErrorCode::NotImplemented);
    CHECK(f.identity.changePassword(adminToken(), "unused", "unused").code == ErrorCode::NotImplemented);
    CHECK(f.identity.createAccounts(adminToken(), {}).code == ErrorCode::NotImplemented);
    CHECK(f.identity.resetPasswords(adminToken(), {}).code == ErrorCode::NotImplemented);
    CHECK(f.identity.deleteAccounts(adminToken(), {"S001"}).code == ErrorCode::NotImplemented);
    CHECK(f.store.commitCalls == 0 && f.audit.events.empty());
}
void sessionRegistryRejectsInvalidAndDuplicateTokens() {
    SessionRegistry sessions;
    CHECK(sessions.add("", "A001").code == ErrorCode::InvalidArgument);
    CHECK(sessions.add("a-test-token", "").code == ErrorCode::InvalidArgument);
    CHECK(sessions.add("a-test-token", "A001").ok());
    CHECK(sessions.add("a-test-token", "S001").code == ErrorCode::AlreadyExists);
    CHECK(sessions.accountFor("a-test-token").value == "A001");  // 重复注册失败后，原会话仍归原账号。
    sessions.revokeAccounts({"A001"});
    CHECK(sessions.accountFor("a-test-token").status.code == ErrorCode::Unauthenticated);
}

int main() {
    struct Case { const char* name; void (*run)(); };
    const Case cases[] = {
        {"public copies and ID lookup", publicCopiesAndLookup},
        {"single reference overload", singleReferenceOverload},
        {"batch reference overload", batchReferenceOverload},
        {"missing target rolls back whole batch", missingTargetRollsBackWholeBatch},
        {"invalid batches never write", invalidBatchesNeverWrite},
        {"last administrator protected", lastAdministratorProtected},
        {"own account cannot be disabled", ownAccountCannotBeDisabled},
        {"listing audited without commit", listingIsAuditedWithoutCommit},
        {"non administrators denied", nonAdminsDenied},
        {"invalid session and token log redaction", invalidSessionDeniedAndNotLogged},
        {"forced password change blocks business", forcedPasswordChangeBlocksBusiness},
        {"injected permission policy respected", injectedPolicyIsRespected},
        {"single commit with session revocation", successfulBatchCommitsOnceAndRevokes},
        {"re-enable never restores old sessions", reenablingDoesNotResurrectOldSessions},
        {"failed commit has no partial effects", failedCommitPreservesDataSessionsAndSuccessLog},
        {"snapshot failure is not success", snapshotFailureIsNotAnEmptySuccess},
        {"audit unavailable is explicit", auditFailureBlocksQueryDataAndDenialSuccess},
        {"other administrator can be disabled", anotherAdministratorCanBeDisabled},
        {"unimplemented methods stay explicit", unfinishedMethodsRemainExplicit},
        {"session registry validation", sessionRegistryRejectsInvalidAndDuplicateTokens}
    };
    std::size_t passed = 0;
    for (std::size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        try { cases[i].run(); ++passed; std::cout << "[PASS] " << cases[i].name << '\n'; }
        catch (const std::exception& e) { std::cerr << "[FAIL] " << cases[i].name << ": " << e.what() << '\n'; }
    }
    std::cout << passed << "/" << sizeof(cases) / sizeof(cases[0]) << " account tests passed.\n";
    return passed == sizeof(cases) / sizeof(cases[0]) ? 0 : 1;
}
