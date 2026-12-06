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

} // namespace

AccountIdentityService::AccountIdentityService(IDataStore& store, IAccessControl& access,
                                               IAuditSink& audit, IAccountSessionInvalidator& sessions)
    : store_(store), access_(access), audit_(audit), sessions_(sessions) {}

AccountIdentityService::AccountIdentityService(IDataStore& store, IAccessControl& access,
                                               IAuditSink& audit, SessionRegistry& sessions,
                                               const IPasswordHasher& passwords)
    : store_(store), access_(access), audit_(audit), sessions_(sessions),
      registry_(&sessions), passwords_(&passwords) {}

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
    // Use current stored data rather than a caller/UI-supplied role.
    context.actorIndex = static_cast<std::size_t>(actor - context.state.accounts.data());
    context.username = actor->info.username;
    context.actor.role = actor->info.role;
    context.actor.mustChangePassword = actor->info.mustChangePassword;
    return Status::success();
}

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
    // No raw token, password, credential, or unvalidated input in the event.
    result.detail = outcome == ErrorCode::Ok ? "account operation completed" : "account operation rejected";
    return result;
}

Status AccountIdentityService::failed(const Context& context, const std::string& action,
                                      const std::string& target, const Status& reason) {
    if (!audit_.record(event(context, action, target, reason.code)).ok())
        return Status::failure(ErrorCode::AuditUnavailable, "operation failed and audit could not be saved");
    return reason;
}

Status AccountIdentityService::commit(const Context& context, const std::string& action,
                                      const std::string& target, const std::vector<Id>& revoke) {
    const Status saved = store_.commit(context.state.revision, context.state,
                                      {event(context, action, target, ErrorCode::Ok)});
    if (!saved.ok()) return failed(context, action, target, saved);
    if (!revoke.empty()) sessions_.revokeAccounts(revoke);
    return Status::success();
}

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
    // Before validation, log only a bounded summary, never raw caller input.
    const std::string rejectedTarget = batchSummary(ids.size());
    Context context;
    const Status permission = prepare(token, context);
    if (!permission.ok()) return failed(context, action, rejectedTarget, permission);

    // An ID calls the single overload; an ID list calls the batch overload.
    const Status changed = ids.size() == 1
        ? account_ops::setEnabled(context.state.accounts, ids.front(), enabled)
        : account_ops::setEnabled(context.state.accounts, ids, enabled);
    if (!changed.ok()) return failed(context, action, rejectedTarget, changed);
    const std::string validatedTarget = accountIds(ids);
    // Batch validation precedes self-protection, so duplicate IDs consistently
    // return InvalidArgument. Rejection discards this candidate snapshot.
    if (!enabled && contains(ids, context.actor.accountId))
        return failed(context, action, validatedTarget, Status::failure(
            ErrorCode::PermissionDenied, "cannot disable the current account"));

    return commit(context, action, validatedTarget, enabled ? std::vector<Id>() : ids);
}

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
    if (!verification.value) return reject(invalidCredentials());

    context.known = true;
    context.actor.accountId = found->info.accountId;
    context.actor.role = found->info.role;
    context.username = found->info.username;
    auto token = registry_->issue(found->info.accountId);
    if (!token.ok()) return reject(token.status);
    if (!audit_.record(event(context, "auth.login", found->info.accountId, ErrorCode::Ok)).ok()) {
        registry_->revoke(token.value);
        return Result<LoginResult>::failure(ErrorCode::AuditUnavailable, "login audit could not be saved");
    }
    return Result<LoginResult>::success(LoginResult{std::move(token.value), found->info});
}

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
        record.info.mustChangePassword = true;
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
        record.info.mustChangePassword = true;
    }
    return commit(context, action, validated, ids);
}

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
