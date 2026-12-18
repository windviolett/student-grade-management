#include "account_identity_service.hpp"
#include "account_collection.hpp"
#include "model_rules.hpp"
#include "password_hasher.hpp"
#include "session_registry.hpp"
#include <algorithm>
#include <functional>
#include <set>
#include <sstream>

namespace sgm { namespace foundation {
namespace {

std::string batchSummary(std::size_t count) {
    return "accounts(count=" + std::to_string(count) + ')';
}

std::string accountIds(const std::vector<Id>& ids) {
    std::ostringstream target;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (i) target << ',';
        target << ids[i];
    }
    return target.str();
}

Status requiresRuntime() {
    return Status::failure(ErrorCode::NotImplemented, "this operation requires openFoundation");
}

Status invalidCredentials() {
    return Status::failure(ErrorCode::Unauthenticated, "invalid username or password");
}

bool contains(const std::vector<Id>& ids, const Id& id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

}

AccountIdentityService::AccountIdentityService(IDataStore& store, IAccessControl& access,
                                               IAuditSink& audit, IAccountSessionInvalidator& sessions)
    : store_(store), access_(access), audit_(audit), sessions_(sessions) {}

AccountIdentityService::AccountIdentityService(IDataStore& store, IAccessControl& access,
                                               IAuditSink& audit, SessionRegistry& sessions,
                                               const IPasswordHasher& passwords)
    : store_(store), access_(access), audit_(audit), sessions_(sessions),
      registry_(&sessions), passwords_(&passwords) {}
// 解析本次会话，并在工作副本中定位操作人。退出和本人改密也走这一步。
Status AccountIdentityService::resolve(const SessionToken& token, Context& context) {
    const Result<Principal> principal = access_.principal(token);
    if (!principal.ok()) return principal.status;
    context.known = true;
    context.actor = principal.value;
    Result<DatabaseState> snapshot = store_.snapshot();
    if (!snapshot.ok()) return snapshot.status;
    context.state = std::move(snapshot.value);
    const AccountRecord* actor = findAccountRecord(context.state, context.actor.accountId);
    if (!actor || !actor->info.enabled)
        return Status::failure(ErrorCode::Unauthenticated, "account is no longer active");
    // 操作人的角色和改密标记以当前账号记录为准。
    context.actorIndex = static_cast<std::size_t>(actor - context.state.accounts.data());
    context.username = actor->info.username;
    context.actor.role = actor->info.role;
    context.actor.mustChangePassword = actor->info.mustChangePassword;
    return Status::success();
}
// 账号管理还要检查管理员资格。本人首次改密只调用 resolve，避免被改密限制挡住。
Status AccountIdentityService::prepare(const SessionToken& token, Context& context) {
    const Status active = resolve(token, context);
    if (!active.ok()) return active;
    if (context.actor.mustChangePassword)
        return Status::failure(ErrorCode::PasswordChangeRequired, "change the initial password first");
    if (context.actor.role != Role::Admin)
        return Status::failure(ErrorCode::PermissionDenied, "administrator permission required");
    return access_.check(token, Operation::ManageAccounts, ResourceScope());
}

AuditEvent AccountIdentityService::event(const Context& context, const std::string& action,
                                         const std::string& target, ErrorCode outcome) const {
    AuditEvent result;
    result.actorKnown = context.known;
    if (context.known) {
        result.actorAccountId = context.actor.accountId;
        result.actorUsername = context.username;
        result.actorRole = context.actor.role;
    }
    result.action = action;
    result.target = target;
    result.outcome = outcome;
    // 审计详情只描述操作结果，密码、会话标识和未校验的输入不写入日志。
    result.detail = outcome == ErrorCode::Ok ? "account operation completed" : "account operation rejected";
    return result;
}
// 操作被拒绝时只记录失败原因，不提交本次编辑的副本。
Status AccountIdentityService::failed(const Context& context, const std::string& action,
                                      const std::string& target, const Status& reason) {
    if (!audit_.record(event(context, action, target, reason.code)).ok())
        return Status::failure(ErrorCode::AuditUnavailable, "operation failed and audit could not be saved");
    return reason;
}
// 先保存业务数据和成功事件。保存失败时保留原账号状态及已有会话。
Status AccountIdentityService::commit(const Context& context, const std::string& action,
                                      const std::string& target, const std::vector<Id>& revoke) {
    const Status saved = store_.commit(context.state.revision, context.state,
                                      {event(context, action, target, ErrorCode::Ok)});
    if (!saved.ok()) return failed(context, action, target, saved);
    if (!revoke.empty()) sessions_.revokeAccounts(revoke);  // 按名单撤销旧会话，启用账号不会恢复旧会话。
    return Status::success();
}
// 先确认管理员身份，再复制公开字段。查询日志写入失败时不返回列表。
Result<std::vector<AccountInfo> > AccountIdentityService::listAccounts(const SessionToken& token) {
    Context context;
    const Status permission = prepare(token, context);
    if (!permission.ok()) {
        const Status failure = failed(context, "account.list", "accounts", permission);
        return Result<std::vector<AccountInfo> >::failure(failure.code, failure.message);
    }
    std::vector<AccountInfo> accounts = account_ops::publicAccounts(context.state.accounts);
    if (!audit_.record(event(context, "account.list", "accounts", ErrorCode::Ok)).ok())
        return Result<std::vector<AccountInfo> >::failure(ErrorCode::AuditUnavailable, "audit could not be saved");
    return Result<std::vector<AccountInfo> >::success(std::move(accounts));
}

Status AccountIdentityService::setAccountsEnabled(const SessionToken& token,
                                                  const std::vector<Id>& ids, bool enabled) {
    const std::string action = enabled ? "account.enable" : "account.disable";
    // 目标尚未通过校验时，只在失败日志中记录本批的账号数量。
    const std::string rejectedTarget = batchSummary(ids.size());
    Context context;
    const Status permission = prepare(token, context);
    if (!permission.ok()) return failed(context, action, rejectedTarget, permission);

    // 单个编号和编号列表分别匹配两个 setEnabled 重载，修改的都是候选副本。
    const Status changed = ids.size() == 1
        ? account_ops::setEnabled(context.state.accounts, ids.front(), enabled)
        : account_ops::setEnabled(context.state.accounts, ids, enabled);
    if (!changed.ok()) return failed(context, action, rejectedTarget, changed);
    const std::string validatedTarget = accountIds(ids);
    // 先验证整批编号，保证重复编号始终返回参数错误。
    // 即使已在副本上赋值，若本次禁用包含操作者本人，也会丢弃这份副本。
    if (!enabled && contains(ids, context.actor.accountId))
        return failed(context, action, validatedTarget, Status::failure(
            ErrorCode::PermissionDenied, "cannot disable the current account"));

    return commit(context, action, validatedTarget, enabled ? std::vector<Id>() : ids);
}
// 按登录名查找启用的账号。校验通过且成功写入登录日志后才返回会话。
Result<LoginResult> AccountIdentityService::login(const std::string& username, const std::string& password) {
    if (!passwords_) {
        const auto status = requiresRuntime();
        return Result<LoginResult>::failure(status.code, status.message);
    }
    const bool validName = validUsername(username);
    const std::string target = validName ? canonicalUsername(username) : "invalid username";
    Context context;
    const auto reject = [&](const Status& reason) -> Result<LoginResult> {
        const Status status = failed(context, "auth.login", target, reason);
        return Result<LoginResult>::failure(status.code, status.message);
    };
    if (!validName || !validPassword(password)) return reject(invalidCredentials());
    const auto state = store_.snapshot();
    if (!state.ok()) return reject(state.status);
    const auto& accounts = state.value.accounts;
    const auto found = std::find_if(accounts.begin(), accounts.end(),
        [&target](const AccountRecord& record) { return record.info.username == target; });
    if (found == accounts.end() || !found->info.enabled) return reject(invalidCredentials());
    const auto verification = passwords_->verify(password, found->password);
    if (!verification.ok()) return reject(verification.status);
    if (!verification.value) return reject(invalidCredentials());  // 验证流程成功仍可能密码不匹配。

    context.known = true;
    context.actor.accountId = found->info.accountId;
    context.actor.role = found->info.role;
    context.username = found->info.username;
    auto token = registry_->issue(found->info.accountId);
    if (!token.ok()) return reject(token.status);
    if (!audit_.record(event(context, "auth.login", found->info.accountId, ErrorCode::Ok)).ok()) {
        registry_->revoke(token.value);  // 日志未保存，收回刚签发的会话。
        return Result<LoginResult>::failure(ErrorCode::AuditUnavailable, "login audit could not be saved");
    }
    return Result<LoginResult>::success(LoginResult{std::move(token.value), found->info});
}
// 先取得日志所需的身份，再撤销这一次登录。日志写入失败也不会恢复会话。
Status AccountIdentityService::logout(const SessionToken& token) {
    if (!registry_) return requiresRuntime();
    Context context;
    const Status active = resolve(token, context);
    registry_->revoke(token);
    if (!active.ok()) return failed(context, "auth.logout", "session", active);
    if (!audit_.record(event(context, "auth.logout", context.actor.accountId, ErrorCode::Ok)).ok())
        return Status::failure(ErrorCode::AuditUnavailable, "session revoked but logout audit could not be saved");
    return Status::success();
}
// 用旧密码核对本人，更新后解除改密限制并结束该账号的所有旧会话。
Status AccountIdentityService::changePassword(const SessionToken& token, const std::string& oldPassword,
                                               const std::string& newPassword) {
    if (!passwords_) return requiresRuntime();
    const std::string action = "auth.password_change";
    Context context;
    const Status active = resolve(token, context);
    if (!active.ok()) return failed(context, action, "current account", active);
    const Id& id = context.actor.accountId;
    AccountRecord& account = context.state.accounts[context.actorIndex];
    const auto verified = passwords_->verify(oldPassword, account.password);
    if (!verified.ok()) return failed(context, action, id, verified.status);
    if (!verified.value)
        return failed(context, action, id, Status::failure(ErrorCode::Unauthenticated, "incorrect current password"));
    if (oldPassword == newPassword)
        return failed(context, action, id, Status::failure(ErrorCode::InvalidArgument, "choose a different password"));
    auto updated = passwords_->hash(newPassword);
    if (!updated.ok()) return failed(context, action, id, updated.status);
    account.password = std::move(updated.value);
    account.info.mustChangePassword = false;
    return commit(context, action, id, {id});
}

Status AccountIdentityService::createAccounts(const SessionToken& token, const std::vector<AccountCreate>& requested) {
    if (!passwords_) return requiresRuntime();
    const std::string action = "account.create";
    const std::string target = batchSummary(requested.size());
    Context context;
    const Status permission = prepare(token, context);
    if (!permission.ok()) return failed(context, action, target, permission);
    if (requested.empty())
        return failed(context, action, target, Status::failure(ErrorCode::InvalidArgument, "empty account batch"));
    // 先把整批公开资料加入副本，统一核对编号、用户名和人员绑定，再计算密码摘要。
    auto& records = context.state.accounts;
    const std::size_t previousCount = records.size();
    std::set<Id> addedIds;
    for (const auto& request : requested) {
        if (!validId(request.account.accountId) || !addedIds.insert(request.account.accountId).second ||
            !validUsername(request.account.username) || !validPassword(request.initialPassword))
            return failed(context, action, target,
                Status::failure(ErrorCode::InvalidArgument, "invalid account ID, username or initial password"));
        AccountRecord record;
        record.info = request.account;
        record.info.username = canonicalUsername(record.info.username);
        record.info.mustChangePassword = true;  // 新账号首次登录后必须改密。
        records.push_back(std::move(record));
    }
    const Status valid = validateAccounts(context.state);
    if (!valid.ok()) return failed(context, action, target, valid);
    std::vector<Id> ids;
    ids.reserve(requested.size());
    for (std::size_t i = 0; i < requested.size(); ++i) {
        auto password = passwords_->hash(requested[i].initialPassword);
        if (!password.ok()) return failed(context, action, target, password.status);
        auto& record = records[previousCount + i];
        record.password = std::move(password.value);
        ids.push_back(record.info.accountId);
    }
    return commit(context, action, accountIds(ids), {});
}
// 管理员设置临时密码。所有目标都存在后，才按请求顺序更新各自的校验记录。
Status AccountIdentityService::resetPasswords(const SessionToken& token, const std::vector<PasswordReset>& resets) {
    if (!passwords_) return requiresRuntime();
    const std::string action = "account.reset_password";
    const std::string target = batchSummary(resets.size());
    Context context;
    const Status permission = prepare(token, context);
    if (!permission.ok()) return failed(context, action, target, permission);

    std::vector<Id> ids;
    ids.reserve(resets.size());
    for (const auto& reset : resets) {
        if (!validPassword(reset.temporaryPassword))
            return failed(context, action, target, Status::failure(ErrorCode::InvalidArgument, "invalid temporary password"));
        ids.push_back(reset.accountId);
    }
    auto& records = context.state.accounts;
    const auto positions = account_ops::accountTargets(records, ids);
    if (!positions.ok()) return failed(context, action, target, positions.status);
    const std::string validated = accountIds(ids);
    for (std::size_t i = 0; i < resets.size(); ++i) {
        auto password = passwords_->hash(resets[i].temporaryPassword);
        if (!password.ok()) return failed(context, action, validated, password.status);
        auto& record = records[positions.value[i]];
        record.password = std::move(password.value);
        record.info.mustChangePassword = true;  // 下一次登录先修改临时密码。
    }
    return commit(context, action, validated, ids);
}
// 只删除登录账号，保留绑定的教师、学生档案及已有成绩。
Status AccountIdentityService::deleteAccounts(const SessionToken& token, const std::vector<Id>& ids) {
    if (!passwords_) return requiresRuntime();
    const std::string action = "account.delete";
    const std::string target = batchSummary(ids.size());
    Context context;
    const Status permission = prepare(token, context);
    if (!permission.ok()) return failed(context, action, target, permission);
    auto& records = context.state.accounts;
    auto positions = account_ops::accountTargets(records, ids);
    if (!positions.ok()) return failed(context, action, target, positions.status);
    const std::string validated = accountIds(ids);
    if (contains(ids, context.actor.accountId))
        return failed(context, action, validated,
                      Status::failure(ErrorCode::PermissionDenied, "cannot delete the current account"));
    // 从大下标往小下标删，避免前面的元素被移除后，后续下标指向错误账号。
    std::sort(positions.value.begin(), positions.value.end(), std::greater<std::size_t>());
    for (std::size_t index : positions.value) records.erase(records.begin() + index);
    const Status valid = validateAccounts(context.state);
    if (!valid.ok()) return failed(context, action, validated, valid);
    return commit(context, action, validated, ids);
}

std::unique_ptr<IIdentityService> createAccountIdentityService(
    IDataStore& store, IAccessControl& access, IAuditSink& audit,
    IAccountSessionInvalidator& sessions) {
    return std::unique_ptr<IIdentityService>(
        new AccountIdentityService(store, access, audit, sessions));
}

} }
