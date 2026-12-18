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

}

ServiceContext::ServiceContext(const IDataStore& store, const IAccessControl& access, IAuditSink& audit)
    : store_(store), access_(access), audit_(audit), authenticated_(false) {}

void ServiceContext::setAction(const std::string& action, const std::string& target) {
    action_ = action;
    target_ = target;
}
// 先确认会话有效且已完成首次改密，再取得本次计算共用的快照。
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
// 交给基础模块核对这次动作和目标范围，避免各报表重复维护权限规则。
Status ServiceContext::check(const SessionToken& token, Operation operation, const ResourceScope& scope) {
    const Status status = access_.check(token, operation, scope);
    if (!status.ok()) {
        return fail(status.code, status.message);
    }
    return status;
}
// 业务已失败时保留最初的错误，便于定位失败原因。
Status ServiceContext::fail(ErrorCode code, const std::string& message) {
    audit_.record(makeEvent(code, message));
    return Status::failure(code, message);
}
// 业务完成后再检查日志是否保存成功，失败时将日志错误告知调用方。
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

}
}
}
