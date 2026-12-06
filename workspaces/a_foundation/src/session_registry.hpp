#ifndef SGM_FOUNDATION_SESSION_REGISTRY_HPP
#define SGM_FOUNDATION_SESSION_REGISTRY_HPP

#include "sgm/foundation/module.hpp"

namespace sgm { namespace foundation {

// Single-process session table. The identity service issues tokens after verification.
class SessionRegistry final : public IAccountSessionInvalidator {
public:
    Result<SessionToken> issue(const Id& accountId);
    Status add(const SessionToken& token, const Id& accountId);
    Result<Id> accountFor(const SessionToken& token) const;
    void revoke(const SessionToken& token) noexcept;
    void revokeAccounts(const std::vector<Id>& accountIds) noexcept override;
    void revokeAll() noexcept;
private:
    struct Entry { SessionToken token; Id accountId; };
    std::vector<Entry> entries_;
};

} }
#endif
