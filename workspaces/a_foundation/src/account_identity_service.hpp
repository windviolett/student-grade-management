#ifndef SGM_FOUNDATION_ACCOUNT_IDENTITY_SERVICE_HPP
#define SGM_FOUNDATION_ACCOUNT_IDENTITY_SERVICE_HPP

#include "sgm/foundation/module.hpp"

namespace sgm { namespace foundation {

// Partial implementation: account listing and enable/disable only.
// Access control and the invalidation hook must share the SAME session state.
// All injected dependencies must outlive this object. Single-threaded v1.
class AccountIdentityService final : public IIdentityService {
public:
    AccountIdentityService(IDataStore& store, IAccessControl& access,
                           IAuditSink& audit, IAccountSessionInvalidator& sessions);
    Result<std::vector<AccountInfo> > listAccounts(const SessionToken& token) override;
    Status setAccountsEnabled(const SessionToken& token,
                               const std::vector<Id>& accountIds, bool enabled) override;

    Result<LoginResult> login(const std::string& username, const std::string& password) override;
    Status logout(const SessionToken& token) override;
    Status changePassword(const SessionToken& token, const std::string& oldPassword,
                           const std::string& newPassword) override;
    Status createAccounts(const SessionToken& token,
                           const std::vector<AccountCreate>& accounts) override;
    Status resetPasswords(const SessionToken& token,
                           const std::vector<PasswordReset>& resets) override;
    Status deleteAccounts(const SessionToken& token,
                           const std::vector<Id>& accountIds) override;
private:
    struct Context {
        bool known = false;
        Principal actor;
        std::string username;
        DatabaseState state;
    };
    IDataStore& store_;
    IAccessControl& access_;
    IAuditSink& audit_;
    IAccountSessionInvalidator& sessions_;
    Status prepare(const SessionToken& token, Context& context);
    AuditEvent event(const Context& context, const std::string& action,
                     const std::string& target, ErrorCode outcome) const;
    Status failed(const Context& context, const std::string& action,
                   const std::string& target, const Status& reason);
};

} }
#endif
