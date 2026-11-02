#include "account_identity_service.hpp"
#include "account_collection.hpp"
#include <algorithm>
#include <sstream>

namespace sgm { namespace foundation {

AccountIdentityService::AccountIdentityService(IDataStore& store, IAccessControl& access,
                                               IAuditSink& audit, IAccountSessionInvalidator& sessions)
    : store_(store), access_(access), audit_(audit), sessions_(sessions) {}

Status AccountIdentityService::prepare(const SessionToken& token, Context& context) {
    const Result<Principal> principal = access_.principal(token);
    if (!principal.ok()) return principal.status;
    context.known = true;
    context.actor = principal.value;
    Result<DatabaseState> snapshot = store_.snapshot();
    if (!snapshot.ok()) return snapshot.status;
    context.state = std::move(snapshot.value);
    const Result<AccountInfo> actor = account_ops::findAccount(
        account_ops::publicAccounts(context.state.accounts), context.actor.accountId);
    if (!actor.ok() || !actor.value.enabled)
        return Status::failure(ErrorCode::Unauthenticated, "account is no longer active");
    // Use current stored data rather than a caller/UI-supplied role.
    context.username = actor.value.username;
    context.actor.role = actor.value.role;
    context.actor.mustChangePassword = actor.value.mustChangePassword;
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
    std::ostringstream summary;
    summary << "accounts(count=" << ids.size() << ')';
    const std::string rejectedTarget = summary.str();
    Context context;
    const Status permission = prepare(token, context);
    if (!permission.ok()) return failed(context, action, rejectedTarget, permission);

    // An ID calls the single overload; an ID list calls the batch overload.
    const Status changed = ids.size() == 1
        ? account_ops::setEnabled(context.state.accounts, ids.front(), enabled)
        : account_ops::setEnabled(context.state.accounts, ids, enabled);
    if (!changed.ok()) return failed(context, action, rejectedTarget, changed);
    std::ostringstream target;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (i) target << ',';
        target << ids[i];
    }
    const std::string validatedTarget = target.str();
    // Batch validation precedes self-protection, so duplicate IDs consistently
    // return InvalidArgument. Rejection discards this candidate snapshot.
    if (!enabled && std::find(ids.begin(), ids.end(), context.actor.accountId) != ids.end())
        return failed(context, action, validatedTarget, Status::failure(
            ErrorCode::PermissionDenied, "cannot disable the current account"));

    const std::vector<AuditEvent> events(1, event(context, action, validatedTarget, ErrorCode::Ok));
    const Status committed = store_.commit(context.state.revision, context.state, events);
    if (!committed.ok()) return failed(context, action, validatedTarget, committed);
    // No fallible work between successful commit and session revocation.
    if (!enabled) sessions_.revokeAccounts(ids);
    return Status::success();
}

Result<LoginResult> AccountIdentityService::login(const std::string&, const std::string&) {
    return Result<LoginResult>::failure(ErrorCode::NotImplemented, "login is outside this increment");
}
Status AccountIdentityService::logout(const SessionToken&) {
    return Status::failure(ErrorCode::NotImplemented, "logout is outside this increment");
}
Status AccountIdentityService::changePassword(const SessionToken&, const std::string&, const std::string&) {
    return Status::failure(ErrorCode::NotImplemented, "password changes are outside this increment");
}
Status AccountIdentityService::createAccounts(const SessionToken&, const std::vector<AccountCreate>&) {
    return Status::failure(ErrorCode::NotImplemented, "account creation is outside this increment");
}
Status AccountIdentityService::resetPasswords(const SessionToken&, const std::vector<PasswordReset>&) {
    return Status::failure(ErrorCode::NotImplemented, "password reset is outside this increment");
}
Status AccountIdentityService::deleteAccounts(const SessionToken&, const std::vector<Id>&) {
    return Status::failure(ErrorCode::NotImplemented, "account deletion is outside this increment");
}

std::unique_ptr<IIdentityService> createAccountIdentityService(
    IDataStore& store, IAccessControl& access, IAuditSink& audit,
    IAccountSessionInvalidator& sessions) {
    return std::unique_ptr<IIdentityService>(
        new AccountIdentityService(store, access, audit, sessions));
}

} }
