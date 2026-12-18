#ifndef SGM_FOUNDATION_ACCOUNT_IDENTITY_SERVICE_HPP
#define SGM_FOUNDATION_ACCOUNT_IDENTITY_SERVICE_HPP

#include "sgm/foundation/module.hpp"

namespace sgm { namespace foundation {

class SessionRegistry;

// 服务只借用这些依赖。权限查询和会话撤销必须使用同一份会话状态。
// 第一个构造函数供独立账号测试使用，完整登录流程还需要会话注册表和密码服务。
class AccountIdentityService final : public IIdentityService {
public:
    AccountIdentityService(IDataStore& store, IAccessControl& access,
                           IAuditSink& audit, IAccountSessionInvalidator& sessions);
    AccountIdentityService(IDataStore& store, IAccessControl& access, IAuditSink& audit,
                           SessionRegistry& sessions, const IPasswordHasher& passwords);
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
        DatabaseState state;  // 本次操作独立使用的数据副本。
        std::size_t actorIndex = 0;  // 操作者在该副本中的位置。
    };
    IDataStore& store_;
    IAccessControl& access_;
    IAuditSink& audit_;
    IAccountSessionInvalidator& sessions_;
    SessionRegistry* registry_ = nullptr;  // 精简构造方式不提供登录会话管理。
    const IPasswordHasher* passwords_ = nullptr;
    Status resolve(const SessionToken& token, Context& context);
    Status prepare(const SessionToken& token, Context& context);
    AuditEvent event(const Context& context, const std::string& action,
                     const std::string& target, ErrorCode outcome) const;
    Status failed(const Context& context, const std::string& action,
                   const std::string& target, const Status& reason);
    Status commit(const Context& context, const std::string& action,
                  const std::string& target, const std::vector<Id>& revoke);
};

} }
#endif
