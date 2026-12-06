#ifndef SGM_FOUNDATION_ACCESS_CONTROL_HPP
#define SGM_FOUNDATION_ACCESS_CONTROL_HPP

#include "sgm/contracts.hpp"

namespace sgm { namespace foundation {

class FileStore;
class SessionRegistry;

class AccessControl final : public IAccessControl {
public:
    AccessControl(const FileStore& store, const SessionRegistry& sessions);
    Result<Principal> principal(const SessionToken& token) const override;
    Status check(const SessionToken& token, Operation operation, const ResourceScope& scope) const override;
private:
    const FileStore& store_;
    const SessionRegistry& sessions_;
};

} }
#endif
