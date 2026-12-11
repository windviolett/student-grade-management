#include "sgm/analysis/detail/c_service_context.hpp"

namespace sgm {
namespace analysis {
namespace detail {
namespace {

std::string usernameOfAccount(const DatabaseState& state, const Id& accountId) {
    for (std::size_t index = 0; index < state.accounts.size(); ++index) {
        if (state.accounts[index].info.accountId == accountId) {
            return state.accounts[index].info.username;
        }
    }
    return std::string();
}

}  // namespace

ServiceContext::ServiceContext(const IDataStore& store, const IAccessControl& access, IAuditSink& audit)
    : store_(store), access_(access), audit_(audit), authenticated_(false) {}

void ServiceContext::setAction(const std::string& action, const std::string& target) {
    action_ = action;
    target_ = target;
}

Status ServiceContext::begin(const SessionToken& token) {
    const Result<Principal> principal = access_.principal(token);
    if (!principal.ok()) {
        return fail(principal.status.code, principal.status.message);
    }
    principal_ = principal.value;
    authenticated_ = true;
    if (principal_.mustChangePassword) {
        return fail(ErrorCode::PasswordChangeRequired, "初始或重置密码尚未修改");
    }

    Result<DatabaseState> snapshot = store_.snapshot();
    if (!snapshot.ok()) {
        return fail(snapshot.status.code, snapshot.status.message);
    }
    state_ = std::move(snapshot.value);
    username_ = usernameOfAccount(state_, principal_.accountId);
    return Status::success();
}

Status ServiceContext::check(const SessionToken& token, Operation operation, const ResourceScope& scope) {
    const Status status = access_.check(token, operation, scope);
    if (!status.ok()) {
        return fail(status.code, status.message);
    }
    return status;
}

Status ServiceContext::fail(ErrorCode code, const std::string& message) {
    audit_.record(makeEvent(code, message));
    return Status::failure(code, message);
}

Status ServiceContext::succeed(const std::string& detail) {
    const Status status = audit_.record(makeEvent(ErrorCode::Ok, detail));
    if (!status.ok()) {
        return Status::failure(ErrorCode::AuditUnavailable, status.message);
    }
    return Status::success();
}

AuditEvent ServiceContext::makeEvent(ErrorCode outcome, const std::string& detail) const {
    AuditEvent event;
    event.actorKnown = authenticated_;
    if (authenticated_) {
        event.actorAccountId = principal_.accountId;
        event.actorUsername = username_;
        event.actorRole = principal_.role;
    }
    event.action = action_;
    event.target = target_;
    event.detail = detail;
    event.outcome = outcome;
    return event;
}

}  // namespace detail
}  // namespace analysis
}  // namespace sgm
