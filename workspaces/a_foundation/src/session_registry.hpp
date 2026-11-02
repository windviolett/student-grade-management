#ifndef SGM_FOUNDATION_SESSION_REGISTRY_HPP
#define SGM_FOUNDATION_SESSION_REGISTRY_HPP

#include "sgm/foundation/module.hpp"

namespace sgm { namespace foundation {

// Private in-memory registry, not a login or token-generation implementation.
// Future login code must supply securely generated tokens after authentication.
class SessionRegistry final : public IAccountSessionInvalidator {
public:
    Status add(const SessionToken& token, const Id& accountId);
    Result<Id> accountFor(const SessionToken& token) const;
    void revokeAccounts(const std::vector<Id>& accountIds) noexcept override;
private:
    struct Entry { SessionToken token; Id accountId; };
    std::vector<Entry> entries_;
};

} }
#endif
