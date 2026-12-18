#ifndef SGM_FOUNDATION_SESSION_REGISTRY_HPP
#define SGM_FOUNDATION_SESSION_REGISTRY_HPP

#include "sgm/foundation/module.hpp"

namespace sgm { namespace foundation {

// 会话表只在本进程中有效。登录验证通过后，账号服务为这次登录签发令牌。
class SessionRegistry final : public IAccountSessionInvalidator {
public:
    Result<SessionToken> issue(const Id& accountId);
    Status add(const SessionToken& token, const Id& accountId);
    Result<Id> accountFor(const SessionToken& token) const;
    void revoke(const SessionToken& token) noexcept;  // 仅退出当前这次登录。
    void revokeAccounts(const std::vector<Id>& accountIds) noexcept override;
    void revokeAll() noexcept;  // 整库恢复后所有用户重新登录。
private:
    struct Entry { SessionToken token; Id accountId; };
    std::vector<Entry> entries_;
};

} }
#endif
