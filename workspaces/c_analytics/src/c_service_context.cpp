#include "sgm/analysis/detail/c_service_context.hpp"

namespace sgm {
namespace analysis {
namespace detail {

std::string usernameOfAccount(const DatabaseState& state, const Id& accountId) {
    for (std::size_t index = 0; index < state.accounts.size(); ++index) {
        if (state.accounts[index].info.accountId == accountId) {
            return state.accounts[index].info.username;
        }
    }
    return std::string();
}

ServiceContext::ServiceContext(const IDataStore* store, const IAccessControl* access, IAuditSink* audit)
    : store_(store), access_(access), audit_(audit), authenticated_(false) {}

void ServiceContext::setAction(const std::string& action, const std::string& target) {
    action_ = action;
    target_ = target;
}

Status ServiceContext::begin(const SessionToken& token) {
    if (store_ == 0) {
        return fail(ErrorCode::NotImplemented, "分析与报表服务未注入存储接口");
    }
    if (access_ == 0) {
        return fail(ErrorCode::NotImplemented, "分析与报表服务未注入权限接口");
    }

    Result<DatabaseState> snapshot = store_->snapshot();
    if (!snapshot.ok()) {
        return fail(snapshot.status.code, snapshot.status.message);
    }
    state_ = snapshot.value;

    Result<Principal> principal = access_->principal(token);
    if (!principal.ok()) {
        return fail(principal.status.code, principal.status.message);
    }
    principal_ = principal.value;
    username_ = usernameOfAccount(state_, principal_.accountId);
    authenticated_ = true;
    return Status::success();
}

Status ServiceContext::check(const SessionToken& token, Operation operation, const ResourceScope& scope) {
    if (access_ == 0) {
        return fail(ErrorCode::NotImplemented, "分析与报表服务未注入权限接口");
    }
    const Status status = access_->check(token, operation, scope);
    if (!status.ok()) {
        return fail(status.code, status.message);
    }
    return status;
}

Status ServiceContext::fail(ErrorCode code, const std::string& message) {
    recordQuietly(makeEvent(code, message));
    return Status::failure(code, message);
}

Status ServiceContext::succeed(const std::string& detail) {
    if (audit_ == 0) {
        return Status::failure(ErrorCode::AuditUnavailable, "审计接口未注入，操作未记账");
    }
    const Status status = audit_->record(makeEvent(ErrorCode::Ok, detail));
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

void ServiceContext::recordQuietly(const AuditEvent& event) {
    if (audit_ != 0) {
        audit_->record(event);
    }
}

}  // namespace detail
}  // namespace analysis
}  // namespace sgm
